/* C2.01 running post-release selector. No waits, setting lookups, I/O,
 * allocation, or edits to the stock count, availability and stop flags. */
#ifndef FX_Z63_RAW_PRECAPTURE_PACE_H
#define FX_Z63_RAW_PRECAPTURE_PACE_H
#include "burst_diag.h"

#include "port_burst_c40.h"
extern void fx_z63_pc_stock_stop(uint32_t mask);
static _Atomic uint32_t s_pc_pressure_phase;

static int pc_running_max(uint32_t release)
{
    const uint64_t state = pc_state();
    return release - 3u < 4u && (state & PC_UI_ATTACHED) &&
           FW_AT(uint32_t, Z63_PC_BURST_STATE) == 3u &&
           FW_AT(uint32_t, Z63_PC_BURST_DRIVE) == 1u &&
           FW_AT(uint32_t, Z63_PC_BURST_RELEASE) == release &&
           FW_AT(uint32_t, Z63_PC_RUN_STATE) == 3u &&
           FW_AT(uint32_t, Z63_PC_RUN_REQUEST) == UINT32_MAX &&
           video_feature_on(Z63_FEATURE_RAW_PRECAPTURE) && pc_state() == state;
}

/* Each fresh selector opportunity is already past the stock stop checks.
 * Decimate eligible slots only. Counting sensor ticks instead would alias
 * with the original 1-in-N cadence. Always leave a stock opportunity at
 * least once per 16 candidates, even if the asynchronous budget stalls. */
uint64_t fx_z63_pc_cadence(uint64_t source, uint64_t mode, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    /* Preserve the existing divider, including any C40 decision. The
     * pre-release caller continues to use that divider directly. */
    const uint32_t release = (uint32_t)mode;
    const uint64_t skip = fx_z63_burst_c40_skip(source, mode, a2, a3, a4, a5, a6, a7);
    if (skip || !pc_running_max(release)) return skip;
    const uint32_t available = FW_AT(uint32_t, Z63_PC_RUN_AVAILABLE);
    const uint32_t flight = FW_AT(uint32_t, Z63_PC_RUN_FLIGHT);
    const uint32_t pool = FW_AT(uint32_t, Z63_PC_RUN_POOL);
    const uint32_t limit = release == PC_RELEASE_C120 ? 450u : 225u;
    uint32_t defer = 0;
    /* The first sample is the free-frame budget before the working
     * allowance is applied. Do not pace a short, media-limited burst
     * when the frame pool has ample space. */
    /* First real selection hands off the pre-release FIFO. */
    if (FW_AT(uint32_t, Z63_PC_RUN_SELECTED) != 0u &&
        pool <= limit && flight < limit && available > flight && available <= INT32_MAX) {
        const uint32_t headroom = pool > flight ? pool - flight : 0u;
        const uint32_t scale = release == PC_RELEASE_C120 ? 2u : 1u;
        if (headroom <= 32u * scale) {
            const uint32_t mask = headroom <= 14u * scale ? 15u :
                                  headroom <= 18u * scale ? 7u :
                                  headroom <= 24u * scale ? 3u : 1u;
            const uint32_t tick = atomic_fetch_add_explicit(&s_pc_pressure_phase, 1u,
                                                            memory_order_relaxed);
            defer = ((tick + 1u) & mask) != 0u;
        }
    }
    fx_z63_burst_diag(available, flight, defer, 0u);
    return defer;
}

/* x24 and x23 hold the actual operands of the guarded comparison.
 * An earlier busy query can also be true when the comparison is tight.
 * Record the condition, never clear a latch or override the stop. */
void fx_z63_pc_stop_observe(uint32_t mask, uint32_t available, uint32_t flight)
{
    if (mask == 4u && pc_running_max(FW_AT(uint32_t, Z63_PC_BURST_RELEASE)))
        fx_z63_burst_diag(available, flight, 0u, available <= flight ? 1u : 2u);
    fx_z63_pc_stock_stop(mask);
}
#endif
