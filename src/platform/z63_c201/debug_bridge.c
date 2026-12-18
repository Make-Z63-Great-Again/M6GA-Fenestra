/* C2.01 read-only debug bridge binding and platform probes. */
#include "debug_bridge.h"
#include "port.h"
#include "ptp.h"
#include "module_worker.h"
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_ptp.h"
#include "fenestra_services.h"

enum { FX_Z63_LOG_INFO = 1u, FX_Z63_LOG_WARNING = 2u, FX_Z63_LOG_ERROR = 3u };
extern int fx_card_port_boot_aborted(void);

static uint32_t now_ms(void) {
    return (uint32_t)fx_card_boot_clock_ms(0);
}

static void lock(FxZ63PortState *state) {
    while (atomic_exchange_explicit(&state->debug_lock, 1u, memory_order_acquire)) {
        while (atomic_load_explicit(&state->debug_lock, memory_order_relaxed)) {}
    }
}

static void unlock(FxZ63PortState *state) {
    atomic_store_explicit(&state->debug_lock, 0u, memory_order_release);
}

static int binding_match(const FxZ63PortState *state, FxPlatformOwner *owner, uint64_t token) {
    return token && owner && state->debug_token == token &&
           state->debug_owner == (uintptr_t)owner;
}

static int master_allowed(const FxZ63PortState *state) {
    if (!state) return 0;
    if (!atomic_load_explicit(&state->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    if (atomic_load_explicit(&state->fenestra_master_on, memory_order_acquire) == 0u)
        return 0;
    return state->fenestra_allowed_fn &&
        state->fenestra_allowed_fn(&state->fenestra_adapter, "debug_bridge");
}

static void disable_locked(FxZ63PortState *state, const char *reason) {
    fx_ptp_enable(&state->ptp, 0);
    state->debug.enabled = 0u;
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(), reason);
}

static FxResult copy_status(FxZ63PortState *state, FxServiceReply *reply) {
    if (!reply) return FX_ARGUMENT;
    FxZ63DebugBindingStatus status;
    fx_z63_debug_binding_status(&state->debug, &status);
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

void fx_z63_debug_prepare(FxZ63PortState *state) {
    if (!state) return;
    fx_z63_debug_init(&state->debug);
    atomic_store_explicit(&state->debug_lock, 0u, memory_order_relaxed);
    state->debug_owner = 0u;
    state->debug_token = 0u;
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "bridge initialized; read-only and disabled");
}

void fx_z63_debug_set_preimage(FxZ63PortState *state, int ready) {
    if (!state) return;
    lock(state);
    state->debug.preimage_ok = ready ? 1u : 0u;
    if (!ready)
        fx_z63_debug_log(&state->debug, FX_Z63_LOG_ERROR, now_ms(),
                         "PTP stock preimage mismatch; bridge disabled");
    unlock(state);
}

void fx_z63_debug_session_changed(FxZ63PortState *state) {
    if (!state) return;
    lock(state);
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "PTP session changed; pending job dropped");
    unlock(state);
}

void fx_z63_debug_revoke(FxZ63PortState *state) {
    if (!state) return;
    lock(state);
    disable_locked(state, "Fenestra master switch OFF; debug bridge disabled");
    unlock(state);
}

void fx_z63_debug_shutdown(FxZ63PortState *state) {
    if (!state) return;
    lock(state);
    fx_ptp_enable(&state->ptp, 0);
    state->debug.enabled = 0u;
    state->debug.attached = 0u;
    state->debug.trigger_pending = 0u;
    state->debug.trigger_action = 0u;
    state->debug_owner = 0u;
    state->debug_token = 0u;
    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                     "shutdown revoked debug bridge");
    unlock(state);
}

static uint32_t probe_time(void *context) {
    (void)context;
    return now_ms();
}

static uint32_t probe_registers(void *context, uint64_t values[10]) {
    (void)context;
#if defined(__aarch64__)
    __asm__ volatile(
        "mrs %0,CurrentEL; mrs %1,daif; mrs %2,ttbr0_el1; mrs %3,ttbr1_el1;"
        "mrs %4,tcr_el1; mrs %5,mair_el1; mrs %6,vbar_el1; mrs %7,tpidrro_el0;"
        "mrs %8,cntpct_el0; mrs %9,cntfrq_el0"
        : "=r"(values[0]), "=r"(values[1]), "=r"(values[2]), "=r"(values[3]),
          "=r"(values[4]), "=r"(values[5]), "=r"(values[6]), "=r"(values[7]),
          "=r"(values[8]), "=r"(values[9])
        :
        : "memory");
    return FX_Z63_DEBUG_OK;
#else
    memset(values, 0, sizeof(uint64_t) * 10u);
    return FX_Z63_DEBUG_NOT_READY;
#endif
}

static uint32_t probe_read_memory(void *context, uint64_t address, uint8_t *output,
                                  uint32_t bytes) {
    (void)context;
    if (!output || !bytes || address < FX_Z63_DEBUG_RAM_BEGIN ||
        address >= FX_Z63_DEBUG_RAM_END || bytes > FX_Z63_DEBUG_RAM_END - address)
        return FX_Z63_DEBUG_DENIED;
    const uint64_t last = address + (uint64_t)(bytes - 1u);
    for (uint64_t page = address & ~UINT64_C(4095);; page += UINT64_C(4096)) {
        if (fx_card_boot_translation((uintptr_t)page, 0u) & 1u)
            return FX_Z63_DEBUG_DENIED;
        if (page >= (last & ~UINT64_C(4095))) break;
    }
    const volatile uint8_t *source = (const volatile uint8_t *)(uintptr_t)address;
    for (uint32_t i = 0u; i < bytes; ++i) output[i] = source[i];
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_module_count(void *context) {
    const FxZ63PortState *state = context;
    return state ? atomic_load_explicit(&state->worker_count, memory_order_acquire) : 0u;
}

static uint32_t probe_module_get(void *context, uint32_t index, FxZ63DebugModule *output) {
    const FxZ63PortState *state = context;
    if (!state || !output) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t count = atomic_load_explicit(&state->worker_count, memory_order_acquire);
    if (index >= count || !state->workers) return FX_Z63_DEBUG_BOUNDS;
    if (!fx_z63_worker_snapshot(state->workers[index], output))
        return FX_Z63_DEBUG_NOT_READY;
    return FX_Z63_DEBUG_OK;
}

static uint32_t probe_menu(void *context, FxZ63DebugMenu *output) {
    (void)context;
    return output && fx_z63_menu_snapshot(output) ? FX_Z63_DEBUG_OK
                                                  : FX_Z63_DEBUG_NOT_READY;
}

uint32_t fx_z63_debug_port_request(FxZ63PortState *state, const uint8_t *input,
                                   uint32_t input_bytes, uint8_t *output,
                                   uint32_t *output_bytes) {
    if (!state || !output || !output_bytes) return FX_PTP_ARGUMENT;
    if (!master_allowed(state)) return FX_PTP_CLOSED;
    const uint32_t capacity = *output_bytes;
    *output_bytes = 0u;
    FxZ63DebugBackend backend = {
        state, probe_time, probe_registers, probe_read_memory,
        probe_module_count, probe_module_get, probe_menu,
    };
    FxZ63DebugMenu menu;
    state->debug.menu_ready =
        probe_menu(state, &menu) == FX_Z63_DEBUG_OK ? 1u : 0u;
    uint32_t produced = 0u;
    const uint32_t result = fx_z63_debug_request(&state->debug, &backend, input, input_bytes,
                                                 output, capacity, &produced);
    if (result != FX_Z63_DEBUG_OK) return FX_PTP_ARGUMENT;
    *output_bytes = produced;
    return FX_PTP_OK;
}

FxResult fx_z63_debug_resource(FxZ63PortState *state, uint32_t operation,
                               FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                               const FxServiceRequest *request, FxServiceReply *reply) {
    if (!state || !owner || !cookie || !request || !reply) return FX_ARGUMENT;
    lock(state);
    FxResult result = FX_OK;
    if (operation == FX_RESOURCE_ATTACH) {
        if (!token) result = FX_ARGUMENT;
        else if (state->debug.attached) {
            if (binding_match(state, owner, token)) *cookie = token;
            else result = FX_BUSY;
        }
        else if (!master_allowed(state)) result = FX_CAPABILITY;
        else if (!fx_z63_ptp_ready()) result = FX_INTEGRITY;
        else if (!fx_z63_port_admits_modules()) result = FX_INTERRUPTED;
        else {
            state->debug_owner = (uintptr_t)owner;
            state->debug_token = token;
            state->debug.attached = 1u;
            state->debug.enabled = 0u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            *cookie = token;
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             "module binding attached; write disabled");
        }
    } else if (operation == FX_RESOURCE_DETACH || operation == FX_RESOURCE_PANIC) {
        if (!binding_match(state, owner, token)) {
            result = state->debug.attached ? FX_STALE : FX_OK;
        } else {
            fx_ptp_enable(&state->ptp, 0);
            state->debug.enabled = 0u;
            state->debug.attached = 0u;
            state->debug.trigger_pending = 0u;
            state->debug.trigger_action = 0u;
            state->debug_owner = 0u;
            state->debug_token = 0u;
            if (operation == FX_RESOURCE_DETACH) *cookie = 0u;
            fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                             operation == FX_RESOURCE_PANIC
                                 ? "module panic revoked debug bridge"
                                 : "module binding detached; bridge disabled");
        }
    } else if (operation != FX_RESOURCE_CALL) {
        result = FX_CAPABILITY;
    } else if (!state->debug.attached || !binding_match(state, owner, token)) {
        result = FX_STALE;
    } else {
        const uint32_t command = (uint32_t)request->arg[2];
        if (command == FX_Z63_DEBUG_BIND_STATUS) {
            result = copy_status(state, reply);
        } else if (command == FX_Z63_DEBUG_BIND_ENABLE) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else if (!master_allowed(state)) result = FX_CAPABILITY;
            else if (!fx_z63_ptp_ready() || fx_card_port_boot_aborted())
                result = FX_INTEGRITY;
            else {
                if (!state->debug.enabled) {
                    fx_ptp_enable(&state->ptp, 1);
                    state->debug.enabled =
                        atomic_load_explicit(&state->ptp.enabled,
                                             memory_order_acquire) ? 1u : 0u;
                    state->debug.trigger_pending = 0u;
                    state->debug.trigger_action = 0u;
                    if (state->debug.enabled)
                        fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                         "USB debug enabled by menu; writes remain disabled");
                }
                result = state->debug.enabled ? copy_status(state, reply) : FX_STATE;
            }
        } else if (command == FX_Z63_DEBUG_BIND_DISABLE) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else {
                fx_ptp_enable(&state->ptp, 0);
                state->debug.enabled = 0u;
                state->debug.trigger_pending = 0u;
                state->debug.trigger_action = 0u;
                result = copy_status(state, reply);
                fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                 "USB debug disabled; session closed");
            }
        } else if (command == FX_Z63_DEBUG_BIND_POLL) {
            if (request->bytes || request->arg[3]) result = FX_ARGUMENT;
            else if (!master_allowed(state)) {
                disable_locked(state, "Fenestra master switch OFF; poll denied");
                result = FX_CAPABILITY;
            } else {
                if (state->debug.enabled) fx_z63_ptp_poll();
                result = copy_status(state, reply);
            }
        } else if (command == FX_Z63_DEBUG_BIND_ACK_TRIGGER) {
            if (request->bytes != sizeof(FxZ63DebugTriggerAck) || request->arg[3])
                result = FX_ARGUMENT;
            else {
                FxZ63DebugTriggerAck ack;
                memcpy(&ack, request->data, sizeof(ack));
                const uint32_t status = fx_z63_debug_ack_trigger(
                    &state->debug, ack.sequence, ack.result);
                result = status == FX_Z63_DEBUG_OK ? FX_OK :
                         status == FX_Z63_DEBUG_ARGUMENT ? FX_ARGUMENT :
                         status == FX_Z63_DEBUG_STALE ? FX_STALE : FX_STATE;
                if (result == FX_OK) {
                    result = copy_status(state, reply);
                    fx_z63_debug_log(&state->debug, FX_Z63_LOG_INFO, now_ms(),
                                     ack.result ? "host trigger failed" : "host trigger complete");
                }
            }
        } else {
            result = FX_CAPABILITY;
        }
    }
    unlock(state);
    return result;
}
