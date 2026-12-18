#include "movie_trace.h"
#include "item51.h"
#include "port.h"
#include <stdatomic.h>

#define FX_Z63_MOVIE_STATE_ADDRESS UINT64_C(0xa03d857e0)

#if defined(__aarch64__)
extern uint64_t fx_z63_movie_stock_write(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
static uint32_t movie_state(void) {
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_MOVIE_STATE_ADDRESS;
}
#else
extern uint64_t fx_z63_movie_stock_write(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint32_t fx_test_z63_movie_state;
static uint32_t movie_state(void) { return fx_test_z63_movie_state; }
#endif

/* Route gate for the card-slot task's file-write arm (site 0x402E2704, the one
 * BL 0x402E6474 every recorded byte goes through, movie stream included). The
 * gate never touches the arguments: it counts, calls the stock write and
 * returns the stock result. With the Fenestra master switch Off it only calls
 * the stock write. The counters start zeroed with the rest of the port state. */
uint64_t fx_z63_movie_write_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    FxZ63PortState *port = fx_z63_port_state();
    uint64_t result = fx_z63_movie_stock_write(a0, a1, a2, a3, a4, a5, a6, a7);
    if (port && fx_z63_item51_master(&port->item51)) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        uint32_t recording = movie_state() != 0u;
        if (atomic_fetch_add_explicit(&trace->writes, 1u, memory_order_relaxed) == 0u)
            atomic_store_explicit(&trace->first_write_movie_state, recording, memory_order_relaxed);
        atomic_fetch_add_explicit(&trace->bytes_lo, (uint32_t)a2, memory_order_relaxed);
        if (recording)
            atomic_fetch_add_explicit(&trace->write_while_recording, 1u, memory_order_relaxed);
        atomic_store_explicit(&trace->last_result, (uint32_t)result, memory_order_relaxed);
        if ((uint32_t)result & 0x80000000u)
            atomic_fetch_add_explicit(&trace->errors, 1u, memory_order_relaxed);
    }
    return result;
}
