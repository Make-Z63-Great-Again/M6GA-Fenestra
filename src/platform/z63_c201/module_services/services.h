/* Milestone 2B + 3A PIE-linked module services for Nikon Z6III C2.01.
 * Compiled solely in build_card_fenestra.py PIE Port link (never in Core). */
#ifndef FENESTRA_Z63_MODULE_SERVICES_H
#define FENESTRA_Z63_MODULE_SERVICES_H

#include "fenestra_platform.h"
#include "registry.h"

enum {
    FX_Z63_MS_LANGUAGE = 1u,
    FX_Z63_MS_GRID,
    FX_Z63_MS_SHUTTER_SOUND,
    FX_Z63_MS_ORIENTATION,
    FX_Z63_MS_POWER_STATUS,
    FX_Z63_MS_HIGHLIGHT,
    FX_Z63_MS_AF_SUBJECTS,
    FX_Z63_MS_AF_PREFER,
    FX_Z63_MS_UI_THEME,
    FX_Z63_MS_RECORD_SOUND,
    FX_Z63_MS_PHOTO_FINISH,
    FX_Z63_MS_PHOTO_LOG,
    FX_Z63_MS_STABILIZER,
    FX_Z63_MS_H265_RATE,
    FX_Z63_MS_PRORES_GRADE,
    FX_Z63_MS_MODULE_MEMORY,
    FX_Z63_MS_DISPLAY_SCENE,
    FX_Z63_MS_AUDIO_FILTER,
    FX_Z63_MS_AI_MODEL,
    FX_Z63_MS_GYRO,
    FX_Z63_MS_NLOG_NR,
    FX_Z63_MS_DESQUEEZE,
    FX_Z63_MS_BLACKLEVEL,
    FX_Z63_MS_RAW_PRECAPTURE,
    FX_Z63_MS_NRAW_TIER,
    FX_Z63_MS_R3D_NE,
    FX_Z63_MS_PHOTO_ENHANCE,
    FX_Z63_MS_PHOTO_TOOLS,
    FX_Z63_MS_AF_OVERLAY,
    FX_Z63_MS_FN3,
    FX_Z63_MS_VIDEO_COLOR,
    FX_Z63_MS_VIDEO_TONE,
    FX_Z63_MS_VIDEO_LOG_DISPLAY,
    FX_Z63_MS_OPENGATE,
    FX_Z63_MS_LOG_CURVE_QUERY,
    FX_Z63_MS_LEGACY_TONE,
    FX_Z63_MS_VIDEO_PHOTO_LOG,
    FX_Z63_MS_END
};

typedef struct FxZ63ModuleService {
    FxResult (*call)(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
    void (*stop)(void);
    FxResult (*shared)(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                       const FxServiceRequest *q, FxServiceReply *a);
} FxZ63ModuleService;

extern const FxZ63ModuleService fx_z63_language_service;
extern const FxZ63ModuleService fx_z63_grid_service;
extern const FxZ63ModuleService fx_z63_shutter_sound_service;
extern const FxZ63ModuleService fx_z63_orientation_service;
extern const FxZ63ModuleService fx_z63_power_status_service;
extern const FxZ63ModuleService fx_z63_highlight_service;
extern const FxZ63ModuleService fx_z63_subjects_service;
extern const FxZ63ModuleService fx_z63_prefer_service;
extern const FxZ63ModuleService fx_z63_ui_theme_service;
extern const FxZ63ModuleService fx_z63_record_sound_service;
extern const FxZ63ModuleService fx_z63_photo_finish_service;
extern const FxZ63ModuleService fx_z63_photo_log_service;
extern const FxZ63ModuleService fx_z63_stabilizer_service;
extern const FxZ63ModuleService fx_z63_h265_rate_service;
extern const FxZ63ModuleService fx_z63_prores_grade_service;
extern const FxZ63ModuleService fx_z63_module_memory_service;
extern const FxZ63ModuleService fx_z63_audio_capture_filter_service;
extern const FxZ63ModuleService fx_z63_ai_model_service;
extern const FxZ63ModuleService fx_z63_gyro_service;
extern const FxZ63ModuleService fx_z63_nlog_nr_service;
extern const FxZ63ModuleService fx_z63_desqueeze_service;
extern const FxZ63ModuleService fx_z63_blacklevel_service;
extern const FxZ63ModuleService fx_z63_raw_precapture_service;
extern const FxZ63ModuleService fx_z63_nraw_tier_service;
extern const FxZ63ModuleService fx_z63_r3d_ne_service;
extern const FxZ63ModuleService fx_z63_photo_enhance_service;
extern const FxZ63ModuleService fx_z63_photo_tools_service;
extern const FxZ63ModuleService fx_z63_af_overlay_service;
extern const FxZ63ModuleService fx_z63_fn3_service;
extern const FxZ63ModuleService fx_z63_video_color_service;
extern const FxZ63ModuleService fx_z63_video_tone_service;
extern const FxZ63ModuleService fx_z63_video_log_display_service;
extern const FxZ63ModuleService fx_z63_opengate_service;
extern const FxZ63ModuleService fx_z63_log_curve_query_service;
extern const FxZ63ModuleService fx_z63_legacy_tone_service;
extern const FxZ63ModuleService fx_z63_video_photo_log_service;

extern void fx_z63_stabilizer_tick(void);
extern void fx_z63_grid_tick(void);
extern void fx_z63_shutter_tick(void);
extern void fx_z63_gyro_tick(void);
extern void fx_z63_nlog_nr_tick(void);
extern void fx_z63_burst_c40_tick(int enabled);
extern void fx_z63_burst_c40_shutdown(void);
extern void fx_z63_audio_filter_set_enabled(int enabled);
extern int fx_z63_port_master_on(void);

static inline int fx_z63_service_master_allowed(void) {
    return fx_z63_port_master_on();
}

FxResult fx_z63_module_service_resource(void *ctx, uint32_t op, const FxNamedBinding *b,
                                        FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                        const FxServiceRequest *q, FxServiceReply *a);
void fx_z63_module_services_stop_all(void);
void fx_z63_module_services_tick(void);

#endif
