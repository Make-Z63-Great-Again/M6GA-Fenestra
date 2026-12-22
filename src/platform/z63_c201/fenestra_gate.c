#include "fenestra_gate.h"
#include "sdk_services/z63_gate.h"
#include "sdk_services/z63_menu.h"
#include "sdk_services/z63_ai.h"
#include "sdk_services/z63_font.h"
#include "sdk_services/z63_callbacks.h"
#include "item51.h"
#include "r3d_ne.h"
#include "photo_tools.h"
#include "photo_enhance.h"
#include "storage_paths.h"
#include "item51_runtime.h"
#include "nlog_nr_runtime.h"
#include "raw_precapture.h"
#include "view_assist_runtime.h"
#include "prores.h"
#include "prores_writer_routes.h"
#include "sdk_services/z63_af_overlay.h"
#include "sdk_services/z63_wav_shutter.h"
#include "sdk_services/z63_dehaze.h"
#include "z63_feature_catalog.h"
#include "fenestra_memory.h"
#include "save_diag.h"
#include "boot_package_cache.h"
#include "fenestra_boot_package.h"
#include "gyro_bridge.h"
extern FxResult z63_svc_raw_precapture_clear(FxZ63PortState *)
    __attribute__((weak));
#include "../../card_boot_native.h"

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern void fx_z63_debug_revoke(FxZ63PortState *) __attribute__((weak));
extern int fx_z63_debug_arm(FxZ63PortState *) __attribute__((weak));
extern int fx_z63_debug_write_arm(FxZ63PortState *, int) __attribute__((weak));
extern void fx_z63_prores_master_off(FxZ63PortState *) __attribute__((weak));
extern void z63_svc_video_color_disable(void) __attribute__((weak));
extern void fx_z63_blacklevel_clear_policy(void) __attribute__((weak));
extern void fx_z63_boot_pkg_sync_notify(const FxZ63PortState *) __attribute__((weak));
extern void fx_z63_boot_pkg_get_meta(FxZ63BootPkgMeta *) __attribute__((weak));
extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *, uint32_t);

#define GATE_CFG_PATH FX_Z63_CONFIG_DIR "\\GATE.CFG"
#define MODULES_CFG_PATH FX_Z63_CONFIG_DIR "\\MODULES.CFG"
#ifndef FX_BOOT_MISSING_ERROR
#define FX_BOOT_MISSING_ERROR UINT32_C(0x80000010)
#endif

/* Defer legacy GATE.CFG upgrade persistence out of early boot and out of
 * gate_boot so menu_install is never blocked by card I/O or a stalled save. */
static _Atomic uint32_t s_gate_booting;
static _Atomic uint32_t s_gate_defer_font;
static _Atomic uint32_t s_gate_upgrade_pending;
/* Last record known to be on the card, so an unchanged state is not rewritten:
 * replacing GATE.CFG on every boot leaves a window without the file. */
static uint8_t s_gate_on_card[Z63_GATE_RECORD_BYTES];
static _Atomic uint32_t s_gate_on_card_valid;
static _Atomic uint32_t s_gate_deferred_save;
/* The gate runs on the selection recorded in the boot package and GATE.CFG has
 * not been read yet. Every file open costs ~0.3 s on the camera, so the menu
 * does not wait for it; fx_z63_fenestra_gate_verify settles it afterwards. */
static _Atomic uint32_t s_gate_unverified;
static int s_gate_assumed_master;
static uint64_t s_gate_assumed_mask;
static int32_t s_gate_open_rc;
static void lut_config_restore_on_ready(FxZ63PortState *port)
{
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_3D_LUT)) {
        if (port)
            atomic_store_explicit(&port->lut_config_restored, 0u,
                                  memory_order_release);
        return;
    }
    if (atomic_load_explicit(&port->lut_config_restored, memory_order_acquire) ||
        atomic_load_explicit(&s_gate_unverified, memory_order_acquire))
        return;
    int rc = fx_z63_lut3d_config_boot(port);
    atomic_store_explicit(&port->lut_config_restored, rc >= 0 ? 1u : 0u,
                          memory_order_release);
}

static uint64_t feature_bit(uint32_t id_code)
{
    return id_code < 64u ? (UINT64_C(1) << id_code) : 0u;
}

void fx_z63_r3d_ne_record_result(uint32_t result)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (port)
        atomic_store_explicit(&port->r3d_last_result, result, memory_order_release);
}

static int r3d_type_get(uint32_t *type)
{
    return type && fx_z63_video_native_get(UINT32_C(0x06000f06), type) == 1u &&
           *type <= 15u;
}

static int r3d_restore_selector(FxZ63PortState *port)
{
    if (!port) return -1;
    uint32_t current = 0u;
    if (!r3d_type_get(&current)) {
        atomic_store_explicit(&port->r3d_last_result, FX_IO, memory_order_release);
        return -1;
    }
    uint32_t saved = atomic_load_explicit(&port->r3d_saved_type, memory_order_acquire);
    int have_saved = atomic_load_explicit(&port->r3d_saved_valid, memory_order_acquire) != 0u;
    if (!have_saved && current != 7u) return 0;
    if (!have_saved) saved = 6u;
    uint32_t observed = 0u;
    if (fx_z63_video_native_set(UINT32_C(0x06000f06), saved) != 1u ||
        fx_z63_video_native_get(UINT32_C(0x06000f06), &observed) != 1u ||
        observed != saved) {
        atomic_store_explicit(&port->r3d_last_result, FX_IO, memory_order_release);
        return -1;
    }
    return 0;
}

static int r3d_set(FxZ63PortState *port, int enable)
{
    if (!port) return -1;
    if (fx_card_port_boot_aborted()) {
        atomic_store_explicit(&port->r3d_last_result, FX_INTERRUPTED, memory_order_release);
        return -1;
    }
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return -1;
    }
    z63_mem_io_t io;
    if (!fx_z63_r3d_ne_io(&io)) {
        atomic_store_explicit(&port->r3d_last_result, FX_CAPABILITY, memory_order_release);
        return -1;
    }
    if (enable && !atomic_load_explicit(&port->r3d_saved_valid, memory_order_acquire)) {
        uint32_t type = 0u;
        if (!r3d_type_get(&type)) {
            atomic_store_explicit(&port->r3d_last_result, FX_STATE, memory_order_release);
            return -1;
        }
        if (type > 6u) type = 6u;
        atomic_store_explicit(&port->r3d_saved_type, type, memory_order_release);
        atomic_store_explicit(&port->r3d_saved_valid, 1u, memory_order_release);
    }
    if (enable && atomic_load_explicit(&port->r3d_written, memory_order_acquire) &&
        fx_z63_r3d_ne_detect(&io) == FX_Z63_R3D_ARMED) {
        atomic_store_explicit(&port->r3d_state, FX_Z63_R3D_ARMED, memory_order_release);
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
        return 0;
    }
    if (!enable && r3d_restore_selector(port) != 0) return -1;
    int rc = fx_z63_r3d_ne_apply(&io, enable);
    int state = fx_z63_r3d_ne_detect(&io);
    atomic_store_explicit(&port->r3d_state, (uint32_t)state, memory_order_release);
    if (rc == 0) {
        atomic_store_explicit(&port->r3d_written, enable ? 1u : 0u, memory_order_release);
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        if (!enable) atomic_store_explicit(&port->r3d_saved_valid, 0u, memory_order_release);
        atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
    } else {
        atomic_store_explicit(&port->r3d_last_result,
                              state == FX_Z63_R3D_FOREIGN ? FX_CAPABILITY : FX_IO,
                              memory_order_release);
    }
    return rc;
}

static int r3d_retry_pending(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire)) return 0;
    if (!fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_R3D_NE)) {
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        return 0;
    }
    if (!atomic_load_explicit(&port->r3d_pending, memory_order_acquire)) return 0;
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return -1;
    }
    if (r3d_set(port, 1) == 0) {
        atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
        return 0;
    }
    return -1;
}

static int host_feature_arm(void *ctx, const z63_extension_desc_t *desc)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || !desc)
        return Z63_GATE_ERR_INVALID;
    if (desc->id_code == Z63_FEATURE_PHOTO_TOOLS) {
        fx_z63_photo_tools_arm(port);
    }
    if (desc->id_code == Z63_FEATURE_PRO_RES_CTRL) {
#if FX_Z63_PRO_RES_WRITER
        fx_z63_prores_writer_probe(port);
#endif
    }
    if (desc->id_code == Z63_FEATURE_R3D_NE) {
        if (!atomic_load_explicit(&port->app_ready, memory_order_acquire)) {
            atomic_store_explicit(&port->r3d_pending, 1u, memory_order_release);
            atomic_store_explicit(&port->r3d_state, (uint32_t)fx_z63_r3d_ne_state(),
                                  memory_order_release);
            atomic_store_explicit(&port->r3d_last_result, FX_STATE, memory_order_release);
        } else if (r3d_set(port, 1) != 0) {
            /* Keep a failed idle-time install retryable from maintenance. */
            atomic_store_explicit(&port->r3d_pending, 1u, memory_order_release);
        }
    }
    switch (desc->id_code) {
    case Z63_FEATURE_ZH_FONT: {
        if (atomic_load_explicit(&s_gate_defer_font, memory_order_acquire))
            return Z63_GATE_ERR_ARM;
        int rc = fx_z63_assets_font_boot(port);
        port->fenestra_adapter.font_last_result = rc;
        if (rc < 0)
            return Z63_GATE_ERR_ARM;
        port->fenestra_adapter.font_armed = 1u;
        break;
    }
    case Z63_FEATURE_GYRO_GCSV:
        fx_z63_gyro_set_enabled(port, 1);
        if (atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire) &&
            fx_z63_gyro_route_set(port, 1) < 0) {
            fx_z63_gyro_set_enabled(port, 0);
            return Z63_GATE_ERR_ARM;
        }
        break;
    case Z63_FEATURE_NLOG_NR:
        (void)z63_svc_nlog_nr_clear(port);
        break;
    case Z63_FEATURE_RAW_PRECAPTURE:
        if (z63_svc_raw_precapture_clear)
            (void)z63_svc_raw_precapture_clear(port);
        break;
    case Z63_FEATURE_LOG_TYPE:
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                                 memory_order_release);
        break;
    case Z63_FEATURE_VIEW_ASSIST:
        {
        uint32_t native = 0u;
        if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &native) == 1u) {
            atomic_store_explicit(&port->item51.view_assist,
                                  native == 1u ? FX_Z63_VIEW_ASSIST_ON : FX_Z63_VIEW_ASSIST_OFF,
                                  memory_order_release);
            atomic_store_explicit(&port->item51.view_assist_selected, 1u,
                                  memory_order_release);
        }
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST,
                                 memory_order_release);
        }
        break;
    case Z63_FEATURE_DEBUG_BRIDGE:
        /* No module UI on this Port: arming the feature is the explicit ENABLE. */
        if (fx_z63_debug_arm && !fx_z63_debug_arm(port))
            return Z63_GATE_ERR_ARM;
        break;
    case Z63_FEATURE_CARD_WRITE:
        if (fx_z63_debug_write_arm && !fx_z63_debug_write_arm(port, 1))
            return Z63_GATE_ERR_ARM;
        break;
    case Z63_FEATURE_3D_LUT:
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_LUT3D,
                                 memory_order_release);
        atomic_store_explicit(&port->lut_config_restored, 0u,
                              memory_order_release);
        break;
    default:
        break;
    }
    port->fenestra_armed_mask |= feature_bit(desc->id_code);
    return Z63_GATE_OK;
}

static void reset_item51_extension(FxZ63PortState *port, uint32_t feature)
{
    switch (feature) {
    case FX_Z63_ITEM51_ALLOW_NLOG_NR:
        atomic_store_explicit(&port->item51.nlog_nr, FX_Z63_NLOG_NR_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.nlog_nr_selected, 0u, memory_order_release);
        break;
    case FX_Z63_ITEM51_ALLOW_LOG_TYPE:
        atomic_store_explicit(&port->item51.log_type, FX_Z63_LOG_NLOG, memory_order_release);
        atomic_store_explicit(&port->item51.log_type_selected, 0u, memory_order_release);
        break;
    case FX_Z63_ITEM51_ALLOW_VIEW_ASSIST:
        atomic_store_explicit(&port->item51.view_assist, FX_Z63_VIEW_ASSIST_OFF,
                              memory_order_release);
        atomic_store_explicit(&port->item51.view_assist_selected, 0u, memory_order_release);
        break;
    case FX_Z63_ITEM51_ALLOW_LUT3D:
        atomic_store_explicit(&port->item51.lut3d_slot, FX_Z63_LUT3D_OFF,
                              memory_order_release);
        for (uint32_t log = 0u; log < FX_Z63_LOG_COUNT; log++)
            atomic_store_explicit(&port->item51.lut3d_slots[log],
                                  FX_Z63_LUT3D_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_kind_mask, 0u,
                              memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_selected, 0u, memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_strength,
                              FX_Z63_LUT3D_STRENGTH_DEFAULT, memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_route,
                              FX_Z63_LUT3D_ROUTE_DEFAULT, memory_order_release);
        atomic_store_explicit(&port->item51.lut3d_photo_log, 0u,
                              memory_order_release);
        break;
    default:
        break;
    }
}

static int host_feature_rollback(void *ctx, const z63_extension_desc_t *desc)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || !desc)
        return Z63_GATE_ERR_INVALID;
    switch (desc->id_code) {
    case Z63_FEATURE_ZH_FONT: {
        int rc = fx_z63_assets_font_restore(port);
        port->fenestra_adapter.font_last_result = rc;
        if (rc != Z63_FONT_OK && rc != Z63_FONT_ERR_NOT_ACTIVE)
            return Z63_GATE_ERR_ROLLBACK;
        port->fenestra_adapter.font_armed = 0u;
        break;
    }
    case Z63_FEATURE_GYRO_GCSV:
        fx_z63_gyro_set_enabled(port, 0);
        (void)fx_z63_gyro_route_set(port, 0);
        break;
    case Z63_FEATURE_NRAW_TIER:
        atomic_store_explicit(&port->nraw.bound, 0u, memory_order_release);
        atomic_store_explicit(&port->nraw.phase, FX_Z63_NRAW_IDLE, memory_order_release);
        atomic_store_explicit(&port->nraw.tier, FX_Z63_NRAW_NONE, memory_order_release);
        if (fx_z63_nraw_hook_reset)
            fx_z63_nraw_hook_reset(port);
        break;
    case Z63_FEATURE_H265_QUALITY:
        fx_z63_h265_hook_reset(port);
        break;
    case Z63_FEATURE_PRO_RES_CTRL:
        if (fx_z63_prores_master_off)
            fx_z63_prores_master_off(port);
        break;
    case Z63_FEATURE_R3D_NE:
        if (fx_z63_fenestra_gate_r3d_clear(port) != Z63_GATE_OK)
            return Z63_GATE_ERR_ROLLBACK;
        if (!atomic_load_explicit(&port->r3d_written, memory_order_acquire))
            atomic_store_explicit(&port->r3d_saved_valid, 0u, memory_order_release);
        break;
    case Z63_FEATURE_DESQUEEZE:
        fx_z63_desq_hook_reset(port);
        break;
    case Z63_FEATURE_PAIRED_HDR:
        if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_ARMED)
            atomic_store_explicit(&port->record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
        atomic_store_explicit(&port->record.bound, 0u, memory_order_release);
        break;
    case Z63_FEATURE_VIDEO_COLOR_LUT:
        if (z63_svc_video_color_disable)
            z63_svc_video_color_disable();
        if (fx_z63_assets_log_rollback(port) < 0)
            return Z63_GATE_ERR_ROLLBACK;
        break;
    case Z63_FEATURE_AI_MODEL_SWITCH:
        if (fx_z63_ai_rollback(port) < 0)
            return Z63_GATE_ERR_ROLLBACK;
        break;
    case Z63_FEATURE_AF_SUBJECT_OVERLAY:
        fx_z63_af_overlay_port_reset(port);
        break;
    case Z63_FEATURE_PIXEL_SHIFT:
        fx_z63_pixel_shift_hook_reset(port);
        break;
    case Z63_FEATURE_NRAW_OPENGATE:
        fx_z63_item51_clear_opengate(port);
        break;
    case Z63_FEATURE_DEBUG_BRIDGE:
        if (fx_z63_debug_revoke)
            fx_z63_debug_revoke(port);
        break;
    case Z63_FEATURE_CARD_WRITE:
        if (fx_z63_debug_write_arm)
            (void)fx_z63_debug_write_arm(port, 0);
        break;
    case Z63_FEATURE_WAV_SHUTTER:
        fx_z63_wav_shutter_port_reset(port);
        break;
    case Z63_FEATURE_NLOG_NR:
        {
        FxResult restored = z63_svc_nlog_nr_clear(port);
        if (restored != FX_OK)
            return Z63_GATE_ERR_ROLLBACK;
        }
        break;
    case Z63_FEATURE_RAW_PRECAPTURE:
        if (z63_svc_raw_precapture_clear &&
            z63_svc_raw_precapture_clear(port) != FX_OK)
            return Z63_GATE_ERR_ROLLBACK;
        break;
    case Z63_FEATURE_LOG_TYPE:
        {
        int restored = fx_z63_item51_log_restore(port);
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_LOG_TYPE,
                                  memory_order_release);
        reset_item51_extension(port, FX_Z63_ITEM51_ALLOW_LOG_TYPE);
        if (restored < 0)
            return Z63_GATE_ERR_ROLLBACK;
        }
        break;
    case Z63_FEATURE_VIEW_ASSIST:
        {
        int restored = fx_z63_view_assist_restore(port);
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_VIEW_ASSIST,
                                  memory_order_release);
        reset_item51_extension(port, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST);
        if (restored < 0)
            return Z63_GATE_ERR_ROLLBACK;
        }
        break;
    case Z63_FEATURE_3D_LUT:
        {
        int restored = fx_z63_lut3d_restore(port);
        atomic_store_explicit(&port->lut_config_restored, 0u,
                              memory_order_release);
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_LUT3D,
                                  memory_order_release);
        reset_item51_extension(port, FX_Z63_ITEM51_ALLOW_LUT3D);
        if (restored < 0)
            return Z63_GATE_ERR_ROLLBACK;
        }
        break;
    case Z63_FEATURE_PHOTO_TOOLS:
        /* The plugin restores stock through camera.photo.tools RESTORE before
         * the gate is withdrawn; the Port only drops its own mirrors and any
         * Route B buffer it still holds. */
        fx_z63_photo_tools_reset(port);
        break;
    default:
        break;
    }
    port->fenestra_armed_mask &= ~feature_bit(desc->id_code);
    return Z63_GATE_OK;
}

static int host_feature_reset(void *ctx, const z63_extension_desc_t *desc)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || !desc)
        return Z63_GATE_ERR_INVALID;
    switch (desc->id_code) {
    case Z63_FEATURE_NRAW_TIER:
        atomic_store_explicit(&port->nraw.tier, FX_Z63_NRAW_NONE, memory_order_release);
        atomic_store_explicit(&port->item51.nraw_tier, 3u, memory_order_release);
        if (fx_z63_nraw_hook_reset)
            fx_z63_nraw_hook_reset(port);
        break;
    case Z63_FEATURE_H265_QUALITY:
        fx_z63_h265_hook_reset(port);
        break;
    case Z63_FEATURE_PRO_RES_CTRL:
        if (fx_z63_prores_master_off)
            fx_z63_prores_master_off(port);
        port->prores_grade = 0u;
        port->prores_captured = 0u;
        port->prores_pending = 0u;
        atomic_store_explicit(&port->prores_deferred, 0u, memory_order_release);
        if (fx_z63_prores_hook_reset)
            fx_z63_prores_hook_reset(port);
        break;
    case Z63_FEATURE_DESQUEEZE:
        fx_z63_desq_hook_reset(port);
        break;
    case Z63_FEATURE_PAIRED_HDR:
        port->record.cfg_lo = 0u;
        port->record.cfg_hi = 0u;
        break;
    case Z63_FEATURE_PIXEL_SHIFT:
        fx_z63_pixel_shift_hook_reset(port);
        break;
    case Z63_FEATURE_PHOTO_TOOLS:
        fx_z63_photo_tools_reset(port);
        break;
    case Z63_FEATURE_3D_LUT:
        reset_item51_extension(port, FX_Z63_ITEM51_ALLOW_LUT3D);
        atomic_store_explicit(&port->lut_config_restored, 0u,
                              memory_order_release);
        break;
    case Z63_FEATURE_BLACKLEVEL:
        atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
        if (fx_z63_blacklevel_clear_policy) fx_z63_blacklevel_clear_policy();
        break;
    case Z63_FEATURE_THERMAL_STOP:
        fx_z63_item51_reset_thermal_policy(port);
        break;
    case Z63_FEATURE_PHOTO_ENHANCE:
        fx_z63_photo_enhance_reset(port);
        break;
    case Z63_FEATURE_DEHAZE:
        fx_z63_dehaze_reset();
        break;
    default:
        break;
    }
    return Z63_GATE_OK;
}

/* Record what the gate loaded: DIAG tells a bit the card never had from a
 * bit the Port dropped afterwards. */
static void note_font_delivered(int loaded, uint64_t mask);

static void note_gate_load(uint64_t mask, int rc)
{
    FxZ63PortState *port = fx_z63_port_state();
    note_font_delivered(rc == 1, mask);
    if (!port)
        return;
    atomic_store_explicit(&port->gate_en_mask_seen, (uint32_t)mask, memory_order_relaxed);
    atomic_store_explicit(&port->gate_load_rc, (uint32_t)rc, memory_order_relaxed);
}

/* Set only by an explicit user action: the zh_font row turned OFF or a
 * factory restore. A failed font mount never sets it, so a save that follows
 * a failed mount keeps the bit the card delivered and the next boot retries. */
static _Atomic uint32_t s_font_user_off;
static uint64_t s_font_delivered_bit;

static void note_font_delivered(int loaded, uint64_t mask)
{
    if (loaded) {
        /* GATE.CFG bits follow the catalog index (zh_font = 14), not the
         * id_code that feature_bit() shifts by. */
        const uint64_t bit = UINT64_C(1) << (Z63_FEATURE_ZH_FONT - 1u);
        s_font_delivered_bit = (mask & bit) ? bit : 0u;
        atomic_store_explicit(&s_font_user_off, 0u, memory_order_relaxed);
    }
}

static uint64_t keep_delivered_font_bit(uint64_t enabled_mask)
{
    if (s_font_delivered_bit &&
        !atomic_load_explicit(&s_font_user_off, memory_order_acquire))
        return enabled_mask | s_font_delivered_bit;
    return enabled_mask;
}

static int read_gate_file(int *out_master_on,
                           uint64_t *out_enabled_mask)
{
    atomic_store_explicit(&s_gate_on_card_valid, 0u, memory_order_release);
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return Z63_GATE_ERR_STATE;
    /* A persisted GATE.CFG is authoritative. MODULES.CFG is only a package-era fallback.
     * Open GATE.CFG once and read directly to avoid a wasted probe open/close. */
    int32_t fd = fx_card_boot_open(0, GATE_CFG_PATH, FX_TEXT_READ);
    s_gate_open_rc = fd;
    int32_t mfd = fd < 0 ? fx_card_boot_open(0, MODULES_CFG_PATH, FX_TEXT_READ) : -1;
    if (mfd >= 0) {
        char text[2049]; uint32_t total = 0u;
        while (total + 1u < sizeof(text)) {
            uint32_t chunk = 0u;
            uint32_t rc = fx_card_boot_read_native(0, mfd, text + total,
                                                   (uint32_t)sizeof(text) - total - 1u, &chunk);
            if (rc != 0u || chunk == 0u) break;
            total += chunk;
        }
        (void)fx_card_boot_close(0, mfd);
        text[total] = 0;
        int master = 1; uint64_t mask = 0u;
        size_t catalog_count = 0u;
        const z63_extension_desc_t *catalog = z63_feature_catalog(&catalog_count);
        char *line = text;
        while (line && *line) {
            char *end = strchr(line, '\n'); if (end) *end = 0;
            char *eq = strchr(line, '=');
            if (eq) {
                *eq++ = 0;
                if (!strcmp(line, "master")) master = eq[0] == '1';
                else for (size_t i = 0u; i < catalog_count && i < 64u; ++i)
                    if (!strcmp(line, catalog[i].id) && eq[0] == '1') mask |= UINT64_C(1) << i;
            }
            line = end ? end + 1 : 0;
        }
        *out_master_on = master; *out_enabled_mask = mask;
        note_gate_load(mask, 1);
        return 1;
    }
    if (fd < 0)
        return 0; /* Absent on first boot: adapter defaults master switch ON. */
    uint8_t raw[Z63_GATE_RECORD_BYTES];
    memset(raw, 0, sizeof(raw));
    uint32_t total = 0u;
    while (total < sizeof(raw)) {
        uint32_t chunk = 0u;
        uint32_t rc = fx_card_boot_read_native(0, fd, raw + total,
                                               (uint32_t)sizeof(raw) - total, &chunk);
        if (rc != 0u || chunk == 0u)
            break;
        total += chunk;
    }
    (void)fx_card_boot_close(0, fd);
    int master_on = 0;
    uint64_t enabled_mask = 0u;
    int rc = z63_gate_record_decode(raw, total, &master_on, &enabled_mask);
    if (rc != Z63_GATE_OK) {
        note_gate_load(0u, rc);
        return rc;
    }
    if (total != Z63_GATE_RECORD_BYTES ||
        memcmp(raw, "FXGT4\0\0", 8u) != 0) {
        atomic_store_explicit(&s_gate_upgrade_pending, 1u, memory_order_release);
    } else {
        memcpy(s_gate_on_card, raw, sizeof(s_gate_on_card));
        atomic_store_explicit(&s_gate_on_card_valid, 1u, memory_order_release);
    }
    *out_master_on = master_on;
    *out_enabled_mask = enabled_mask;
    note_gate_load(enabled_mask, 1);
    return 1;
}

static int host_state_load(void *ctx, int *out_master_on,
                           uint64_t *out_enabled_mask)
{
    (void)ctx;
    if (!out_master_on || !out_enabled_mask)
        return Z63_GATE_ERR_INVALID;
    atomic_store_explicit(&s_gate_unverified, 0u, memory_order_release);
    FxZ63BootPkgMeta meta = {0};
    if (fx_z63_boot_pkg_get_meta) fx_z63_boot_pkg_get_meta(&meta);
    if (!meta.valid || meta.from_bak ||
        (meta.flags & (uint32_t)FX_BPKG_FLAG_SELECTION) == 0u ||
        fx_card_port_boot_aborted() || !fx_card_port_card_mounted())
        return read_gate_file(out_master_on, out_enabled_mask);
    atomic_store_explicit(&s_gate_on_card_valid, 0u, memory_order_release);
    s_gate_assumed_master = (meta.flags & (uint32_t)FX_BPKG_FLAG_MASTER_OFF) == 0u;
    s_gate_assumed_mask = meta.selection_mask;
    *out_master_on = s_gate_assumed_master;
    *out_enabled_mask = s_gate_assumed_mask;
    atomic_store_explicit(&s_gate_unverified, 1u, memory_order_release);
    note_gate_load(s_gate_assumed_mask, 1);
    return 1;
}

static int gate_verify_exact_record_readback(const uint8_t *expected)
{
    if (!expected || fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        z63_gate_diag_set(5u, 0u, 0u);
        return Z63_GATE_ERR_STORE;
    }
    int32_t fd = fx_card_boot_open(0, GATE_CFG_PATH, FX_TEXT_READ);
    if (fd < 0) {
        z63_gate_diag_set(5u, (uint32_t)fd, 0u);
        return Z63_GATE_ERR_STORE;
    }
    uint8_t raw[Z63_GATE_RECORD_BYTES + 1u];
    uint32_t total = 0u;
    uint32_t read_rc = 0u;
    while (total < sizeof(raw)) {
        uint32_t chunk = 0u;
        read_rc = fx_card_boot_read_native(0, fd, raw + total,
                                           (uint32_t)(sizeof(raw) - total), &chunk);
        if (read_rc != 0u || chunk == 0u || chunk > sizeof(raw) - total)
            break;
        total += chunk;
    }
    uint32_t closed = fx_card_boot_close(0, fd);
    if (read_rc != 0u) {
        z63_gate_diag_set(6u, read_rc, total);
        return Z63_GATE_ERR_STORE;
    }
    if (closed != 0u) {
        z63_gate_diag_set(7u, closed, total);
        return Z63_GATE_ERR_STORE;
    }
    if (total != Z63_GATE_RECORD_BYTES ||
        memcmp(raw, expected, Z63_GATE_RECORD_BYTES) != 0) {
        z63_gate_diag_set(8u, 0u, total);
        return Z63_GATE_ERR_STORE;
    }
    int master_on = 0;
    uint64_t enabled_mask = 0u;
    if (z63_gate_record_decode(raw, Z63_GATE_RECORD_BYTES,
                               &master_on, &enabled_mask) != Z63_GATE_OK) {
        z63_gate_diag_set(8u, 0u, total);
        return Z63_GATE_ERR_STORE;
    }
    return Z63_GATE_OK;
}

static int host_state_save(void *ctx, int master_on, uint64_t enabled_mask)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (atomic_load_explicit(&s_gate_booting, memory_order_acquire) ||
        atomic_load_explicit(&s_gate_unverified, memory_order_acquire) ||
        (port && !atomic_load_explicit(&port->app_ready, memory_order_acquire))) {
        /* Never write GATE.CFG during boot/before APP_READY, nor before its
         * own content has been compared; defer cleanly. */
        atomic_store_explicit(&s_gate_upgrade_pending, 1u, memory_order_release);
        return Z63_GATE_OK;
    }
    enabled_mask = keep_delivered_font_bit(enabled_mask);
    z63_gate_diag_set(0u, 0u, 0u);
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        z63_gate_diag_set(1u, 0u, 0u);
        return Z63_GATE_ERR_STORE;
    }
    uint8_t rec[Z63_GATE_RECORD_BYTES];
    if (z63_gate_record_encode(master_on, enabled_mask, rec) != Z63_GATE_OK)
        return Z63_GATE_ERR_STORE;
    if (atomic_load_explicit(&s_gate_deferred_save, memory_order_acquire) &&
        atomic_load_explicit(&s_gate_on_card_valid, memory_order_acquire) &&
        memcmp(s_gate_on_card, rec, sizeof(rec)) == 0)
        return Z63_GATE_OK;
    atomic_store_explicit(&s_gate_on_card_valid, 0u, memory_order_release);
    if (fx_z63_cfg_store(GATE_CFG_PATH, rec, (uint32_t)sizeof(rec),
                         z63_gate_diag_record()) != 0)
        return Z63_GATE_ERR_STORE;
    int verified = gate_verify_exact_record_readback(rec);
    if (verified == Z63_GATE_OK) {
        memcpy(s_gate_on_card, rec, sizeof(s_gate_on_card));
        atomic_store_explicit(&s_gate_on_card_valid, 1u, memory_order_release);
    }
    return verified;
}

int fx_z63_fenestra_gate_persist_pending(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return Z63_GATE_OK;
    if (!atomic_exchange_explicit(&s_gate_upgrade_pending, 0u, memory_order_acq_rel))
        return Z63_GATE_OK;
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_OK;
    /* Best-effort: failure leaves DIAG filled while keeping in-memory settings,
     * and re-arms the flag so the settings worker's bounded retry can re-try. */
    atomic_store_explicit(&s_gate_deferred_save, 1u, memory_order_release);
    int rc = z63_svc_gate_persist(port);
    atomic_store_explicit(&s_gate_deferred_save, 0u, memory_order_release);
    if (rc < 0)
        atomic_store_explicit(&s_gate_upgrade_pending, 1u, memory_order_release);
    return rc;
}

int fx_z63_fenestra_gate_boot_defer_font(FxZ63PortState *port)
{
    atomic_store_explicit(&s_gate_defer_font, 1u, memory_order_release);
    int rc = fx_z63_fenestra_gate_boot(port);
    atomic_store_explicit(&s_gate_defer_font, 0u, memory_order_release);
    return rc;
}

int fx_z63_fenestra_gate_boot(FxZ63PortState *port)
{
    if (!port)
        return Z63_GATE_ERR_INVALID;
    if (atomic_load_explicit(&port->fenestra_booted, memory_order_acquire)) {
        if (!atomic_load_explicit(&s_gate_defer_font, memory_order_acquire) &&
            port->fenestra_adapter.gate.master_on &&
            !port->fenestra_adapter.font_armed &&
            fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_ZH_FONT)) {
            int font_rc = fx_z63_assets_font_boot(port);
            port->fenestra_adapter.font_last_result = font_rc;
            if (font_rc >= 0) {
                port->fenestra_adapter.font_armed = 1;
                port->fenestra_armed_mask |= feature_bit(Z63_FEATURE_ZH_FONT);
                for (uint32_t i = 0u; i < port->fenestra_adapter.gate.count; ++i) {
                    if (port->fenestra_adapter.gate.entries[i].desc.kind == Z63_EXT_KIND_FONT) {
                        port->fenestra_adapter.gate.entries[i].armed = 1u;
                        port->fenestra_adapter.gate.entries[i].last_arm_result = 0;
                        port->fenestra_adapter.gate.armed_mask |= (UINT64_C(1) << i);
                        port->fenestra_adapter.gate.failed_arm_mask &= ~(UINT64_C(1) << i);
                    }
                }
            }
            z63_gate_sync_port_mirrors(port);
            fx_z63_menu_sync_projection(port);
        }
        lut_config_restore_on_ready(port);
        return Z63_GATE_OK;
    }
    z63_assets_backend_t *backend = fx_z63_assets_backend(port);
    if (!backend)
        return Z63_GATE_ERR_INVALID;
    z63_fenestra_host_t host = {
        .ctx = port,
        .feature_arm = host_feature_arm,
        .feature_rollback = host_feature_rollback,
        .feature_reset = host_feature_reset,
        .menu_register = z63_svc_menu_register,
        .menu_show = z63_svc_menu_show,
        .menu_unregister = z63_svc_menu_unregister,
        .menu_event = z63_svc_menu_dispatch,
        .state_load = host_state_load,
        .state_save = host_state_save,
    };
    int rc = z63_fenestra_adapter_init(&port->fenestra_adapter, &host,
                                       &backend->font, Z63_FENESTRA_FONT_PATH);
    if (rc < 0) {
        port->fenestra_allowed_fn = z63_fenestra_adapter_feature_allowed;
        atomic_store_explicit(&port->fenestra_gate_enforced, 1u, memory_order_release);
        return rc;
    }
    atomic_store_explicit(&s_gate_upgrade_pending, 0u, memory_order_release);
    atomic_store_explicit(&s_gate_booting, 1u, memory_order_release);
    rc = z63_fenestra_adapter_boot(&port->fenestra_adapter);
    atomic_store_explicit(&s_gate_booting, 0u, memory_order_release);
    atomic_store_explicit(&port->fenestra_booted, 1u, memory_order_release);
    z63_gate_sync_port_mirrors(port);
    /* Publish gate enforcement only after GATE.CFG/MODULES.CFG are decoded and
     * mirrored, so concurrent workers started ahead of gate_boot never observe
     * an uninitialized (all-denied) gate during slow card I/O. */
    port->fenestra_allowed_fn = z63_fenestra_adapter_feature_allowed;
    atomic_store_explicit(&port->fenestra_gate_enforced, 1u, memory_order_release);
    if (rc >= 0)
        lut_config_restore_on_ready(port);
    else
        atomic_store_explicit(&port->lut_config_restored, 0u,
                              memory_order_release);
    fx_z63_menu_sync_projection(port);
    if (fx_z63_boot_pkg_sync_notify)
        fx_z63_boot_pkg_sync_notify(port);
    return rc;
}

/* Settings worker, once the menu is in: GATE.CFG stays the authority. Only the
 * switches where the file differs from the package are changed, so a row the
 * user has flipped meanwhile keeps the new value. */
void fx_z63_fenestra_gate_verify(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&s_gate_unverified, memory_order_acquire) ||
        !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire) ||
        !atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        fx_card_port_boot_aborted() || !fx_card_port_card_mounted() ||
        fx_z63_item51_record_busy())
        return;
    if (!atomic_load_explicit(&port->menu, memory_order_acquire) &&
        atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire) &&
        atomic_load_explicit(&port->menu_retry_ticks, memory_order_relaxed) < 256u)
        return;

    z63_extension_gate_t *gate = &port->fenestra_adapter.gate;
    uint64_t registered = 0u, defaults = 0u;
    for (uint32_t i = 0u; i < gate->count; ++i) {
        registered |= UINT64_C(1) << i;
        if ((gate->entries[i].desc.flags & Z63_EXT_FLAG_DEFAULT_OFF) == 0u)
            defaults |= UINT64_C(1) << i;
    }
    int master = s_gate_assumed_master;
    uint64_t mask = s_gate_assumed_mask;
    int rc = read_gate_file(&master, &mask);
    if (rc == 0 && (uint32_t)s_gate_open_rc == FX_BOOT_MISSING_ERROR) {
        master = gate->default_master_on;
        mask = defaults;
    } else if (rc <= 0) {
        /* Unreadable now: the package holds the last selection saved. */
        master = s_gate_assumed_master;
        mask = s_gate_assumed_mask;
    }

    const uint64_t diff = (mask ^ s_gate_assumed_mask) & registered;
    const int master_diff = !master != !s_gate_assumed_master;
    if (diff || master_diff) {
        atomic_store_explicit(&s_gate_defer_font, 1u, memory_order_release);
        if (gate->master_on && !master_diff) {
            for (uint32_t i = 0u; i < gate->count; ++i)
                if (diff & (UINT64_C(1) << i))
                    (void)fx_z63_fenestra_gate_set_feature(
                        port, gate->entries[i].desc.id_code,
                        (mask & (UINT64_C(1) << i)) != 0u);
        }
        /* Rows the gate would not switch (hidden, or master off). */
        gate->enabled_mask = (gate->enabled_mask & ~diff) | (mask & diff);
        if (master_diff)
            (void)fx_z63_fenestra_gate_set_master(port, master);
        atomic_store_explicit(&s_gate_defer_font, 0u, memory_order_release);
    }
    atomic_store_explicit(&s_gate_unverified, 0u, memory_order_release);
    lut_config_restore_on_ready(port);
    if (diff || master_diff) {
        fx_z63_menu_sync_projection(port);
        if (fx_z63_boot_pkg_sync_notify)
            fx_z63_boot_pkg_sync_notify(port);
    }
    if (atomic_load_explicit(&s_gate_upgrade_pending, memory_order_acquire))
        atomic_fetch_or_explicit(&port->boot_files_pending, 8u, memory_order_release);
}

int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *port)
{
    return r3d_retry_pending(port);
}

/* Maintenance ticks (~33 ms each) a late font load may stay in flight. */
#define FONT_LATE_POLL_TICKS 3000u

/* Re-attempt font boot once zhfont.wlm attaches its callback after APP_READY.
 * Runs only from the settings maintenance worker (never from zhfont's own
 * worker thread, which would wait on itself for ACK) and never alters the
 * user's enabled_mask on failure. It never blocks this worker: the HIF load
 * is ~1000 plugin round trips, and a synchronous wait here used to stall
 * DIAG writes, the R3D retry and the movie trace for up to 8 s per attempt. */
void fx_z63_font_boot_if_attached(FxZ63PortState *port)
{
    static _Atomic uint32_t s_attempts;
    static _Atomic uint64_t s_next_try_ms;
    static _Atomic uint32_t s_sequence;
    static _Atomic uint32_t s_posted_at_tick;

    if (!port ||
        !atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
        !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire) ||
        fx_card_port_boot_aborted())
        return;

    uint32_t sequence = atomic_load_explicit(&s_sequence, memory_order_acquire);
    if (sequence) {
        /* A posted request: one non-blocking poll per tick. Give up after a
         * bounded window so a dead plugin cannot pin the state machine. */
        FxResult result = fx_z63_callback_result(FX_Z63_CB_ZH_FONT, sequence);
        uint32_t posted_tick = atomic_load_explicit(&s_posted_at_tick,
                                                    memory_order_acquire);
        uint32_t now_tick = atomic_load_explicit(&port->maintenance_ticks,
                                                 memory_order_acquire);
        if (result == FX_BUSY && now_tick - posted_tick < FONT_LATE_POLL_TICKS)
            return;
        /* FX_BUSY past the window is a plugin that never acknowledged. */
        int font_rc = fx_z63_font_callback_result(result == FX_BUSY ? FX_TIMEOUT : result);
        atomic_store_explicit(&s_sequence, 0u, memory_order_release);
        port->fenestra_adapter.font_last_result = font_rc;
        fx_z63_note_activity(port, FX_Z63_ACT_FONT_RETRY);
        if (font_rc >= 0) {
            port->fenestra_adapter.font_armed = 1;
            port->fenestra_armed_mask |= feature_bit(Z63_FEATURE_ZH_FONT);
            for (uint32_t i = 0u; i < port->fenestra_adapter.gate.count; ++i) {
                if (port->fenestra_adapter.gate.entries[i].desc.kind == Z63_EXT_KIND_FONT) {
                    port->fenestra_adapter.gate.entries[i].armed = 1u;
                    port->fenestra_adapter.gate.entries[i].last_arm_result = 0;
                    port->fenestra_adapter.gate.armed_mask |= (UINT64_C(1) << i);
                    port->fenestra_adapter.gate.failed_arm_mask &= ~(UINT64_C(1) << i);
                }
            }
            z63_gate_sync_port_mirrors(port);
            fx_z63_menu_sync_projection(port);
        }
#if FX_Z63_DEV_DIAG
        /* Always refresh DIAG.TXT once the late font callback settles so
         * cameras and QEMU show the final font_armed/font_active state. */
        atomic_fetch_or_explicit(&port->boot_files_pending, 4u, memory_order_release);
#endif
        return;
    }

    if (!port->fenestra_adapter.gate.master_on ||
        port->fenestra_adapter.font_armed ||
        !fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_ZH_FONT))
        return;
    if (atomic_load_explicit(&s_attempts, memory_order_acquire) >= 3u)
        return;
    uint64_t now = fx_card_boot_clock_ms(0);
    uint64_t next = atomic_load_explicit(&s_next_try_ms, memory_order_acquire);
    if (next && now < next)
        return;
    if (!fx_z63_callback_attached(FX_Z63_CB_ZH_FONT))
        return;
    atomic_fetch_add_explicit(&s_attempts, 1u, memory_order_relaxed);
    atomic_store_explicit(&s_next_try_ms, now + 3000u, memory_order_release);
    int32_t posted = fx_z63_callback_post(FX_Z63_CB_ZH_FONT, FX_Z63_CB_FONT_BOOT,
                                          0u, 0u);
    if (posted < 0) {
        port->fenestra_adapter.font_last_result =
            fx_z63_font_callback_result((FxResult)(-posted));
        fx_z63_note_activity(port, FX_Z63_ACT_FONT_RETRY);
        return;
    }
    atomic_store_explicit(&s_sequence, (uint32_t)posted, memory_order_release);
    atomic_store_explicit(&s_posted_at_tick,
                          atomic_load_explicit(&port->maintenance_ticks, memory_order_relaxed),
                          memory_order_release);
}

int fx_z63_fenestra_gate_r3d_clear(FxZ63PortState *port)
{
    if (!port) return Z63_GATE_ERR_INVALID;
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return Z63_GATE_ERR_STATE;
    }
    atomic_store_explicit(&port->r3d_pending, 0u, memory_order_release);
    return r3d_set(port, 0) == 0 ? Z63_GATE_OK : Z63_GATE_ERR_ROLLBACK;
}

int fx_z63_fenestra_gate_r3d_restore(FxZ63PortState *port)
{
    if (!port) return Z63_GATE_ERR_INVALID;
    if (fx_z63_item51_record_busy()) {
        atomic_store_explicit(&port->r3d_last_result, FX_BUSY, memory_order_release);
        return Z63_GATE_ERR_STATE;
    }
    if (r3d_restore_selector(port) != 0) return Z63_GATE_ERR_ROLLBACK;
    atomic_store_explicit(&port->r3d_last_result, FX_OK, memory_order_release);
    return Z63_GATE_OK;
}

int fx_z63_fenestra_gate_set_master(FxZ63PortState *port, int on)
{
    if (!port || !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    if (fx_z63_item51_record_busy())
        return Z63_GATE_ERR_STATE;
    int rc = z63_fenestra_adapter_set_master(&port->fenestra_adapter, on);
    z63_gate_sync_port_mirrors(port);
    if (rc >= 0 && on)
        lut_config_restore_on_ready(port);
    else if (rc >= 0 && !on)
        atomic_store_explicit(&port->lut_config_restored, 0u,
                              memory_order_release);
    fx_z63_menu_sync_projection(port);
    if (!on) {
        fx_z63_item51_clear_opengate(port);
        if (fx_z63_prores_master_off)
            fx_z63_prores_master_off(port);
    }
    if (!on && fx_z63_debug_revoke)
        fx_z63_debug_revoke(port);
    if (rc >= 0 && fx_z63_boot_pkg_sync_notify)
        fx_z63_boot_pkg_sync_notify(port);
    return rc;
}

int fx_z63_fenestra_gate_set_feature(FxZ63PortState *port, uint32_t id_code, int on)
{
    if (!port || !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    if (id_code == Z63_FEATURE_ZH_FONT && !on)
        atomic_store_explicit(&s_font_user_off, 1u, memory_order_release);
    if (id_code == Z63_FEATURE_NRAW_OPENGATE && fx_z63_item51_record_busy())
        return Z63_GATE_ERR_STATE;
    if (id_code == Z63_FEATURE_R3D_NE && !on &&
        fx_z63_item51_record_busy() &&
        atomic_load_explicit(&port->r3d_written, memory_order_acquire))
        return Z63_GATE_ERR_STATE;
    int rc = z63_fenestra_adapter_set_feature(&port->fenestra_adapter, id_code, on);
    if (rc >= 0 && !on && id_code == Z63_FEATURE_VIDEO_COLOR_LUT &&
        z63_svc_video_color_disable)
        z63_svc_video_color_disable();
    z63_gate_sync_port_mirrors(port);
    if (rc >= 0 && id_code == Z63_FEATURE_3D_LUT) {
        if (on)
            lut_config_restore_on_ready(port);
        else
            atomic_store_explicit(&port->lut_config_restored, 0u,
                                  memory_order_release);
    }
    fx_z63_menu_sync_projection(port);
    if (rc >= 0 && fx_z63_boot_pkg_sync_notify)
        fx_z63_boot_pkg_sync_notify(port);
    return rc;
}

int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *port, uint32_t id_code)
{
    if (!port)
        return 0;
    return z63_fenestra_adapter_feature_enabled(&port->fenestra_adapter, id_code);
}

int fx_z63_fenestra_gate_restore_factory(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    atomic_store_explicit(&s_font_user_off, 1u, memory_order_release);
    if (fx_z63_item51_record_busy())
        return Z63_GATE_ERR_STATE;
    int rc = z63_fenestra_adapter_restore_factory(&port->fenestra_adapter);
    fx_z63_item51_clear_opengate(port);
    if (fx_z63_prores_master_off)
        fx_z63_prores_master_off(port);
    fx_z63_desq_hook_reset(port);
    atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
    if (fx_z63_blacklevel_clear_policy) fx_z63_blacklevel_clear_policy();
    fx_z63_af_overlay_port_reset(port);
    z63_gate_sync_port_mirrors(port);
    fx_z63_menu_sync_projection(port);
    if (fx_z63_debug_revoke)
        fx_z63_debug_revoke(port);
    if (rc >= 0 && fx_z63_boot_pkg_sync_notify)
        fx_z63_boot_pkg_sync_notify(port);
    return rc;
}

int fx_z63_fenestra_gate_dispatch(FxZ63PortState *port, void *row_handle,
                                  uint32_t event, uint32_t value)
{
    if (!port || !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    return z63_fenestra_adapter_dispatch(&port->fenestra_adapter, row_handle,
                                         event, value);
}

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    if (!port)
        return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return z63_fenestra_adapter_feature_allowed(&port->fenestra_adapter, id);
}
