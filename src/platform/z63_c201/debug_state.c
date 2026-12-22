/* Small debug state helpers shared by the Port proxy and host regressions. */
#include "z63_debug_bridge.h"
#include "fenestra_memory.h"
#include "fenestra_sha256.h"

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

