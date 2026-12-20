#ifndef FENESTRA_Z63_PRECAPTURE_RING_H
#define FENESTRA_Z63_PRECAPTURE_RING_H

#include <stddef.h>
#include <stdint.h>

/* Bounded pin ledger for stock HE strips the Port keeps alive.
 *
 * The stock release path (0x41045c14 -> 0x40cdc564) has no reference
 * count: it frees immediately. Skipping that free is therefore the only
 * way to keep a strip, and this ledger is what makes the skip safe:
 * every pinned strip is accounted, a full ledger rejects the pin before
 * the stock free is skipped, and each strip is unpinned exactly once.
 *
 * Layout is public so the Port can embed it in FxZ63PortState. Fields
 * are private. Serialize calls externally. */
enum { FX_Z63_PC_RING_SLOTS = 8u };

typedef struct {
    uintptr_t strip;    /* Stock HE strip (R+0x6c0). Zero means free. */
    uint64_t tag;       /* Caller metadata, e.g. frame sequence. */
} FxZ63PcPin;

typedef struct {
    FxZ63PcPin pins[FX_Z63_PC_RING_SLOTS];
    uint32_t used;
    uint32_t rejected;  /* Pins refused because the ledger was full. */
    /* Monotonic DIAG counters; they saturate instead of wrapping. */
    uint32_t admitted;  /* RAW member reserved at stock mark. */
    uint32_t kept;      /* Strips retained past the stock TDEC free. */
    uint32_t published; /* RAW descriptors published to the stock entry. */
    uint32_t refused;   /* Strips the geometry or ledger check rejected. */
    uint32_t last_refused; /* Why the last selected frame was refused. */
} FxZ63PcRing;

typedef enum {
    FX_Z63_PC_RING_OK = 0,
    FX_Z63_PC_RING_DUPLICATE,
    FX_Z63_PC_RING_FULL,
    FX_Z63_PC_RING_INVALID,
} FxZ63PcRingResult;

static inline void fx_z63_pc_ring_init(FxZ63PcRing *ring) {
    uint32_t i;
    if (!ring) return;
    ring->used = ring->rejected = 0u;
    ring->admitted = ring->kept = ring->published = ring->refused = 0u;
    ring->last_refused = 0u;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        ring->pins[i].strip = 0u;
        ring->pins[i].tag = 0u;
    }
}

/* Pin a strip. OK: caller must skip the stock free. DUPLICATE: already
 * pinned, also skip the free (no double pin). FULL: ledger exhausted,
 * caller must let the stock free run so nothing leaks. INVALID strips
 * are never pinned. */
static inline FxZ63PcRingResult fx_z63_pc_ring_pin(FxZ63PcRing *ring,
                                                   uintptr_t strip,
                                                   uint64_t tag) {
    uint32_t i;
    if (!ring || !strip) return FX_Z63_PC_RING_INVALID;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip) return FX_Z63_PC_RING_DUPLICATE;
    }
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == 0u) {
            ring->pins[i].strip = strip;
            ring->pins[i].tag = tag;
            ++ring->used;
            return FX_Z63_PC_RING_OK;
        }
    }
    ++ring->rejected;
    return FX_Z63_PC_RING_FULL;
}

/* Unpin. Returns the strip so the caller can hand it to the stock free
 * path; returns 0 when the strip was not pinned (nothing to release). */
static inline uintptr_t fx_z63_pc_ring_unpin(FxZ63PcRing *ring, uintptr_t strip) {
    uint32_t i;
    if (!ring || !strip) return 0u;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip) {
            ring->pins[i].strip = 0u;
            ring->pins[i].tag = 0u;
            --ring->used;
            return strip;
        }
    }
    return 0u;
}

static inline int fx_z63_pc_ring_holds(const FxZ63PcRing *ring, uintptr_t strip) {
    uint32_t i;
    if (!ring || !strip) return 0;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i) {
        if (ring->pins[i].strip == strip) return 1;
    }
    return 0;
}

#endif
