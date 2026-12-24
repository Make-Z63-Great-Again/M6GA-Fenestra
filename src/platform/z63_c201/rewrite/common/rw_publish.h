/* One writer, many readers, no locks, no waiting. A reader gets one complete
 * published record or nothing, never a mixture.
 * The writer fills the next slot of a small ring and then advances `serial`.
 * A reader copies the current slot and accepts the copy only if the writer has
 * not come round to that slot meanwhile. serial == 0 means nothing published.
 * Writers must be serialized by the caller (the service layer already is). */
#ifndef RW_PUBLISH_H
#define RW_PUBLISH_H
#include "rw_base.h"
#define RW_PUBLISH_SLOTS 4u
#define RW_PUBLISH_TRIES 2u

#define RW_PUBLISHER(Name, WORDS)                                                        \
    typedef struct {                                                                     \
        _Atomic uint32_t serial;                                                         \
        _Atomic uint32_t slot[RW_PUBLISH_SLOTS][(WORDS)];                                \
    } Name

static inline uint32_t rw_publish_words(_Atomic uint32_t *serial, _Atomic uint32_t *slots,
                                        uint32_t words, const uint32_t *in) {
    uint32_t next = atomic_load_explicit(serial, memory_order_relaxed) + 1u;
    if (!next) next = RW_PUBLISH_SLOTS;                  /* 0 stays "never published" */
    _Atomic uint32_t *to = slots + (next % RW_PUBLISH_SLOTS) * words;
    /* Pairs with the reader's acquire fence: a reader that sees any new word
     * also sees that serial had already moved near this slot. */
    atomic_thread_fence(memory_order_release);
    for (uint32_t i = 0; i < words; ++i) atomic_store_explicit(&to[i], in[i], memory_order_relaxed);
    atomic_store_explicit(serial, next, memory_order_release);
    return next;
}

/* Returns the serial of the copied record, or 0 if there is none / it kept changing. */
static inline uint32_t rw_snapshot_words(const _Atomic uint32_t *serial, const _Atomic uint32_t *slots,
                                         uint32_t words, uint32_t *out) {
    for (uint32_t t = 0; t < RW_PUBLISH_TRIES; ++t) {
        uint32_t s = atomic_load_explicit(serial, memory_order_acquire);
        if (!s) return 0u;
        const _Atomic uint32_t *from = slots + (s % RW_PUBLISH_SLOTS) * words;
        for (uint32_t i = 0; i < words; ++i) out[i] = atomic_load_explicit(&from[i], memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        /* The slot is rewritten only while publishing s + SLOTS, i.e. once serial
         * has reached s + SLOTS - 1. */
        if ((uint32_t)(atomic_load_explicit(serial, memory_order_relaxed) - s) < RW_PUBLISH_SLOTS - 1u) return s;
    }
    return 0u;
}
#endif
