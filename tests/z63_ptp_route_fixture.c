/* Host fixture: the 0x95Ex lookup must tell stock fallback from FX_PTP_CLOSED. */
#include "port.h"
#include "ptp.h"
#include "fenestra_ptp.h"
#include "fenestra_native_ptp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState g_state;
static int g_aborted;
static char g_last_log[64];
static int g_logs;
static const FxNativePtpDescriptor g_stock = { .opcode = 0x1002u };

FxZ63PortState *fx_z63_port_state(void) { return &g_state; }
int fx_card_port_boot_aborted(void) { return g_aborted; }
uint64_t fx_card_boot_clock_ms(void *context) { (void)context; return 0x55u; }

void fx_z63_debug_set_preimage(FxZ63PortState *state, int ready) {
    if (state) state->debug.preimage_ok = ready ? 1u : 0u;
}
void fx_z63_debug_session_changed(FxZ63PortState *state) { (void)state; }
uint32_t fx_z63_debug_port_request(FxZ63PortState *state, const uint8_t *input,
                                   uint32_t input_bytes, uint8_t *output,
                                   uint32_t *output_bytes) {
    (void)state; (void)input; (void)input_bytes; (void)output; (void)output_bytes;
    return FX_PTP_CLOSED;
}
void fx_z63_debug_log(FxZ63DebugState *state, uint32_t level, uint32_t time_ms,
                      const char *text) {
    (void)state; (void)level; (void)time_ms;
    ++g_logs;
    if (!text) return;
    size_t n = strlen(text);
    if (n >= sizeof(g_last_log)) n = sizeof(g_last_log) - 1u;
    memcpy(g_last_log, text, n);
    g_last_log[n] = '\0';
}

const FxNativePtpDescriptor *fx_z63_ptp_original_lookup(uint32_t opcode) {
    (void)opcode;
    return &g_stock;
}
void fx_z63_ptp_original_session(uint32_t session) { (void)session; }
uint32_t fx_z63_ptp_original_operations(uint8_t *out, uint32_t capacity,
                                       const uint8_t *operations) {
    (void)out; (void)capacity; (void)operations;
    return 0u;
}

int main(void) {
    memset(&g_state, 0, sizeof(g_state));
    fx_z63_ptp_init(&g_state.ptp);
    g_state.debug.preimage_ok = 1u;
    fx_z63_ptp_probe(&g_state);
    assert(atomic_load(&g_state.ptp_ready) == 1u);

    /* 1. Gate enforced + master OFF: not ready -> original lookup owns 0x95E0. */
    atomic_store(&g_state.fenestra_gate_enforced, 1u);
    atomic_store(&g_state.fenestra_master_on, 0u);
    assert(!fx_z63_ptp_ready());
    assert(fx_z63_ptp_lookup(FX_PTP_HELLO) == &g_stock);
    assert(atomic_load(&g_state.ptp_route) == FX_Z63_PTP_ROUTE_STOCK);
    assert(strcmp(g_last_log, "0x95Ex: stock fallback (not ready)") == 0);

    /* 2. Master ON, endpoint disabled: native lookup answers FX_PTP_CLOSED. */
    atomic_store(&g_state.fenestra_master_on, 1u);
    assert(fx_z63_ptp_ready());
    int logs = g_logs;
    const FxNativePtpDescriptor *d = fx_z63_ptp_lookup(FX_PTP_HELLO);
    assert(d != 0 && d != &g_stock && d->opcode == FX_PTP_HELLO);
    assert(atomic_load(&g_state.ptp_route) == FX_Z63_PTP_ROUTE_NATIVE_CLOSED);
    assert(g_logs == logs + 1);
    assert(strcmp(g_last_log, "0x95Ex: native closed (disabled)") == 0);
    uint8_t hello[64];
    assert(fx_ptp_hello(&g_state.ptp, hello) == FX_PTP_CLOSED);

    /* 3. Endpoint enabled: route opens and HELLO succeeds (0x2001 on the wire). */
    fx_ptp_enable(&g_state.ptp, 1);
    d = fx_z63_ptp_lookup(FX_PTP_HELLO);
    assert(d != 0 && d->opcode == FX_PTP_HELLO);
    assert(atomic_load(&g_state.ptp_route) == FX_Z63_PTP_ROUTE_NATIVE_OPEN);
    assert(strcmp(g_last_log, "0x95Ex: native endpoint open") == 0);
    assert(fx_ptp_hello(&g_state.ptp, hello) == FX_PTP_OK);
    assert(memcmp(hello, "FXP2", 4u) == 0);

    /* 4. Non-vendor opcodes leave the vendor route alone; repeats stay quiet. */
    assert(fx_z63_ptp_lookup(0x1002u) == &g_stock);
    assert(atomic_load(&g_state.ptp_route) == FX_Z63_PTP_ROUTE_NATIVE_OPEN);
    logs = g_logs;
    (void)fx_z63_ptp_lookup(FX_PTP_HELLO);
    (void)fx_z63_ptp_lookup(FX_PTP_SUBMIT);
    assert(g_logs == logs);

    /* 5. Master OFF returns to the stock fallback route. */
    atomic_store(&g_state.fenestra_master_on, 0u);
    assert(fx_z63_ptp_lookup(FX_PTP_HELLO) == &g_stock);
    assert(atomic_load(&g_state.ptp_route) == FX_Z63_PTP_ROUTE_STOCK);

    printf("Z63_PTP_ROUTE_OK\n");
    return 0;
}
