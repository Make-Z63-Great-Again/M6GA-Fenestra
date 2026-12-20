#include "fenestra_gate.h"
#include "item51.h"
#include "r3d_ne.h"
#include "photo_tools.h"
#include "photo_enhance.h"
#include "storage_paths.h"
#include "item51_runtime.h"
#include "nlog_nr_runtime.h"
#include "view_assist_runtime.h"
#include "prores.h"
#include "prores_writer.h"
#include "prores_writer_routes.h"
#include "wav_shutter.h"
#include "dehaze.h"
#include "z63_feature_catalog.h"
#include "fenestra_memory.h"
#include "save_diag.h"
#include "gyro_sidecar.h"
static char *fx_strchr(char *s, int c) { while (*s && *s != (char)c) ++s; return *s ? s : 0; }
static int fx_strcmp(const char *a, const char *b) { while (*a && *a == *b) { ++a; ++b; } return (unsigned char)*a - (unsigned char)*b; }
#define strchr fx_strchr
#define strcmp fx_strcmp
#include "../../card_boot_native.h"

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
extern void fx_z63_debug_revoke(FxZ63PortState *) __attribute__((weak));
extern int fx_z63_debug_arm(FxZ63PortState *) __attribute__((weak));
extern int fx_z63_debug_write_arm(FxZ63PortState *, int) __attribute__((weak));
extern void fx_z63_prores_master_off(FxZ63PortState *) __attribute__((weak));
extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *, uint32_t);

#define GATE_CFG_PATH FX_Z63_CONFIG_DIR "\\GATE.CFG"
#define MODULES_CFG_PATH FX_Z63_CONFIG_DIR "\\MODULES.CFG"
#define GATE_CFG_MAGIC "FXGT3\0\0"
#define GATE_CFG_MAGIC_V2 "FXGT2\0\0"
#define GATE_CFG_MAGIC_V1 "FXGT1\0\0"

typedef struct {
    char magic[8];
    uint32_t master_on;
    uint32_t enabled_mask;
    uint32_t enabled_mask_high;
    uint32_t crc32;
} GateCfgRecord;
_Static_assert(sizeof(GateCfgRecord) == 24u, "gate cfg v3 record layout");

typedef struct {
    char magic[8];
    uint32_t master_on;
    uint32_t enabled_mask;
    uint32_t crc32;
} GateCfgRecordV2;
_Static_assert(sizeof(GateCfgRecordV2) == 20u, "gate cfg v2 record layout");

typedef struct {
    char magic[8];
    uint32_t master_on;
    uint32_t crc32;
} GateCfgRecordV1;
_Static_assert(sizeof(GateCfgRecordV1) == 16u, "gate cfg v1 record layout");

static uint32_t gate_crc32_update(uint32_t crc, const void *data, size_t bytes)
{
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return crc;
}

static uint32_t gate_crc32(const void *data, size_t bytes)
{
    return ~gate_crc32_update(UINT32_C(0xffffffff), data, bytes);
}

static FxZ63SaveDiag s_gate_save_diag;

static void gate_diag_set(uint32_t step, uint32_t rc, uint32_t bytes)
{
    s_gate_save_diag.step = step;
    s_gate_save_diag.rc = rc;
    s_gate_save_diag.bytes = bytes;
}

const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void)
{
    return &s_gate_save_diag;
}

static void sync_port_mirrors(FxZ63PortState *port)
{
    atomic_store_explicit(&port->font_active,
                          port->fenestra_adapter.font_armed ? 1u : 0u,
                          memory_order_release);
    atomic_store_explicit(&port->fenestra_master_on,
                          port->fenestra_adapter.gate.master_on ? 1u : 0u,
                          memory_order_release);
    atomic_store_explicit(&port->item51.master,
                          port->fenestra_adapter.gate.master_on ? FX_Z63_MASTER_ON : FX_Z63_MASTER_OFF,
                          memory_order_release);
    if (!port->fenestra_adapter.gate.master_on) {
        atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
        atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
        port->af_overlay_state.master_enabled = false;
        port->af_overlay_state.custom_active = false;
        port->af_overlay_reason = AFCG_OK;
    }
}

static void lut_config_restore_on_ready(FxZ63PortState *port)
{
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_3D_LUT)) {
        if (port)
            atomic_store_explicit(&port->lut_config_restored, 0u,
                                  memory_order_release);
        return;
    }
    if (atomic_load_explicit(&port->lut_config_restored, memory_order_acquire))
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
    case Z63_FEATURE_GYRO_GCSV:
        fx_z63_gyro_set_enabled(port, 1);
        if (atomic_load_explicit(&port->gyro.app_ready, memory_order_acquire) &&
            fx_z63_gyro_route_set(port, 1) < 0) {
            fx_z63_gyro_set_enabled(port, 0);
            return Z63_GATE_ERR_ARM;
        }
        break;
    case Z63_FEATURE_NLOG_NR:
        {
        uint32_t native = 0u;
        if (fx_z63_video_native_get(FX_Z63_NLOG_NR_LEVEL_KEY, &native) == 1u &&
            native < FX_Z63_NLOG_NR_COUNT) {
            atomic_store_explicit(&port->item51.nlog_nr, native, memory_order_release);
            atomic_store_explicit(&port->item51.nlog_nr_selected, 1u,
                                  memory_order_release);
        }
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_NLOG_NR,
                                 memory_order_release);
        }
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
        if (fx_z63_debug_write_arm &&
            fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_CARD_WRITE) &&
            !fx_z63_debug_write_arm(port, 1))
            return Z63_GATE_ERR_ARM;
        break;
    case Z63_FEATURE_CARD_WRITE:
        if (fx_z63_debug_write_arm && !fx_z63_debug_write_arm(port, 1))
            return Z63_GATE_ERR_ARM;
        break;
    case Z63_FEATURE_DEHAZE:
        if (fx_z63_dehaze_arm(port) != FX_OK)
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
    case Z63_FEATURE_GYRO_GCSV:
        fx_z63_gyro_set_enabled(port, 0);
        (void)fx_z63_gyro_route_set(port, 0);
        break;
    case Z63_FEATURE_NRAW_TIER:
        atomic_store_explicit(&port->nraw.bound, 0u, memory_order_release);
        atomic_store_explicit(&port->nraw.phase, FX_Z63_NRAW_IDLE, memory_order_release);
        break;
    case Z63_FEATURE_H265_QUALITY:
#ifdef FX_Z63_H265_QUALITY
        atomic_store_explicit(&port->h265.state, 0u, memory_order_release);
#endif
        break;
    case Z63_FEATURE_PRO_RES_CTRL:
        (void)fx_z63_prores_restore(port, 0u);
#if FX_Z63_PRO_RES_WRITER
        fx_z63_prores_writer_restore(port);
#endif
        break;
    case Z63_FEATURE_R3D_NE:
        if (fx_z63_fenestra_gate_r3d_clear(port) != Z63_GATE_OK)
            return Z63_GATE_ERR_ROLLBACK;
        if (!atomic_load_explicit(&port->r3d_written, memory_order_acquire))
            atomic_store_explicit(&port->r3d_saved_valid, 0u, memory_order_release);
        break;
    case Z63_FEATURE_DESQUEEZE:
        atomic_store_explicit(&port->item51.desqueeze, FX_Z63_DESQ_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.last_mask_ratio, FX_Z63_DESQ_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
        break;
    case Z63_FEATURE_PAIRED_HDR:
        if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_ARMED)
            atomic_store_explicit(&port->record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
        atomic_store_explicit(&port->record.bound, 0u, memory_order_release);
        break;
    case Z63_FEATURE_VIDEO_COLOR_LUT:
        if (fx_z63_assets_log_rollback(port) < 0)
            return Z63_GATE_ERR_ROLLBACK;
        break;
    case Z63_FEATURE_AI_MODEL_SWITCH:
        if (fx_z63_assets_models_rollback(port) < 0)
            return Z63_GATE_ERR_ROLLBACK;
        fx_z63_ai_reset(port);
        break;
    case Z63_FEATURE_AF_SUBJECT_OVERLAY:
        atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
        port->af_overlay_state.master_enabled = false;
        port->af_overlay_state.custom_active = false;
        port->af_overlay_reason = AFCG_OK;
        break;
    case Z63_FEATURE_PIXEL_SHIFT:
        fx_z63_pixel_shift_reset(port);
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
    case Z63_FEATURE_DEHAZE:
        if (fx_z63_dehaze_rollback(port) != FX_OK)
            return Z63_GATE_ERR_ROLLBACK;
        break;
    case Z63_FEATURE_WAV_SHUTTER:
        fx_z63_wav_shutter_rollback(port);
        break;
    case Z63_FEATURE_NLOG_NR:
        {
        int restored = fx_z63_nlog_nr_restore(port);
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_NLOG_NR,
                                  memory_order_release);
        reset_item51_extension(port, FX_Z63_ITEM51_ALLOW_NLOG_NR);
        if (restored < 0)
            return Z63_GATE_ERR_ROLLBACK;
        }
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
        if (fx_z63_photo_tools_rollback(port) != FX_OK)
            return Z63_GATE_ERR_ROLLBACK;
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
        atomic_store_explicit(&port->item51.nraw_selected, 0u, memory_order_release);
        atomic_store_explicit(&port->item51.nraw_tier, 3u, memory_order_release);
        break;
    case Z63_FEATURE_H265_QUALITY:
#ifdef FX_Z63_H265_QUALITY
        atomic_store_explicit(&port->h265.state, 0u, memory_order_release);
#endif
        atomic_store_explicit(&port->item51.h265_selected, 0u, memory_order_release);
        atomic_store_explicit(&port->item51.h265_tier, 0u, memory_order_release);
        break;
    case Z63_FEATURE_PRO_RES_CTRL:
        port->prores_grade = 0u;
        port->prores_captured = 0u;
        port->prores_pending = 0u;
        atomic_store_explicit(&port->prores_deferred, 0u, memory_order_release);
        break;
    case Z63_FEATURE_DESQUEEZE:
        atomic_store_explicit(&port->item51.desqueeze, FX_Z63_DESQ_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.last_mask_ratio, FX_Z63_DESQ_OFF, memory_order_release);
        atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
        break;
    case Z63_FEATURE_PAIRED_HDR:
        port->record.cfg_lo = 0u;
        port->record.cfg_hi = 0u;
        break;
    case Z63_FEATURE_PIXEL_SHIFT:
        fx_z63_pixel_shift_reset(port);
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

typedef struct {
    char magic[4];
    uint32_t version;
    uint32_t count;
    uint32_t bytes;
    uint32_t crc32;
} ModulesCfgHeader;
_Static_assert(sizeof(ModulesCfgHeader) == FX_Z63_MODULES_CFG_HEADER_BYTES, "modules cfg header layout");

static int load_modules_cfg(int *out_master_on, uint64_t *out_enabled_mask)
{
    int32_t mfd = fx_card_boot_open(0, MODULES_CFG_PATH, FX_TEXT_READ);
    if (mfd < 0) return 0;
    uint8_t raw[FX_Z63_MODULES_CFG_HEADER_BYTES];
    char body[FX_Z63_CFG_MAX_BYTES - FX_Z63_MODULES_CFG_HEADER_BYTES + 1u];
    ModulesCfgHeader h;
    memset(&h, 0, sizeof(h));
    uint32_t got_header = 0u, rc = 0u;
    while (got_header < sizeof(raw)) {
        uint32_t chunk = 0u;
        rc = fx_card_boot_read_native(0, mfd, raw + got_header,
                                      (uint32_t)sizeof(raw) - got_header, &chunk);
        if (rc != 0u || chunk == 0u || chunk > sizeof(raw) - got_header) break;
        got_header += chunk;
    }
    int header_ok = rc == 0u && got_header == sizeof(raw);
    if (header_ok) {
        memcpy(&h, raw, sizeof(h));
        header_ok = memcmp(h.magic, FX_Z63_MODULES_CFG_MAGIC, 4u) == 0 &&
                    h.version == FX_Z63_MODULES_CFG_VERSION &&
                    h.count >= 1u && h.count <= 64u &&
                    h.bytes >= 1u &&
                    h.bytes <= FX_Z63_CFG_MAX_BYTES - FX_Z63_MODULES_CFG_HEADER_BYTES;
    }
    if (!header_ok) {
        (void)fx_card_boot_close(0, mfd);
        return 0;
    }
    uint32_t got_body = 0u;
    while (got_body < h.bytes) {
        uint32_t chunk = 0u;
        rc = fx_card_boot_read_native(0, mfd, body + got_body, h.bytes - got_body, &chunk);
        if (rc != 0u || chunk == 0u || chunk > h.bytes - got_body) break;
        got_body += chunk;
    }
    uint8_t extra = 0u;
    uint32_t extra_got = 0u, extra_rc = 0u;
    if (rc == 0u && got_body == h.bytes)
        extra_rc = fx_card_boot_read_native(0, mfd, &extra, 1u, &extra_got);
    uint32_t closed = fx_card_boot_close(0, mfd);
    if (rc != 0u || got_body != h.bytes || extra_rc != 0u || extra_got != 0u || closed != 0u)
        return 0;
    uint32_t crc = gate_crc32_update(UINT32_C(0xffffffff), raw, 16u);
    crc = ~gate_crc32_update(crc, body, h.bytes);
    if (crc != h.crc32) return 0;

    body[h.bytes] = 0;
    int master = 0;
    uint64_t mask = 0u;
    uint32_t lines = 0u;
    size_t catalog_count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&catalog_count);
    char *line = body;
    while (*line) {
        char *end = strchr(line, '\n');
        if (!end || end == line) return 0;
        *end = 0;
        char *eq = strchr(line, '=');
        if (!eq || eq == line || (eq[1] != '0' && eq[1] != '1') || eq[2] != 0)
            return 0;
        *eq = 0;
        ++lines;
        int on = eq[1] == '1';
        if (!strcmp(line, "master")) {
            master = on;
        } else {
            for (size_t i = 0u; i < catalog_count && i < 64u; ++i)
                if (!strcmp(line, catalog[i].id)) {
                    if (on) mask |= UINT64_C(1) << i;
                    break;
                }
        }
        line = end + 1;
    }
    if (lines != h.count) return 0;
    *out_master_on = master;
    *out_enabled_mask = mask;
    return 1;
}

static int host_state_load(void *ctx, int *out_master_on,
                           uint64_t *out_enabled_mask)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!out_master_on || !out_enabled_mask)
        return Z63_GATE_ERR_INVALID;
    if (port)
        atomic_store_explicit(&port->fenestra_config_loaded, 0u, memory_order_release);
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        if (port)
            atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
        return Z63_GATE_ERR_STATE;
    }
    /* V4 module switches are keyed by manifest id. Read this catalog before
     * when no persisted GATE.CFG exists. */
    int32_t gate_probe = fx_card_boot_open(0, GATE_CFG_PATH, FX_TEXT_READ);
    if (gate_probe >= 0) (void)fx_card_boot_close(0, gate_probe);
    if (gate_probe < 0 && load_modules_cfg(out_master_on, out_enabled_mask)) {
        if (port)
            atomic_store_explicit(&port->fenestra_config_loaded, 1u, memory_order_release);
        return 1;
    }
    int32_t fd = fx_card_boot_open(0, GATE_CFG_PATH, FX_TEXT_READ);
    if (fd < 0)
        return 0; /* Absent on first boot: adapter defaults master switch ON. */
    uint8_t raw[sizeof(GateCfgRecord)];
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
    if (total == sizeof(GateCfgRecord)) {
        GateCfgRecord rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, GATE_CFG_MAGIC, sizeof(rec.magic)) != 0) {
            if (port)
                atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
            return Z63_GATE_ERR_STATE;
        }
        uint32_t expected_crc = gate_crc32(&rec, offsetof(GateCfgRecord, crc32));
        if (rec.crc32 != expected_crc) {
            if (port)
                atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
            return Z63_GATE_ERR_STATE;
        }
        if (port)
            atomic_store_explicit(&port->fenestra_config_loaded, 1u, memory_order_release);
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = (uint64_t)rec.enabled_mask |
                            ((uint64_t)rec.enabled_mask_high << 32);
        return 1;
    }
    if (total == sizeof(GateCfgRecordV2)) {
        GateCfgRecordV2 rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, GATE_CFG_MAGIC_V2, sizeof(rec.magic)) != 0) {
            if (port)
                atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
            return Z63_GATE_ERR_STATE;
        }
        uint32_t expected_crc = gate_crc32(&rec, offsetof(GateCfgRecordV2, crc32));
        if (rec.crc32 != expected_crc) {
            if (port)
                atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
            return Z63_GATE_ERR_STATE;
        }
        if (port)
            atomic_store_explicit(&port->fenestra_config_loaded, 1u, memory_order_release);
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        *out_enabled_mask = rec.enabled_mask;
        return 1;
    }
    if (total == sizeof(GateCfgRecordV1)) {
        GateCfgRecordV1 rec;
        memcpy(&rec, raw, sizeof(rec));
        if (memcmp(rec.magic, GATE_CFG_MAGIC_V1, sizeof(rec.magic)) != 0) {
            if (port)
                atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
            return Z63_GATE_ERR_STATE;
        }
        uint32_t expected_crc = gate_crc32(&rec, offsetof(GateCfgRecordV1, crc32));
        if (rec.crc32 != expected_crc) {
            if (port)
                atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
            return Z63_GATE_ERR_STATE;
        }
        if (port)
            atomic_store_explicit(&port->fenestra_config_loaded, 1u, memory_order_release);
        *out_master_on = rec.master_on != 0u ? 1 : 0;
        /* FXGT1 predates the independently opt-in LUT, Open Gate and card-write bits. */
        *out_enabled_mask = UINT64_C(0x01ffffff);
        return 1;
    }
    if (port)
        atomic_store_explicit(&port->fenestra_config_loaded, 2u, memory_order_release);
    return Z63_GATE_ERR_STATE;
}

static int gate_verify_exact_record_readback(const GateCfgRecord *expected)
{
    if (!expected || fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        gate_diag_set(5u, 0u, 0u);
        return Z63_GATE_ERR_STORE;
    }
    int32_t fd = fx_card_boot_open(0, GATE_CFG_PATH, FX_TEXT_READ);
    if (fd < 0) {
        gate_diag_set(5u, (uint32_t)fd, 0u);
        return Z63_GATE_ERR_STORE;
    }
    uint8_t raw[sizeof(GateCfgRecord) + 1u];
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
        gate_diag_set(6u, read_rc, total);
        return Z63_GATE_ERR_STORE;
    }
    if (closed != 0u) {
        gate_diag_set(7u, closed, total);
        return Z63_GATE_ERR_STORE;
    }
    if (total != sizeof(GateCfgRecord) ||
        memcmp(raw, expected, sizeof(GateCfgRecord)) != 0) {
        gate_diag_set(8u, 0u, total);
        return Z63_GATE_ERR_STORE;
    }
    GateCfgRecord got;
    memcpy(&got, raw, sizeof(got));
    if (memcmp(got.magic, GATE_CFG_MAGIC, sizeof(got.magic)) != 0 ||
        gate_crc32(&got, offsetof(GateCfgRecord, crc32)) != got.crc32) {
        gate_diag_set(8u, 0u, total);
        return Z63_GATE_ERR_STORE;
    }
    return Z63_GATE_OK;
}

static int append_text(char *buf, uint32_t cap, uint32_t *used, const char *s)
{
    while (*s) {
        if (*used + 1u >= cap) return 0;
        buf[(*used)++] = *s++;
    }
    buf[*used] = 0;
    return 1;
}

static int gate_write_modules_cfg(int master_on, uint64_t enabled_mask)
{
    size_t catalog_count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&catalog_count);
    if (!catalog || !catalog_count) return Z63_GATE_ERR_STATE;
    if (catalog_count > 63u) return Z63_GATE_ERR_STATE;
    char body[FX_Z63_CFG_MAX_BYTES - FX_Z63_MODULES_CFG_HEADER_BYTES + 1u];
    uint32_t used = 0u;
    body[0] = 0;
    if (!append_text(body, sizeof(body), &used, master_on ? "master=1\n" : "master=0\n"))
        return Z63_GATE_ERR_STORE;
    for (size_t i = 0u; i < catalog_count && i < 64u; ++i) {
        int on = (enabled_mask & (UINT64_C(1) << i)) != 0u ? 1 : 0;
        if (!append_text(body, sizeof(body), &used, catalog[i].id) ||
            !append_text(body, sizeof(body), &used, on ? "=1\n" : "=0\n"))
            return Z63_GATE_ERR_STORE;
    }
    uint8_t out[FX_Z63_CFG_MAX_BYTES];
    ModulesCfgHeader h;
    memcpy(h.magic, FX_Z63_MODULES_CFG_MAGIC, 4u);
    h.version = FX_Z63_MODULES_CFG_VERSION;
    h.count = (uint32_t)catalog_count + 1u;
    h.bytes = used;
    h.crc32 = 0u;
    uint32_t total = FX_Z63_MODULES_CFG_HEADER_BYTES + used;
    if (total > sizeof(out)) return Z63_GATE_ERR_STORE;
    memcpy(out, &h, sizeof(h));
    memcpy(out + FX_Z63_MODULES_CFG_HEADER_BYTES, body, used);
    uint32_t crc = gate_crc32_update(UINT32_C(0xffffffff), out, 16u);
    crc = ~gate_crc32_update(crc, out + FX_Z63_MODULES_CFG_HEADER_BYTES, used);
    memcpy(out + 16u, &crc, 4u);
    FxZ63SaveDiag modules_diag;
    memset(&modules_diag, 0, sizeof(modules_diag));
    if (fx_z63_cfg_store(MODULES_CFG_PATH, out, total, &modules_diag) != 0) {
        gate_diag_set(modules_diag.step, modules_diag.rc, modules_diag.bytes);
        return Z63_GATE_ERR_STORE;
    }
    return Z63_GATE_OK;
}

static int host_state_save(void *ctx, int master_on, uint64_t enabled_mask)
{
    (void)ctx;
    gate_diag_set(0u, 0u, 0u);
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) {
        gate_diag_set(1u, 0u, 0u);
        return Z63_GATE_ERR_STORE;
    }
    GateCfgRecord rec;
    memcpy(rec.magic, GATE_CFG_MAGIC, sizeof(rec.magic));
    rec.master_on = master_on ? 1u : 0u;
    rec.enabled_mask = (uint32_t)enabled_mask;
    rec.enabled_mask_high = (uint32_t)(enabled_mask >> 32);
    rec.crc32 = gate_crc32(&rec, offsetof(GateCfgRecord, crc32));
    if (fx_z63_cfg_store(GATE_CFG_PATH, &rec, (uint32_t)sizeof(rec),
                         &s_gate_save_diag) != 0)
        return Z63_GATE_ERR_STORE;
    int readback = gate_verify_exact_record_readback(&rec);
    if (readback != Z63_GATE_OK) return readback;
    return gate_write_modules_cfg(master_on, enabled_mask);
}

int fx_z63_fenestra_gate_boot(FxZ63PortState *port)
{
    if (!port)
        return Z63_GATE_ERR_INVALID;
    if (atomic_load_explicit(&port->fenestra_booted, memory_order_acquire)) {
        if (port->fenestra_adapter.gate.master_on &&
            !port->no_hif && !port->fenestra_adapter.font_armed &&
            fx_z63_fenestra_gate_feature_enabled(port, Z63_FEATURE_ZH_FONT)) {
            int font_rc = z63_font_enable(port->fenestra_adapter.font,
                                          port->fenestra_adapter.font_path);
            port->fenestra_adapter.font_last_result = font_rc;
            if (font_rc >= 0) {
                port->fenestra_adapter.font_armed = 1;
                for (uint32_t i = 0u; i < port->fenestra_adapter.gate.count; ++i) {
                    if (port->fenestra_adapter.gate.entries[i].desc.kind == Z63_EXT_KIND_FONT) {
                        port->fenestra_adapter.gate.entries[i].armed = 1u;
                        port->fenestra_adapter.gate.entries[i].last_arm_result = 0;
                        port->fenestra_adapter.gate.armed_mask |= (UINT64_C(1) << i);
                        port->fenestra_adapter.gate.failed_arm_mask &= ~(UINT64_C(1) << i);
                    }
                }
            }
            sync_port_mirrors(port);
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
        .menu_register = fx_z63_menu_ext_register,
        .menu_show = fx_z63_menu_ext_show,
        .menu_unregister = fx_z63_menu_ext_unregister,
        .menu_event = fx_z63_menu_ext_event,
        .state_load = host_state_load,
        .state_save = host_state_save,
    };
    port->fenestra_allowed_fn = z63_fenestra_adapter_feature_allowed;
    atomic_store_explicit(&port->fenestra_gate_enforced, 1u, memory_order_release);
    int rc = z63_fenestra_adapter_init(&port->fenestra_adapter, &host,
                                       &backend->font, Z63_FENESTRA_FONT_PATH);
    if (rc < 0)
        return rc;
#ifdef FX_Z63_EMBEDDED
    /* Keep the original catalog indices: GATE.CFG persists those indices. */
    z63_extension_gate_t *gate = &port->fenestra_adapter.gate;
    for (uint32_t i = 0; i < gate->count; ++i) {
        z63_extension_desc_t *desc = &gate->entries[i].desc;
        /* In the menu-only experiment keep stock HIF tables even if a
         * previous session enabled the built-in font in GATE.CFG. */
        if (desc->id_code == Z63_FEATURE_ZH_FONT ? port->no_hif != 0u :
            !(port->installed_wlm & z63_wlm_bit(desc->id_code)))
            desc->flags |= Z63_EXT_FLAG_HIDDEN;
    }
#endif
    rc = z63_fenestra_adapter_boot(&port->fenestra_adapter);
    atomic_store_explicit(&port->fenestra_booted, 1u, memory_order_release);
    sync_port_mirrors(port);
    if (rc >= 0)
        lut_config_restore_on_ready(port);
    else
        atomic_store_explicit(&port->lut_config_restored, 0u,
                              memory_order_release);
    fx_z63_menu_sync_projection(port);
    return rc;
}

int fx_z63_fenestra_gate_r3d_retry(FxZ63PortState *port)
{
    return r3d_retry_pending(port);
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
    sync_port_mirrors(port);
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
    return rc;
}

int fx_z63_fenestra_gate_set_feature(FxZ63PortState *port, uint32_t id_code, int on)
{
    if (!port || !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    if (id_code == Z63_FEATURE_NRAW_OPENGATE && fx_z63_item51_record_busy())
        return Z63_GATE_ERR_STATE;
    if (id_code == Z63_FEATURE_R3D_NE && !on &&
        fx_z63_item51_record_busy() &&
        atomic_load_explicit(&port->r3d_written, memory_order_acquire))
        return Z63_GATE_ERR_STATE;
    int rc = z63_fenestra_adapter_set_feature(&port->fenestra_adapter, id_code, on);
    sync_port_mirrors(port);
    if (rc >= 0 && id_code == Z63_FEATURE_3D_LUT) {
        if (on)
            lut_config_restore_on_ready(port);
        else
            atomic_store_explicit(&port->lut_config_restored, 0u,
                                  memory_order_release);
    }
    fx_z63_menu_sync_projection(port);
    return rc;
}

int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *port, uint32_t id_code)
{
    if (!port)
        return 0;
    return z63_fenestra_adapter_feature_enabled(&port->fenestra_adapter, id_code);
}

int fx_z63_fenestra_gate_module_eligible(const FxZ63PortState *port, uint32_t id_code)
{
    if (!port)
        return 0;
    uint32_t state = atomic_load_explicit(&port->fenestra_config_loaded, memory_order_acquire);
    if (state == 2u)
        return 0;
    if (state == 0u)
        return 1;
    return fx_z63_fenestra_gate_feature_enabled(port, id_code);
}

int fx_z63_fenestra_gate_restore_factory(FxZ63PortState *port)
{
    if (!port || !atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        return Z63_GATE_ERR_INVALID;
    if (fx_z63_item51_record_busy())
        return Z63_GATE_ERR_STATE;
    int rc = z63_fenestra_adapter_restore_factory(&port->fenestra_adapter);
    fx_z63_item51_clear_opengate(port);
    if (fx_z63_prores_master_off)
        fx_z63_prores_master_off(port);
    atomic_store_explicit(&port->item51.desqueeze, FX_Z63_DESQ_OFF, memory_order_release);
    atomic_store_explicit(&port->item51.last_mask_ratio, FX_Z63_DESQ_OFF, memory_order_release);
    atomic_store_explicit(&port->item51.window_rows, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.blacklevel_stills, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
    port->af_overlay_state.master_enabled = false;
    port->af_overlay_state.custom_active = false;
    port->af_overlay_reason = AFCG_OK;
    sync_port_mirrors(port);
    fx_z63_menu_sync_projection(port);
    if (fx_z63_debug_revoke)
        fx_z63_debug_revoke(port);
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
