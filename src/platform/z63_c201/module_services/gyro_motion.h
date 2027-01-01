/* C2.01 read-only motion observations. Included only by gyro_hooks.c.
 * The history cursor advances before the final value and count. Check
 * completion of the independent snapshot copy, both sides of each read.
 * The next slot may already contain a new timestamp; never use it. */
#ifndef FX_Z63_GYRO_MOTION_H
#define FX_Z63_GYRO_MOTION_H

typedef struct {
    uint64_t stamp;
    int16_t points[5][3];
    uint8_t count;
} GyroHistory;

/* Aligned little-endian words in the C2.01 producer. In particular, a
 * changing publication counter must never be assembled from byte reads. */
typedef uint32_t GyroMotionWord __attribute__((may_alias));
static uint32_t motion_u32(const volatile uint8_t *p)
{
    return *(const volatile GyroMotionWord *)(const volatile void *)p;
}

static uint64_t motion_stamp(const volatile uint8_t *p, unsigned i)
{
    p += 8u * i;
    return motion_u32(p) | ((uint64_t)motion_u32(p + 4u) << 32);
}

static int16_t motion_i16(const volatile uint8_t *p)
{
    return (int16_t)(uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static int motion_snapshot(int16_t points[5][3], const int16_t v[6])
{
    const volatile uint8_t *p = fw_view(Z63_GYRO_SNAPSHOT_ADDR, 144u);
    if (!p) return 0;
    for (unsigned a = 0; a < 3u; ++a) {
        const volatile uint8_t *group = p + 24u * a;
        if (motion_i16(group + 26u) != v[a]) return 0;
        for (unsigned j = 0; j < 5u; ++j)
            points[j][a] = motion_i16(group + 20u - 2u * j);
        if (points[4][a] != v[a + 3u]) return 0;
    }
    return 1;
}

/* The completed counter advances after all history stores and the raw copy.
 * Comparing the decoded snapshot alone is insufficient for stationary scenes. */
static int motion_published(const volatile uint8_t *p, uint32_t seq)
{
    return p && !p[8] && motion_u32(p) == seq && motion_u32(p + 4u) == seq;
}

/* Return newest first. Match the latest fully published packet, checking
 * all fifteen words rather than assigning an older clock on a partial hit. */
static unsigned motion_history(GyroHistory rows[7], const int16_t snapshot[5][3],
                               uint64_t last, uint32_t seq, uint32_t *gap)
{
    const volatile uint8_t *p = fw_view(Z63_GYRO_HISTORY_ADDR, 0x229u);
    if (!p) return 0;
    unsigned cursor = p[0x228], n = 0;
    /* Case 3 advances this cursor once, then increments both snapshot
     * counters once. In the short interval before busy is set, both old
     * counters still agree. The modulo check also guards the first sample. */
    if (cursor != (seq & 7u)) return 0;
    atomic_thread_fence(memory_order_acquire);
    for (unsigned k = 1u; k <= 7u; ++k) {
        unsigned i = (cursor + 8u - k) & 7u;
        uint64_t stamp = motion_stamp(p, i);
        if (!stamp || (n && stamp >= rows[n - 1u].stamp) || stamp < last) break;
        GyroHistory *r = rows + n;
        r->stamp = stamp;
        r->count = p[0x220u + i];
        for (unsigned a = 0u; a < 3u; ++a) {
            const volatile uint8_t *src = p + 64u + 160u * a + 20u * i;
            for (unsigned j = 0u; j < 5u; ++j) {
                int32_t x = (int32_t)motion_u32(src + 4u * j);
                if (x < INT16_MIN || x > INT16_MAX) return 0;
                r->points[j][a] = (int16_t)x;
            }
        }
        atomic_thread_fence(memory_order_acquire);
        if (stamp != motion_stamp(p, i) || cursor != p[0x228]) return 0;
        if (!n && memcmp(snapshot, r->points, sizeof(r->points))) return 0;
        ++n;
        if (stamp == last || (!last && n == 2u)) break;
    }
    if (n && last && rows[n - 1u].stamp != last) *gap = GYRO_M_GAP;
    return n;
}

static void motion_context(FxZ63GyroMotionWire *row, uint64_t obj, uint32_t mode)
{
    if (mode == UINT32_MAX) return;
    row->mode = mode;
    const volatile uint8_t *profile = fw_view(obj + 0x390u, 12u);
    if (profile) {
        for (unsigned i = 0; i < 3u; ++i) row->profile[i] = motion_u32(profile + 4u * i);
        row->flags |= GYRO_M_PROFILE;
        if (fxi_gyro.ring.result_enabled && !(obj & 3u))
            row->flags |= gyro_ratio_code(fw_view(obj, 0x3a8u)) << 8;
    } else row->flags |= GYRO_M_GAP;
    /* 0 and 2 bypass the other decoder. Its buffer could be stale. */
    if (mode == 0u || mode == 2u) return;
    const volatile uint8_t *p = fw_view(Z63_GYRO_AUX_ADDR, 28u);
    if (!p) { row->flags |= GYRO_M_GAP; return; }
    int32_t x = (int32_t)motion_u32(p + 8u), y = (int32_t)motion_u32(p + 12u);
    uint32_t weight = motion_u32(p + 24u);
    if (x != (int16_t)x || y != (int16_t)y || weight > UINT8_MAX) {
        row->flags |= GYRO_M_GAP;
        return;
    }
    row->aux[0] = (int16_t)x;
    row->aux[1] = (int16_t)y;
    row->weight = (uint8_t)weight;
    row->flags |= GYRO_M_AUX;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "core/module_memory.h"
/* The stock movie path allocates from the same pool. Protect the Port's
 * existing free-space margins and recheck after a concurrent allocation.
 * Only a new, unpublished buffer may be returned to the allocator. */
extern void *fx_port_allocate(uint32_t bytes);
extern void fx_port_release(void *memory);
static void *stock_pool_alloc(uint32_t bytes, uint32_t keep)
{
    uint32_t left, largest;
    module_memory_pool(&left, &largest);
    if (left < PORT_MEMORY_RESERVE + bytes + 32u + keep ||
        largest < PORT_MEMORY_RESERVE_PIECE + bytes + 32u + keep) return NULL;
    void *p = fx_port_allocate(bytes);
    if (!p) return NULL;
    module_memory_pool(&left, &largest);
    if (left >= PORT_MEMORY_RESERVE + keep && largest >= PORT_MEMORY_RESERVE_PIECE + keep) return p;
    fx_port_release(p);
    return NULL;
}
#endif

/* One bounded retry on attach only. Buffers and their masks are retained
 * across leases. No allocations or size changes on the capture path. */
static void *optional_fifo(uint32_t slots, uint32_t small, uint32_t stride,
                           uint32_t keep, uint32_t *mask)
{
    void *p = stock_pool_alloc(slots * stride, keep);
    if (!p && slots > small) {
        slots = small;
        p = stock_pool_alloc(slots * stride, 0u);
    }
    *mask = p ? slots - 1u : 0u;
    return p;
}

/* Stream lock held. Publish a complete group or account for the whole loss.
 * A separate FIFO keeps legacy reads and the new history cursor independent. */
static void capture_motion(GyroClipSlot *slot, const FxZ63GyroSample *sample,
                           uint64_t obj, uint32_t mode)
{
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    FxZ63GyroMotionWire primary = {0};
    primary.ticks = sample->ticks;
    primary.index = atomic_load_explicit(&slot->samples, memory_order_relaxed);
    memcpy(primary.v, sample->v, sizeof(primary.v));
    primary.flags = GYRO_M_PRIMARY;
    motion_context(&primary, obj, mode);
    GyroHistory history[7];
    uint32_t gap = 0;
    uint64_t last = slot->motion_stamp;
    const volatile uint8_t *pub = fw_view(Z63_GYRO_PUBLICATION_ADDR, 9u);
    uint32_t seq = pub ? motion_u32(pub) : 0u;
    int ready = motion_published(pub, seq);
    atomic_thread_fence(memory_order_acquire);
    int valid = motion_snapshot(primary.history, sample->v);
    unsigned n = valid && ready ? motion_history(history, primary.history, last, seq, &gap) : 0u;
    atomic_thread_fence(memory_order_acquire);
    /* Snapshot decoding and history publication are separate operations.
     * Discard a torn copy even when both six-word endpoints are identical. */
    if (valid) {
        int16_t check[5][3];
        valid = motion_snapshot(check, sample->v) &&
                !memcmp(check, primary.history, sizeof(check));
        atomic_thread_fence(memory_order_acquire);
    }
    if (n && (!valid || !motion_published(pub, seq) ||
              (!last && history[0].stamp <= ring->last_history) ||
              (last && (history[0].stamp == last) != (seq == slot->motion_serial))))
        n = 0;
    if (n && last) {
        uint32_t fresh = n - (history[n - 1u].stamp == last);
        if (seq - slot->motion_serial < fresh) n = 0;
    }
    uint64_t previous = 0u;
    if (!n) {
        primary.flags |= GYRO_M_GAP;
        if (valid) primary.flags |= GYRO_M_SNAPSHOT;
        else memset(primary.history, 0, sizeof(primary.history));
    } else if (history[0].stamp == last) {
        primary.flags |= GYRO_M_REPEAT;
        primary.stamp = last;
        memset(primary.history, 0, sizeof(primary.history));
        n = 0u;
    } else {
        if (n > 1u && (!last || history[n - 1u].stamp == last))
            previous = history[--n].stamp;
        else if (!last && primary.index) gap = GYRO_M_GAP;
        if (last && seq - slot->motion_serial != n) gap = GYRO_M_GAP;
        slot->motion_serial = seq;
        slot->motion_stamp = ring->last_history = history[0].stamp;
    }
    unsigned need = n ? n : 1u;
    unsigned free_rows = (ring->motion_tail - 1u - ring->motion_head) & ring->motion_mask;
    if (need > free_rows) {
        slot->motion_lost += need;
        return;
    }
    for (unsigned k = need; k; --k) {
        FxZ63GyroMotionWire *dest = &ring->motion[ring->motion_head];
        if (k == 1u) *dest = primary;
        else {
            memset(dest, 0, sizeof(*dest));
            dest->ticks = sample->ticks;
            dest->index = primary.index;
            memcpy(dest->v, sample->v, sizeof(dest->v));
        }
        if (n) {
            GyroHistory *h = &history[k - 1u];
            dest->flags |= GYRO_M_HISTORY | (k == 1u ? GYRO_M_MATCH : 0u);
            dest->stamp = h->stamp;
            dest->previous = previous;
            dest->count = h->count;
            memcpy(dest->history, h->points, sizeof(dest->history));
            if ((k == need && gap) || !h->count || h->count > 5u ||
                (previous && (h->stamp - previous) / 8000u != h->count))
                dest->flags |= GYRO_M_GAP;
            previous = h->stamp;
        }
        ring->motion_head = (ring->motion_head + 1u) & ring->motion_mask;
        ++slot->motion_rows;
    }
}
#endif
