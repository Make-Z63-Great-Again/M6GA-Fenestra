#include "services.h"
#include "core/ui_theme.h"
#include "port_abi/port_fn3.h"
#include "display_scene.h"
#include "rewrite_port.h"
#include "../native_menus/native_page_override.h"
#include "../native_menus/video_native_pages.h"
#include "../native_menus/imenu_strip.h"
#include "../native_menus/photo_native_pages.h"
#include "../native_menus/monitor_native_pages.h"
#include "../native_menus/ai_native_pages.h"
#include <stdatomic.h>

/* Reduced host builds omit the AF or theme service. */
#ifndef FX_FREESTANDING
#pragma weak fx_theme_tick
#pragma weak fx_z63_af_overlay_display
#pragma weak fx_z63_af_overlay_tick
#endif
extern FxResult fx_z63_af_overlay_display(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                         const FxServiceRequest *, FxServiceReply *);
extern void fx_z63_af_overlay_tick(void);

enum { MS_COUNT = FX_Z63_MS_END - 1u, TOTAL_COUNT = MS_COUNT + FX_Z63_SERVICE_COUNT };

static const FxZ63ModuleService *const k_services[MS_COUNT] = {
    [FX_Z63_MS_LANGUAGE - 1u] = &fx_z63_language_service,
    [FX_Z63_MS_GRID - 1u] = &fx_z63_grid_service,
    [FX_Z63_MS_SHUTTER_SOUND - 1u] = &fx_z63_shutter_sound_service,
    [FX_Z63_MS_ORIENTATION - 1u] = &fx_z63_orientation_service,
    [FX_Z63_MS_POWER_STATUS - 1u] = &fx_z63_power_status_service,
    [FX_Z63_MS_HIGHLIGHT - 1u] = &fx_z63_highlight_service,
    [FX_Z63_MS_AF_SUBJECTS - 1u] = &fx_z63_subjects_service,
    [FX_Z63_MS_AF_PREFER - 1u] = &fx_z63_prefer_service,
    [FX_Z63_MS_UI_THEME - 1u] = &fx_z63_ui_theme_service,
    [FX_Z63_MS_RECORD_SOUND - 1u] = &fx_z63_record_sound_service,
    [FX_Z63_MS_PHOTO_FINISH - 1u] = &fx_z63_photo_finish_service,
    [FX_Z63_MS_PHOTO_LOG - 1u] = &fx_z63_photo_log_service,
    [FX_Z63_MS_STABILIZER - 1u] = &fx_z63_stabilizer_service,
    [FX_Z63_MS_H265_RATE - 1u] = &fx_z63_h265_rate_service,
    [FX_Z63_MS_PRORES_GRADE - 1u] = &fx_z63_prores_grade_service,
    [FX_Z63_MS_MODULE_MEMORY - 1u] = &fx_z63_module_memory_service,
    [FX_Z63_MS_DISPLAY_SCENE - 1u] = 0,
    [FX_Z63_MS_AUDIO_FILTER - 1u] = &fx_z63_audio_capture_filter_service,
    [FX_Z63_MS_AI_MODEL - 1u] = &fx_z63_ai_model_service,
    [FX_Z63_MS_GYRO - 1u] = &fx_z63_gyro_service,
    [FX_Z63_MS_NLOG_NR - 1u] = &fx_z63_nlog_nr_service,
    [FX_Z63_MS_DESQUEEZE - 1u] = &fx_z63_desqueeze_service,
    [FX_Z63_MS_BLACKLEVEL - 1u] = &fx_z63_blacklevel_service,
    [FX_Z63_MS_RAW_PRECAPTURE - 1u] = &fx_z63_raw_precapture_service,
    [FX_Z63_MS_NRAW_TIER - 1u] = &fx_z63_nraw_tier_service,
    [FX_Z63_MS_R3D_NE - 1u] = &fx_z63_r3d_ne_service,
    [FX_Z63_MS_PHOTO_ENHANCE - 1u] = &fx_z63_photo_enhance_service,
    [FX_Z63_MS_PHOTO_TOOLS - 1u] = &fx_z63_photo_tools_service,
    [FX_Z63_MS_AF_OVERLAY - 1u] = &fx_z63_af_overlay_service,
    [FX_Z63_MS_FN3 - 1u] = &fx_z63_fn3_service,
    [FX_Z63_MS_VIDEO_COLOR - 1u] = &fx_z63_video_color_service,
    [FX_Z63_MS_VIDEO_TONE - 1u] = &fx_z63_video_tone_service,
    [FX_Z63_MS_VIDEO_LOG_DISPLAY - 1u] = &fx_z63_video_log_display_service,
    [FX_Z63_MS_OPENGATE - 1u] = &fx_z63_opengate_service,
    [FX_Z63_MS_LOG_CURVE_QUERY - 1u] = &fx_z63_log_curve_query_service,
    [FX_Z63_MS_LEGACY_TONE - 1u] = &fx_z63_legacy_tone_service,
    [FX_Z63_MS_VIDEO_PHOTO_LOG - 1u] = &fx_z63_video_photo_log_service,
};

static _Atomic uint64_t s_users[TOTAL_COUNT];

static const FxZ63ModuleService *service_at(uint32_t i) {
#if FX_Z63_SERVICE_COUNT
    if (i >= MS_COUNT) return fx_z63_service_registry[i - MS_COUNT].service;
#endif
    return k_services[i];
}

#if FX_Z63_SERVICE_COUNT
extern int fx_z63_app_ready(void);
#endif

FxResult fx_z63_module_service_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                        FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                        const FxServiceRequest *q, FxServiceReply *a) {
    (void)ctx;
    if (!b || !cookie || !token) return FX_ARGUMENT;
    uint32_t service = b->bytes;
    if (service < 1u || service > TOTAL_COUNT) return FX_ARGUMENT;
    if (service == FX_Z63_MS_DISPLAY_SCENE) {
        if (op != FX_RESOURCE_DETACH && op != FX_RESOURCE_PANIC && !fx_z63_port_master_on())
            return FX_INTERRUPTED;
#ifndef FX_FREESTANDING
        if (!fx_z63_af_overlay_display)
            return fx_z63_display_scene_resource(op, owner, token, cookie, q, a);
#endif
        return fx_z63_af_overlay_display(op, owner, token, cookie, q, a);
    }
    uint32_t i = service - 1u;
    const FxZ63ModuleService *svc = service_at(i);
    if (!svc) return FX_CAPABILITY;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (svc->shared) {
            FxResult r = svc->shared(op, owner, token, 0, 0);
            *cookie = 0u;
            return r;
        }
        uint64_t expected = token;
        if (atomic_compare_exchange_strong_explicit(&s_users[i], &expected, 0u,
                memory_order_acq_rel, memory_order_acquire))
            svc->stop();
        *cookie = 0u;
        return FX_OK;
    }
    if (!fx_z63_port_master_on()) return FX_INTERRUPTED;
#if FX_Z63_SERVICE_COUNT
    if (i >= MS_COUNT && !fx_z63_app_ready()) return FX_INTERRUPTED;
#endif
    if (op == FX_RESOURCE_ATTACH) {
        if (svc->shared) {
            FxResult r = svc->shared(op, owner, token, 0, 0);
            if (r == FX_OK) *cookie = token;
            return r;
        }
        uint64_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&s_users[i], &expected, token,
                memory_order_acq_rel, memory_order_acquire) || expected == token) {
            *cookie = token;
            return FX_OK;
        }
        return FX_BUSY;
    }
    if (op != FX_RESOURCE_CALL) return FX_CAPABILITY;
    if (!svc->shared && atomic_load_explicit(&s_users[i], memory_order_acquire) != token)
        return FX_STALE;
    if (!q || !a || q->arg[3] || q->arg[2] > UINT32_MAX) return FX_ARGUMENT;
    a->bytes = 0u;
    if (svc->shared) return svc->shared(op, owner, token, q, a);
    return svc->call(owner, (uint32_t)q->arg[2], q, a);
}

void fx_z63_module_services_stop_all(void) {
    for (uint32_t i = 0u; i < TOTAL_COUNT; ++i) {
        const FxZ63ModuleService *svc = service_at(i);
        if (!svc) continue;
        uint64_t prev = atomic_exchange_explicit(&s_users[i], 0u, memory_order_acq_rel);
        if (svc->stop && (svc->shared || prev))
            svc->stop();
    }
    fx_z63_burst_c40_shutdown();
    fx_z63_rewrite_shutdown();
    fx_z63_display_scene_stop_all();
    fx_z63_ai_native_stop();
    fx_z63_monitor_native_stop();
    fx_z63_photo_native_stop();
    fx_z63_imenu_stop();
    fx_z63_video_native_stop();
    fx_z63_menu_clear_page_overrides();
}

void fx_z63_module_services_tick(void) {
#ifndef FX_FREESTANDING
    if (fx_z63_af_overlay_tick)
#endif
        fx_z63_af_overlay_tick();
    fx_z63_stabilizer_tick();
    fx_z63_grid_tick();
    fx_z63_shutter_tick();
    fx_z63_gyro_tick();
#ifndef FX_FREESTANDING
    if (fx_theme_tick)
#endif
        fx_theme_tick();
#if defined(FX_CARD_PORT_INPUTS) && __has_include("fn3_sites.h")
    fx_z63_fn3_tick();
#endif
    fx_z63_rewrite_tick();
#if FX_Z63_SERVICE_COUNT
    if (!fx_z63_port_master_on() || !fx_z63_app_ready()) return;
    for (uint32_t i = MS_COUNT; i < TOTAL_COUNT; ++i) {
        const FxZ63ServiceRegistration *reg = &fx_z63_service_registry[i - MS_COUNT];
        if (reg->tick && (reg->service->shared || atomic_load_explicit(&s_users[i], memory_order_acquire)))
            reg->tick();
    }
#endif
}
