/* Selection and take ID are one word. A recorder request that races an
 * idle menu confirmation either sees the new value, or invalidates the
 * compare/exchange before the GUI can publish a different value. Neither
 * encoder path waits for the menu lock or for a module service tick. */
#ifndef FX_Z63_NRAW_TIER_MENU_H
#define FX_Z63_NRAW_TIER_MENU_H
#include "nraw_tier_internal.h"

#define NRAW_MENU_BOUND 0x100u
#define NRAW_MENU_PICK(word) (((uint32_t)(word) >> 4u) & 7u)

static inline uint32_t nraw_tier_of(uint64_t word)
{
    /* Zero means use the stock decision, including High/Normal. */
    return ((uint32_t)word & 15u) - 1u;
}

static inline uint32_t nraw_use_tier(NrawState *st)
{
    uint64_t word = atomic_load_explicit(&st->choice, memory_order_acquire);
    for (unsigned i = 0u; i < 4u && (word & NRAW_MENU_BOUND); ++i) {
        const uint32_t session = fx_z63_recording_preset_session();
        if (!session || session == (word >> 32)) break;
        const uint64_t marked = ((uint64_t)session << 32) | (uint32_t)word;
        if (atomic_compare_exchange_strong_explicit(&st->choice, &word, marked,
                                                   memory_order_acq_rel, memory_order_acquire))
            break;
    }
    return nraw_tier_of(word);
}

static inline int nraw_select(NrawState *st, uint64_t before, uint32_t tier, uint32_t pick)
{
    const uint64_t next = (before & NRAW_MENU_BOUND) | (pick << 4u) | (tier + 1u);
    return atomic_compare_exchange_strong_explicit(&st->choice, &before, next,
                                                  memory_order_acq_rel, memory_order_acquire);
}
#endif
