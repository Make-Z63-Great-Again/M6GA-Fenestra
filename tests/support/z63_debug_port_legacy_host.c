/* Host-regression adapter retained for the pre-Plan-A fixture. Production
 * Port builds expose camera.debug.control and never link this file. */
#include "debug_bridge.h"
#include "fenestra_ptp.h"
#include "fenestra_debug_control.h"
#include "ptp.h"

uint32_t fx_z63_debug_port_request(FxZ63PortState *state, const uint8_t *input,
                                   uint32_t input_bytes, uint8_t *output,
                                   uint32_t *output_bytes) {
    if (!state || !output || !output_bytes) return FX_PTP_ARGUMENT;
    if (!state->fenestra_gate_enforced ||
        (state->fenestra_master_on && state->fenestra_allowed_fn &&
         state->fenestra_allowed_fn(&state->fenestra_adapter, "debug_bridge"))) {
        /* allowed() above is only advisory; mirror master_allowed checks. */
    } else if (state->fenestra_gate_enforced) {
        return FX_PTP_CLOSED;
    }
    if (!fx_z63_debug_runtime_words_ok() || !fx_z63_ptp_ready()) {
        fx_ptp_enable(&state->ptp, 0);
        state->debug.enabled = 0u;
        state->debug.write_enabled = 0u;
        state->debug.preimage_ok = 0u;
        return FX_PTP_CLOSED;
    }
    const uint32_t capacity = *output_bytes;
    *output_bytes = 0u;
    FxZ63DebugBackend backend;
    fx_z63_debug_fill_backend(state, &backend);
    FxZ63DebugMenu menu;
    state->debug.menu_ready = backend.menu_get &&
        backend.menu_get(backend.context, &menu) == FX_Z63_DEBUG_OK ? 1u : 0u;
    uint32_t produced = 0u;
    const uint32_t result = fx_z63_debug_request(&state->debug, &backend, input, input_bytes,
                                                 output, capacity, &produced);
    if (result != FX_Z63_DEBUG_OK) return FX_PTP_ARGUMENT;
    *output_bytes = produced;
    return FX_PTP_OK;
}
