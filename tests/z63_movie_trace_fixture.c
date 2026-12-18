#include "../src/platform/z63_c201/movie_trace.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
static uint64_t stock_calls, stock_arg[5], stock_result;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }

uint64_t fx_z63_movie_stock_write(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a5; (void)a6; (void)a7;
    ++stock_calls;
    stock_arg[0] = a0; stock_arg[1] = a1; stock_arg[2] = a2; stock_arg[3] = a3; stock_arg[4] = a4;
    return stock_result;
}

static uint64_t write_slot(uint32_t len)
{
    return fx_z63_movie_write_gate(1u, 0xa0001000u, len, 0xa0002000u, 0u, 0u, 0u, 0u);
}

int main(void)
{
    /* Master switch Off: the gate is a transparent pass-through. */
    memset(&host_port, 0, sizeof(host_port));
    stock_result = 0u;
    assert(write_slot(0x1000u) == 0u && stock_calls == 1u);
    assert(stock_arg[0] == 1u && stock_arg[1] == 0xa0001000u && stock_arg[2] == 0x1000u &&
           stock_arg[3] == 0xa0002000u && stock_arg[4] == 0u);
    assert(atomic_load(&host_port.movie_trace.writes) == 0u);

    /* Master switch On: every write is counted with its length and result. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    fx_test_z63_movie_state = 0u;
    assert(write_slot(0x1000u) == 0u);
    assert(write_slot(0x400u) == 0u);
    assert(atomic_load(&host_port.movie_trace.writes) == 2u);
    assert(atomic_load(&host_port.movie_trace.bytes_lo) == 0x1400u);
    assert(atomic_load(&host_port.movie_trace.first_write_movie_state) == 0u);
    assert(atomic_load(&host_port.movie_trace.write_while_recording) == 0u);
    assert(atomic_load(&host_port.movie_trace.errors) == 0u);

    /* A write while the stock movie state is recording, then a failing one. */
    fx_test_z63_movie_state = 1u;
    assert(write_slot(0x200u) == 0u);
    stock_result = 0x80000010u;
    assert(write_slot(0x200u) == 0x80000010u);
    assert(atomic_load(&host_port.movie_trace.writes) == 4u);
    assert(atomic_load(&host_port.movie_trace.bytes_lo) == 0x1800u);
    assert(atomic_load(&host_port.movie_trace.write_while_recording) == 2u);
    assert(atomic_load(&host_port.movie_trace.errors) == 1u);
    assert(atomic_load(&host_port.movie_trace.last_result) == 0x80000010u);
    assert(atomic_load(&host_port.movie_trace.first_write_movie_state) == 0u);

    puts("fixture: card-slot write gate counts only under the Fenestra master switch");
    return 0;
}
