/* Atomics must be inline: the Port has no libgcc with the __aarch64_* helpers. */
#if defined(__aarch64__) && defined(__GNUC__) && !defined(__clang__)
#pragma GCC target("no-outline-atomics")
#endif
#include "h265_quality_state.h"

#define MARK_SHIFT 16
#define MAX_TRIES 4u     /* only a change or the first row of the same recording can interfere */

static uint32_t mark_of(uint32_t session) { return ((session & 0x7FFFu) | 0x8000u) << MARK_SHIFT; }
static uint32_t mark_in(uint32_t word) { return word & 0xFFFF0000u; }

uint32_t rwhq_state_look(uint32_t word, uint32_t session) {
    const int in_use = session && mark_in(word) == mark_of(session);
    return (word & RWHQ_STATE_LEAVING) && !in_use ? 0u : word & RWHQ_STATE_SETTING;
}

uint32_t rwhq_state_use(RwhqState *state, uint32_t session) {
    uint32_t word = atomic_load_explicit(state, memory_order_acquire);
    if (!session) return rwhq_state_look(word, 0u);
    for (uint32_t i = 0u; i < MAX_TRIES; ++i) {
        const uint32_t setting = rwhq_state_look(word, session);
        if (mark_in(word) == mark_of(session)) return setting;
        const uint32_t marked = setting | (word & RWHQ_STATE_CLOSED) | mark_of(session);
        if (atomic_compare_exchange_strong_explicit(state, &word, marked, memory_order_acq_rel, memory_order_acquire))
            return setting;
    }
    return 0u;
}

int rwhq_state_replace(RwhqState *state, uint32_t seen, uint32_t setting) {
    return !(seen & RWHQ_STATE_CLOSED) &&
           atomic_compare_exchange_strong_explicit(state, &seen, setting, memory_order_acq_rel, memory_order_relaxed);
}

void rwhq_state_end(RwhqState *state, uint32_t flags) {
    atomic_fetch_or_explicit(state, flags, memory_order_acq_rel);
}
