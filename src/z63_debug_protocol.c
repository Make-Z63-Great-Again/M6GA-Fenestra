#include "z63_debug_bridge.h"
#include "fenestra_memory.h"

static uint16_t get16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | (uint16_t)((uint16_t)p[1] << 8));
}
static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
           (uint32_t)p[3] << 24;
}
static uint64_t get64(const uint8_t *p) {
    return (uint64_t)get32(p) | (uint64_t)get32(p + 4) << 32;
}
static void put16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}
static void put32(uint8_t *p, uint32_t v) {
    for (uint32_t i = 0; i < 4u; ++i)
        p[i] = (uint8_t)(v >> (8u * i));
}
static void put64(uint8_t *p, uint64_t v) {
    put32(p, (uint32_t)v);
    put32(p + 4, (uint32_t)(v >> 32));
}
static void copy_string(char *out, uint32_t capacity, const char *text) {
    uint32_t i = 0u;
    if (!out || !capacity) return;
    if (text) {
        for (; i + 1u < capacity && text[i]; ++i) out[i] = text[i];
        for (; i < capacity; ++i) out[i] = 0;
    } else {
        for (; i < capacity; ++i) out[i] = 0;
    }
}

void fx_z63_debug_init(FxZ63DebugState *state) {
    if (state) memset(state, 0, sizeof(*state));
}

void fx_z63_debug_log(FxZ63DebugState *state, uint32_t level, uint32_t time_ms,
                      const char *text) {
    if (!state || !text) return;
    if (state->log_count == FX_Z63_DEBUG_LOG_SLOTS) {
        state->log_head = (state->log_head + 1u) % FX_Z63_DEBUG_LOG_SLOTS;
        --state->log_count;
        if (state->log_dropped != UINT32_MAX) ++state->log_dropped;
    }
    if (state->next_log_sequence == UINT32_MAX) return;
    const uint32_t slot = (state->log_head + state->log_count) % FX_Z63_DEBUG_LOG_SLOTS;
    FxZ63DebugLog *entry = &state->logs[slot];
    memset(entry, 0, sizeof(*entry));
    entry->sequence = ++state->next_log_sequence;
    entry->time_ms = time_ms;
    entry->level = level;
    copy_string(entry->text, sizeof(entry->text), text);
    while (entry->bytes + 1u < sizeof(entry->text) && entry->text[entry->bytes])
        ++entry->bytes;
    ++state->log_count;
}

void fx_z63_debug_binding_status(const FxZ63DebugState *state,
                                 FxZ63DebugBindingStatus *status) {
    if (!status) return;
    memset(status, 0, sizeof(*status));
    if (!state) return;
    status->version = FX_Z63_DEBUG_BINDING_VERSION;
    status->enable = state->enabled;
    status->attached = state->attached;
    status->trigger_sequence = state->trigger_pending;
    status->trigger_action = state->trigger_action;
    status->completed_sequence = state->trigger_completed;
    status->completed_result = state->trigger_result;
}

uint32_t fx_z63_debug_queue_trigger(FxZ63DebugState *state, uint32_t action) {
    if (!state || (action != FX_Z63_DEBUG_TRIGGER_SELFTEST &&
                   action != FX_Z63_DEBUG_TRIGGER_UI_REFRESH))
        return FX_Z63_DEBUG_ARGUMENT;
    if (!state->attached || !state->enabled || !state->preimage_ok)
        return FX_Z63_DEBUG_NOT_READY;
    if (state->trigger_pending) return FX_Z63_DEBUG_BUSY;
    uint32_t next = state->trigger_sequence + 1u;
    if (!next) next = 1u;
    state->trigger_sequence = next;
    state->trigger_action = action;
    state->trigger_pending = next;
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_debug_ack_trigger(FxZ63DebugState *state, uint32_t sequence,
                                  uint32_t result) {
    if (!state || !state->attached || !state->enabled) return FX_Z63_DEBUG_NOT_READY;
    if (!sequence || sequence != state->trigger_pending || result > 1u)
        return FX_Z63_DEBUG_STALE;
    state->trigger_completed = sequence;
    state->trigger_result = result;
    state->trigger_pending = 0u;
    state->trigger_action = 0u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t module_count(const FxZ63DebugBackend *backend) {
    return backend && backend->module_count ? backend->module_count(backend->context) : 0u;
}

static void fill_status(const FxZ63DebugState *state, const FxZ63DebugBackend *backend,
                        uint8_t *out) {
    const uint32_t total = module_count(backend);
    uint32_t active = 0u;
    for (uint32_t i = 0u; backend && backend->module_get && i < total; ++i) {
        FxZ63DebugModule module;
        memset(&module, 0, sizeof(module));
        if (backend->module_get(backend->context, i, &module) == FX_Z63_DEBUG_OK &&
            module.phase == 1u)
            ++active;
    }
    FxZ63DebugStatus status = {
        FX_Z63_DEBUG_PROTOCOL_VERSION, 1u, 0u, state->enabled,
        state->attached, total, active, state->log_count,
        state->log_dropped, state->trigger_sequence, state->trigger_completed,
        state->trigger_result, state->menu_ready, state->preimage_ok,
    };
    put32(out, status.protocol);
    put32(out + 4, status.read_only);
    put32(out + 8, status.write_enabled);
    put32(out + 12, status.enabled);
    put32(out + 16, status.attached);
    put32(out + 20, status.module_count);
    put32(out + 24, status.module_active);
    put32(out + 28, status.log_count);
    put32(out + 32, status.log_dropped);
    put32(out + 36, status.trigger_sequence);
    put32(out + 40, status.completed_sequence);
    put32(out + 44, status.completed_result);
    put32(out + 48, status.menu_ready);
    put32(out + 52, status.preimage_ok);
}

static uint32_t handle_registers(const FxZ63DebugBackend *backend, uint8_t *out,
                                 uint32_t *bytes) {
    uint64_t values[10] = {0};
    if (!backend || !backend->registers) return FX_Z63_DEBUG_UNSUPPORTED;
    const uint32_t result = backend->registers(backend->context, values);
    if (result != FX_Z63_DEBUG_OK) return result;
    for (uint32_t i = 0u; i < 10u; ++i) put64(out + i * 8u, values[i]);
    *bytes = 80u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t handle_memory(const FxZ63DebugBackend *backend, uint64_t address,
                              uint32_t length, uint8_t *out, uint32_t *bytes) {
    if (!length || length > FX_Z63_DEBUG_MEMORY_CHUNK) return FX_Z63_DEBUG_ARGUMENT;
    if (address < FX_Z63_DEBUG_RAM_BEGIN || address > FX_Z63_DEBUG_RAM_END ||
        length > FX_Z63_DEBUG_RAM_END - address)
        return FX_Z63_DEBUG_DENIED;
    if (!backend || !backend->read_memory) return FX_Z63_DEBUG_UNSUPPORTED;
    const uint32_t result = backend->read_memory(backend->context, address, out, length);
    if (result == FX_Z63_DEBUG_OK) *bytes = length;
    return result;
}

static uint32_t handle_modules(const FxZ63DebugBackend *backend, uint32_t cursor,
                               uint32_t limit, uint8_t *out, uint32_t *bytes) {
    if (!limit || limit > FX_Z63_DEBUG_MODULE_PAGE) return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t total = module_count(backend);
    put32(out, total);
    put32(out + 4, 0u);
    uint32_t count = 0u;
    if (cursor < total && backend && backend->module_get) {
        for (; count < limit && count < total - cursor; ++count) {
            FxZ63DebugModule module;
            memset(&module, 0, sizeof(module));
            const uint32_t result =
                backend->module_get(backend->context, cursor + count, &module);
            if (result != FX_Z63_DEBUG_OK) {
                put32(out + 4, count);
                *bytes = 8u + count * FX_Z63_DEBUG_MODULE_RECORD;
                return result;
            }
            uint8_t *record = out + 8u + count * FX_Z63_DEBUG_MODULE_RECORD;
            memset(record, 0, FX_Z63_DEBUG_MODULE_RECORD);
            memcpy(record, module.name, sizeof(module.name));
            memcpy(record + 16u, module.digest, sizeof(module.digest));
            put32(record + 48u, module.phase);
            put32(record + 52u, module.entered);
            put32(record + 56u, module.ui_puts);
            put32(record + 60u, module.bytes);
        }
    }
    put32(out + 4, count);
    *bytes = 8u + count * FX_Z63_DEBUG_MODULE_RECORD;
    return FX_Z63_DEBUG_OK;
}

static uint32_t handle_logs(const FxZ63DebugState *state, uint64_t after,
                            uint32_t limit, uint8_t *out, uint32_t *bytes) {
    if (!limit || limit > 8u) return FX_Z63_DEBUG_ARGUMENT;
    uint32_t count = 0u;
    uint32_t last = 0u;
    uint8_t *records = out + 16u;
    for (uint32_t i = 0u; i < state->log_count && count < limit; ++i) {
        const FxZ63DebugLog *entry =
            &state->logs[(state->log_head + i) % FX_Z63_DEBUG_LOG_SLOTS];
        if (entry->sequence <= after) continue;
        uint8_t *record = records + count * FX_Z63_DEBUG_LOG_RECORD;
        put32(record, entry->sequence);
        put32(record + 4, entry->time_ms);
        put32(record + 8, entry->level);
        put32(record + 12, entry->bytes);
        memcpy(record + 16u, entry->text, sizeof(entry->text));
        last = entry->sequence;
        ++count;
    }
    put64(out, (uint64_t)last);
    put32(out + 8, state->log_dropped);
    put32(out + 12, count);
    *bytes = 16u + count * FX_Z63_DEBUG_LOG_RECORD;
    return FX_Z63_DEBUG_OK;
}

static uint32_t handle_menu(const FxZ63DebugBackend *backend, uint8_t *out,
                            uint32_t *bytes) {
    FxZ63DebugMenu menu;
    memset(&menu, 0, sizeof(menu));
    uint32_t result = FX_Z63_DEBUG_UNSUPPORTED;
    if (backend && backend->menu_get) result = backend->menu_get(backend->context, &menu);
    if (result != FX_Z63_DEBUG_OK) return result;
    put32(out, menu.installed);
    put32(out + 4, menu.rows);
    put32(out + 8, menu.catalog);
    put32(out + 12, menu.reserved);
    put64(out + 16, menu.page_identity);
    put64(out + 24, menu.descriptor);
    *bytes = 32u;
    return FX_Z63_DEBUG_OK;
}

static uint32_t handle_trigger(FxZ63DebugState *state, const FxZ63DebugBackend *backend,
                               uint32_t action, uint8_t *out, uint32_t *bytes) {
    const uint32_t result = fx_z63_debug_queue_trigger(state, action);
    if (result != FX_Z63_DEBUG_OK) return result;
    put32(out, state->trigger_pending);
    put32(out + 4, action);
    *bytes = 8u;
    fx_z63_debug_log(state, 1u,
                     backend && backend->time_ms ? backend->time_ms(backend->context) : 0u,
                     "host trigger queued");
    return FX_Z63_DEBUG_OK;
}

uint32_t fx_z63_debug_request(FxZ63DebugState *state, const FxZ63DebugBackend *backend,
                              const uint8_t *input, uint32_t input_bytes, uint8_t *output,
                              uint32_t capacity, uint32_t *output_bytes) {
    if (output_bytes) *output_bytes = 0u;
    if (!state || !input || !output || !output_bytes ||
        input_bytes < FX_Z63_DEBUG_HEADER ||
        capacity < FX_Z63_DEBUG_HEADER + FX_Z63_DEBUG_MAX_DATA)
        return FX_Z63_DEBUG_ARGUMENT;
    const uint32_t request_id = get32(input + 8);
    const uint32_t opcode = get16(input + 6);
    uint32_t status = FX_Z63_DEBUG_OK;
    uint32_t data_bytes = 0u;
    memset(output, 0, FX_Z63_DEBUG_HEADER);

    if (get32(input) != UINT32_C(0x47424446) ||
        get16(input + 4) != FX_Z63_DEBUG_PROTOCOL_VERSION || !request_id ||
        get32(input + 28) != 0u)
        status = FX_Z63_DEBUG_INTEGRITY;
    else if (input_bytes != FX_Z63_DEBUG_HEADER)
        status = FX_Z63_DEBUG_ARGUMENT;
    else {
        const uint32_t arg0 = get32(input + 12);
        const uint64_t address = get64(input + 16);
        const uint32_t arg1 = get32(input + 24);
        uint8_t *data = output + FX_Z63_DEBUG_HEADER;
        switch (opcode) {
        case FX_Z63_DEBUG_STATUS:
            if (arg0 || address || arg1) status = FX_Z63_DEBUG_ARGUMENT;
            else {
                fill_status(state, backend, data);
                data_bytes = sizeof(FxZ63DebugStatus);
            }
            break;
        case FX_Z63_DEBUG_REGISTERS:
            if (arg0 || address || arg1) status = FX_Z63_DEBUG_ARGUMENT;
            else status = handle_registers(backend, data, &data_bytes);
            break;
        case FX_Z63_DEBUG_READ_MEMORY:
            if (arg0) status = FX_Z63_DEBUG_ARGUMENT;
            else status = handle_memory(backend, address, arg1, data, &data_bytes);
            break;
        case FX_Z63_DEBUG_MODULES:
            if (address) status = FX_Z63_DEBUG_ARGUMENT;
            else status = handle_modules(backend, arg0, arg1, data, &data_bytes);
            break;
        case FX_Z63_DEBUG_LOGS:
            if (arg0) status = FX_Z63_DEBUG_ARGUMENT;
            else status = handle_logs(state, address, arg1, data, &data_bytes);
            break;
        case FX_Z63_DEBUG_MENU:
            if (arg0 || address || arg1) status = FX_Z63_DEBUG_ARGUMENT;
            else status = handle_menu(backend, data, &data_bytes);
            break;
        case FX_Z63_DEBUG_TRIGGER:
            if (address || arg1) status = FX_Z63_DEBUG_ARGUMENT;
            else status = handle_trigger(state, backend, arg0, data, &data_bytes);
            break;
        case FX_Z63_DEBUG_WRITE_MEMORY:
            status = FX_Z63_DEBUG_DENIED;
            break;
        default:
            status = FX_Z63_DEBUG_UNSUPPORTED;
            break;
        }
    }
    if (status != FX_Z63_DEBUG_OK) {
        data_bytes = 0u;
    } else if (data_bytes > FX_Z63_DEBUG_MAX_DATA) {
        status = FX_Z63_DEBUG_INTEGRITY;
        data_bytes = 0u;
    }
    memcpy(output, "FDBR", 4u);
    put16(output + 4, FX_Z63_DEBUG_PROTOCOL_VERSION);
    put16(output + 6, (uint16_t)opcode);
    put32(output + 8, request_id);
    put32(output + 12, status);
    put32(output + 16, data_bytes);
    put32(output + 20, 1u);
    put32(output + 24, state->trigger_completed);
    put32(output + 28, 0u);
    *output_bytes = FX_Z63_DEBUG_HEADER + data_bytes;
    return FX_Z63_DEBUG_OK;
}
