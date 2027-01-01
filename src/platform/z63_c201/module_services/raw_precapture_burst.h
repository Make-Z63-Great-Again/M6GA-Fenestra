/* C2.01 still capture. Keep d3 stored, substitute its Max choice only at the
 * consuming call sites. A single shot can retain the last C-mode subsetting. */
#ifndef FX_Z63_RAW_PRECAPTURE_BURST_H
#define FX_Z63_RAW_PRECAPTURE_BURST_H

extern uint32_t fx_z63_pc_stock_burst_count(uint32_t choice);
extern uint32_t fx_z63_pc_stock_burst_read(uint32_t key);

static uint32_t pc_post_choice(uint32_t choice)
{
    if (choice >= 3u) return choice;
    const uint64_t state = pc_state();
    if (!(state & PC_UI_ATTACHED) || !video_feature_on(Z63_FEATURE_RAW_PRECAPTURE))
        return choice;
    /* Already published by both stock builders before the d3 lookup.
     * Do not enter the settings service from the capacity refresh loop. */
    if (FW_AT(uint32_t, Z63_PC_BURST_STATE) == 3u &&
        FW_AT(uint32_t, Z63_PC_BURST_DRIVE) == 1u &&
        FW_AT(uint32_t, Z63_PC_BURST_RELEASE) - 3u < 4u &&
        pc_state() == state)
        return 3u;
    return choice;
}

/* The request path takes the caller's actual count in Max mode. Never
 * replace that count with the capacity calculator's INT_MAX sentinel. */
uint32_t fx_z63_pc_burst_read(uint32_t key)
{
    const uint32_t choice = fx_z63_pc_stock_burst_read(key);
    return key == Z63_PC_POST_CHOICE ? pc_post_choice(choice) : choice;
}

/* Initialization, resume, cached settings and the two capacity refreshes. */
uint32_t fx_z63_pc_burst_count(uint32_t choice)
{
    return fx_z63_pc_stock_burst_count(pc_post_choice(choice));
}
#include "raw_precapture_pace.h"
#endif
