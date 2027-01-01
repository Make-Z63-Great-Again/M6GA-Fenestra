#ifndef FX_Z63_BURST_DIAG_H
#define FX_Z63_BURST_DIAG_H
#include <stdint.h>
#include <stdatomic.h>

typedef struct {
    _Atomic uint32_t sequence, candidates, throttles, stops;
    _Atomic uint32_t first_reason, first_at, first_free, first_flight;
    _Atomic uint32_t last_free, last_flight, min_free;
    uint32_t seen, saved, changed, attempted, retries, page;
} FxZ63BurstTrace;
extern FxZ63BurstTrace fx_z63_burst_trace __attribute__((visibility("hidden")));

/* Single producer in the stock selector. Stop events are separate from candidates.
 * 0 = candidate, 1 = capacity, 2 = other busy, 3 = unknown, or stock query ID. */
void fx_z63_burst_diag(uint32_t available, uint32_t inflight, uint32_t throttled,
                       uint32_t stop_reason);
#endif
