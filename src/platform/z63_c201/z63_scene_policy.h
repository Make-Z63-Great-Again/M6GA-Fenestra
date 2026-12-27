#ifndef FX_Z63_SCENE_POLICY_H
#define FX_Z63_SCENE_POLICY_H

#include "z63_features.h"
#include "module_services/firmware.h"
#include "module_services/ms_addrs.h"
#include "module_services/recording_state.h"

int fx_z63_app_ready(void);
/* The intermediate native link omits the Port recorder service. */
#pragma weak fx_z63_recording_phase
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
/* Menu-only host fixtures link without the camera adapters. */
#pragma weak fx_test_view
#pragma weak fx_z63_app_ready
#endif

/* A mode change cannot prove that callbacks, writes or session selections have drained. */
static inline uint64_t fx_z63_scene_held(FxPortState *s)
{
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !s->workers || !atomic_load(&s->boot_settled)) return 0u;
    uint32_t count = atomic_load(&fs->menu2.catalog_count);
    uint64_t held = 0u;
    for (uint32_t i = 0; i < count && i < s->capacity && i < FX_PORT_BOOT_ROWS; ++i) {
        uint32_t bit = fs->menu2.boot_bits[i];
        if (bit < 64u && !(s->deferred_slots & (UINT64_C(1) << i)) && atomic_load(&s->workers[i]))
            held |= UINT64_C(1) << bit;
    }
    return held;
}

/* GATE positions from boot_bit(). The catalog still applies boot consent and current switches. */
static inline uint64_t fx_z63_scene_mask(FxPortState *s)
{
#define SCENE_BIT(n) (UINT64_C(1) << (n))
    const uint64_t photo = SCENE_BIT(22) | /* af_overlay, photo AF only */
                           SCENE_BIT(Z63_GATE_RAW_PRECAPTURE_INDEX); /* raw_precapture, HSFC */
    const uint64_t video = SCENE_BIT(4)  | /* gyro_sidecar, through file close */
                           SCENE_BIT(7)  | /* nraw_tier, session grade */
                           SCENE_BIT(11) | /* r3d_ne, format and retries */
                           Z63_GATE_BIT_NRAW_OPENGATE | /* opengate, geometry */
                           SCENE_BIT(Z63_GATE_NLOG_NR_INDEX) | /* nlog_nr, rollback */
                           SCENE_BIT(42) | /* desqueeze, session ratio */
                           SCENE_BIT(50) | /* recfx, before first audio */
                           SCENE_BIT(52) | /* vidrate, before encoder setup */
                           SCENE_BIT(53);  /* vorient, through mux completion */
    const uint64_t shared = SCENE_BIT(2)  | /* compose, both live views */
                            SCENE_BIT(13) | /* video_color_lut, photo Log too */
                            SCENE_BIT(24) | /* photo_tools, video standby stills */
                            SCENE_BIT(29) | /* photo_enhance, interval group */
                            SCENE_BIT(49) | /* photo_look, first still and in-flight rows */
                            SCENE_BIT(46) | /* guide, long exposures */
                            SCENE_BIT(16) | /* shutter, selected PCM */
                            SCENE_BIT(43) | /* facereg, priority lease */
                            SCENE_BIT(6);   /* ai_model_switch, model rollback */
#undef SCENE_BIT
    const uint64_t all = shared | photo | video;
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
    if (!fx_test_view || !fx_z63_app_ready) return all;
#endif
    if (!fx_z63_recording_phase || !fx_z63_app_ready()) return all;
    const uint64_t held = fx_z63_scene_held(s) & all;
    /* PREPARE already consumes presets. Never join a take, even during drain. */
    if (fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE) return held;

    /* Use the shooting-screen and pipeline checks from ds_cam_live without polling display MMIO.
     * Outside confirmed live view either native settings menu may need its controls. */
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    const volatile uint8_t *screen = fw_view(Z63_DS_SHOOTING_SCREEN, 1u);
    const volatile uint8_t *pipe = fw_view(Z63_DS_PIPE_STATE, sizeof(uint32_t));
    uint64_t wanted = all;
    if (mode && screen && pipe && *screen == 1u && *(const volatile uint32_t *)(const volatile void *)pipe == 2u) {
        const uint8_t movie = *mode;
        if (movie <= 1u) wanted = shared | (movie ? video : photo);
    }
    return fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE ? held | wanted : held;
}

#endif
