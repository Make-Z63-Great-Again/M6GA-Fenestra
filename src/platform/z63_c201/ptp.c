/* C2.01 stock PTP transport plus the dedicated read-only debug bridge. */
#include "ptp.h"
#include "port.h"
#include "z63_ptp_profile.h"
#include "fenestra_memory.h"
#include "fenestra_ptp.h"
#include "z63_debug_bridge.h"
#include "debug_bridge.h"
#include "../../card_boot_native.h"

#define FN(a, t) ((t)(uintptr_t)(a))
#define CAPS ((1u << (FX_PTP_STATUS - 1u)) | (1u << (FX_PTP_ECHO - 1u)) | \
              (1u << (FX_Z63_PTP_DEBUG_BRIDGE - 1u)))

extern const FxNativePtpDescriptor *fx_z63_ptp_original_lookup(uint32_t);
extern void fx_z63_ptp_original_session(uint32_t);
extern uint32_t fx_z63_ptp_original_operations(uint8_t *, uint32_t, const uint8_t *);
extern int fx_card_port_boot_aborted(void);

static const FxPtpIdentity identity = {
    201u, CAPS, 1u | FX_PTP_FLAG_CONTROL, "Nikon Z6III", "C 2.01", 0, 0, 0,
};
static uint32_t backend(void *, uint16_t, const uint8_t *, uint32_t, uint8_t *, uint32_t *);

static int runtime_words_ok(void) {
#define CHECK_WORD(address, word) \
    if (*(const volatile uint32_t *)(uintptr_t)(address) != (uint32_t)(word)) return 0
    FX_Z63_PTP_RUNTIME_CHECKS(CHECK_WORD);
#undef CHECK_WORD
    return 1;
}

int fx_z63_ptp_ready(void) {
    FxZ63PortState *state = fx_z63_port_state();
    if (!state || fx_card_port_boot_aborted()) return 0;
    if (atomic_load_explicit(&state->fenestra_gate_enforced, memory_order_acquire) &&
        !atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire))
        return 0;
    return atomic_load_explicit(&state->ptp_ready, memory_order_acquire) != 0u;
}

void fx_z63_ptp_init(FxPtp *ptp) {
    if (ptp) fx_ptp_init_target(ptp, &identity);
}

void fx_z63_ptp_probe(FxZ63PortState *state) {
    if (!state) return;
    const int ready = runtime_words_ok();
    atomic_store_explicit(&state->ptp_ready, ready ? 1u : 0u, memory_order_release);
    fx_z63_debug_set_preimage(state, ready);
    if (!ready) fx_ptp_enable(&state->ptp, 0);
}

void fx_z63_ptp_poll(void) {
    FxZ63PortState *state = fx_z63_port_state();
    if (!state || !fx_z63_ptp_ready() ||
        !atomic_load_explicit(&state->ptp.enabled, memory_order_acquire))
        return;
    (void)fx_ptp_poll(&state->ptp, backend, 0);
}

static void note_route(FxZ63PortState *state, uint32_t route) {
    if (atomic_exchange_explicit(&state->ptp_route, route, memory_order_acq_rel) == route)
        return;
    const char *text = route == FX_Z63_PTP_ROUTE_STOCK
        ? "0x95Ex: stock fallback (not ready)"
        : route == FX_Z63_PTP_ROUTE_NATIVE_CLOSED
            ? "0x95Ex: native closed (disabled)"
            : "0x95Ex: native endpoint open";
    fx_z63_debug_log(&state->debug, route == FX_Z63_PTP_ROUTE_NATIVE_OPEN ? 1u : 2u,
                     (uint32_t)fx_card_boot_clock_ms(0), text);
}

const FxNativePtpDescriptor *fx_z63_ptp_lookup(uint32_t opcode) {
    FxZ63PortState *state = fx_z63_port_state();
    const int vendor = opcode >= FX_PTP_HELLO && opcode <= FX_PTP_CONTROL;
    if (!fx_z63_ptp_ready()) {
        if (vendor && state) note_route(state, FX_Z63_PTP_ROUTE_STOCK);
        return fx_native_ptp_profile.original_lookup(opcode);
    }
    if (vendor && state)
        note_route(state, atomic_load_explicit(&state->ptp.enabled, memory_order_acquire)
            ? FX_Z63_PTP_ROUTE_NATIVE_OPEN : FX_Z63_PTP_ROUTE_NATIVE_CLOSED);
    return fx_native_ptp_lookup(opcode);
}

void fx_z63_ptp_session(uint32_t session) {
    if (!fx_z63_ptp_ready()) {
        fx_native_ptp_profile.original_session(session);
        return;
    }
    fx_native_ptp_session(session);
}

uint32_t fx_z63_ptp_operations(uint8_t *out, uint32_t capacity, const uint8_t *operations) {
    if (!fx_z63_ptp_ready())
        return fx_native_ptp_profile.original_operations(out, capacity, operations);
    return fx_native_ptp_operations(out, capacity, operations);
}

static void fx_z63_ptp_disconnect(void) {
    FxZ63PortState *state = fx_z63_port_state();
    fx_z63_debug_session_changed(state);
}

const FxNativePtpProfile fx_native_ptp_profile = {
    .state = fx_z63_ptp_state,
    .active = fx_z63_ptp_active,
    .payload = FN(FX_Z63_PTP_PAYLOAD_ADDRESS, uint8_t *(*)(void)),
    .capacity = FN(FX_Z63_PTP_CAPACITY_ADDRESS, uint32_t (*)(void)),
    .incoming = FN(FX_Z63_PTP_INCOMING_ADDRESS, const uint8_t *(*)(void)),
    .response = FN(FX_Z63_PTP_RESPONSE_ADDRESS,
                   void (*)(const uint8_t *, uint32_t, uint32_t, const void *, uint32_t)),
    .send = FN(FX_Z63_PTP_SEND_ADDRESS,
               uint32_t (*)(const uint8_t *, const uint8_t *, uint32_t, uint32_t)),
    .original_lookup = fx_z63_ptp_original_lookup,
    .original_session = fx_z63_ptp_original_session,
    .original_operations = fx_z63_ptp_original_operations,
    .disconnect = fx_z63_ptp_disconnect,
    .session = (const volatile uint32_t *)(uintptr_t)FX_Z63_PTP_SESSION_ADDRESS,
    .operations = (const uint8_t *)(uintptr_t)FX_Z63_PTP_OPERATIONS_ADDRESS,
    .operations_capacity = FX_Z63_PTP_OPERATIONS_CAPACITY,
};

static uint32_t backend(void *context, uint16_t opcode, const uint8_t *input,
                        uint32_t bytes, uint8_t *output, uint32_t *count) {
    (void)context;
    FxZ63PortState *state = fx_z63_port_state();
    if (!state || !fx_z63_ptp_ready()) return FX_PTP_CLOSED;
    /* Plan A: queued debug frames are consumed asynchronously by the
     * camera.debug.control WLM via PTP_NEXT/PTP_COMMIT, never here. */
    if (opcode == FX_Z63_PTP_DEBUG_BRIDGE) return FX_PTP_UNSUPPORTED;
    if (opcode == FX_PTP_ECHO && bytes <= FX_PTP_PAYLOAD) {
        memcpy(output, input, bytes);
        *count = bytes;
        return FX_PTP_OK;
    }
    if (opcode == FX_PTP_STATUS && !bytes) {
        const uint32_t enabled =
            atomic_load_explicit(&state->ptp.enabled, memory_order_acquire) ? 1u : 0u;
        memset(output, 0, 32u);
        fx_ptp_put32(output, 201u);
        fx_ptp_put32(output + 4, enabled);
        fx_ptp_put32(output + 8, CAPS);
        fx_ptp_put32(output + 12, 1u);
        fx_ptp_put32(output + 16, state->debug.attached);
        fx_ptp_put32(output + 20, 0u);
        *count = 32u;
        return FX_PTP_OK;
    }
    return FX_PTP_UNSUPPORTED;
}

FxPtp *fx_z63_ptp_state(void) {
    FxZ63PortState *state = fx_z63_port_state();
    return state ? &state->ptp : 0;
}

int fx_z63_ptp_active(void) {
    return fx_z63_ptp_ready();
}
