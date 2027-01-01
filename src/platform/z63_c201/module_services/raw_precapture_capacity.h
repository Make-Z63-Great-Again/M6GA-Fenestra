/* The capacity builder's stack object is independent of both frame requests
 * and the global HSFC setting. Use the planner once, including on fallback. */
#ifndef FX_Z63_RAW_PRECAPTURE_CAPACITY_H
#define FX_Z63_RAW_PRECAPTURE_CAPACITY_H

#include "photo_tools_internal.h"

extern uint32_t fx_z63_pc_stock_files(const uint32_t *, const uint32_t *, uint32_t, void *);

/* Read the selector's inputs, never re-enter settings from the capacity task. */
static int pc_budget_pick(uint32_t *plan)
{
    enum { TIER = 0x24/4, TYPE = 0x28/4, STAR = 0x34/4, COMP = 0x38/4, FORMAT = 0x90/4 };
    const uint64_t state = pc_state();
    const uint64_t arm = fx_z63_pt_state.sdr_arm;
    const int picker = (state & PC_UI_ATTACHED) && video_feature_on(Z63_FEATURE_RAW_PRECAPTURE);
    const int heif = (arm & PT_SDR_BURST) && arm != PT_SDR_FAILED &&
        !fx_z63_pt_state.sdr_queued && !fx_z63_pt_state.sdr_revoked &&
        !fx_z63_pt_state.sdr_paused && !fx_z63_pt_state.raw_uncropped &&
        !fx_z63_pt_state.stop_pending && fx_z63_pt_state.feature_on &&
        /* The full photo admission path probes the card mount. */
        video_feature_on(Z63_FEATURE_PHOTO_TOOLS);
    if ((!picker && !heif) || plan[TYPE] != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG ||
        plan[STAR] || plan[TIER] > 1u || plan[FORMAT] || ((uint8_t *)plan)[0x62] ||
        FW_AT(uint32_t, Z63_PC_BURST_STATE) != 3u ||
        FW_AT(uint32_t, Z63_PC_BURST_DRIVE) != 1u ||
        fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE) return 0;

    const uint32_t release = FW_AT(uint32_t, Z63_PC_BURST_RELEASE);
    if (!fxi_pc_he_release(release, plan[COMP])) return 0;
    const uint32_t offsets[] = {0x6c, 0x80, 0xdc, 0xc, 0x37c, 0x3a8, 0x38c};
    enum { DRIVE, REL, HE, KIND, QUALITY, PRIORITY, BACKUP, N };
    uint32_t v[N];
    for (unsigned i = 0; i < N; ++i)
        v[i] = FW_AT(uint32_t, Z63_PC_SELECTOR + offsets[i]);
    if (v[DRIVE] != 1u || v[REL] != release || v[HE] != plan[COMP] ||
        v[BACKUP] != plan[TIER] || v[PRIORITY] > 1u ||
        pc_display_quality(v[KIND], v[QUALITY]) == UINT32_MAX) return 0;
    if (v[KIND] != FX_Z63_RAW_PRECAPTURE_FRAME_JPEG &&
        (!picker || ((uint32_t)state != release &&
         !(release == PC_RELEASE_C120 && (uint32_t)state == PC_C120_STANDBY)))) return 0;
    for (unsigned i = 0; i < N; ++i)
        if (v[i] != FW_AT(uint32_t, Z63_PC_SELECTOR + offsets[i])) return 0;
    if (pc_state() != state || fx_z63_pt_state.sdr_arm != arm ||
        FW_AT(uint32_t, Z63_PC_BURST_RELEASE) != release) return 0;
    if (picker) {
        plan[TYPE] = v[KIND];
        plan[TIER] = v[QUALITY];
        plan[STAR] = v[PRIORITY];
    }
    if (heif && v[KIND] != FX_Z63_RAW_PRECAPTURE_FRAME_RAW) {
        plan[FORMAT] = FX_Z63_PHOTO_SDR_MODE_HEIF;
        /* The ultra encoder uses the stock Fine-star controller budget. */
        if (arm & PT_SDR_ULTRA) {
            plan[TIER] = 0u;
            plan[STAR] = 1u;
        }
    }
    return 1;
}

/* This one BL sees the 0x94-byte scratch descriptor, never a live frame.
 * Preserve the media service's own slot split, rounding, limits and reserves. */
uint32_t fx_z63_pc_capacity_files(const uint32_t *ctx, uint32_t *plan,
                                  uint32_t flags, void *files)
{
    if (ctx && *ctx == 3u && plan && !flags && files)
        (void)pc_budget_pick(plan);
    return fx_z63_pc_stock_files(ctx, plan, flags, files);
}
#endif
