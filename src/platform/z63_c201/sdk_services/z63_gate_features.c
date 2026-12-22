#include "z63_gate_features.h"
#include "../fenestra_gate.h"
#include "../item51.h"
#include "../r3d_ne.h"
#include "../photo_tools.h"
#include "../photo_enhance.h"
#include "../storage_paths.h"
#include "../item51_runtime.h"
#include "../nlog_nr_runtime.h"
#include "../raw_precapture.h"
#include "../view_assist_runtime.h"
#include "../prores.h"
#include "../prores_writer_routes.h"
#include "../gyro_bridge.h"
#include "../nraw.h"
#include "../desqueeze_hook.h"
#include "z63_font.h"
#include "z63_ai.h"
#include "z63_af_overlay.h"
#include "z63_wav_shutter.h"
#include "z63_dehaze.h"
#include "z63_h265_quality.h"
#include "z63_pixel_shift.h"
#include "z63_feature_catalog.h"
#include "fenestra_memory.h"

extern FxResult z63_svc_raw_precapture_clear(FxZ63PortState *)
    __attribute__((weak));
extern void fx_z63_debug_revoke(FxZ63PortState *) __attribute__((weak));
extern int fx_z63_debug_arm(FxZ63PortState *) __attribute__((weak));
extern int fx_z63_debug_write_arm(FxZ63PortState *, int) __attribute__((weak));
extern void fx_z63_prores_master_off(FxZ63PortState *) __attribute__((weak));
extern void fx_z63_blacklevel_clear_policy(void) __attribute__((weak));
extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);

static uint64_t feature_bit(uint32_t id_code)
{
    return id_code < 64u ? (UINT64_C(1) << id_code) : 0u;
}

int z63_gate_feature_arm(void *ctx, const z63_extension_desc_t *desc)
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
        } else if (z63_gate_r3d_apply(port, 1) != 0) {
            /* Keep a failed idle-time install retryable from maintenance. */
            atomic_store_explicit(&port->r3d_pending, 1u, memory_order_release);
        }
    }
    switch (desc->id_code) {
    case Z63_FEATURE_ZH_FONT: {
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

int z63_gate_feature_rollback(void *ctx, const z63_extension_desc_t *desc)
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

int z63_gate_feature_reset(void *ctx, const z63_extension_desc_t *desc)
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

