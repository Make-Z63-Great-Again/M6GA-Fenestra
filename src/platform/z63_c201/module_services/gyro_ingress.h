/* H9. Only the completion callback writes this FIFO. The consumer owns
 * the stream lock. No pointer into a lease, mutable stock slot, or video
 * object crosses the boundary. Publish only complete, coherent copies. */
#pragma once

__attribute__((visibility("hidden"))) _Atomic uint32_t fxi_gyro_clocks[21];
#include "gyro_midframe.h"

static uint32_t bounded_count(uint32_t delta, uint32_t limit)
{
    return delta < limit ? delta : limit;
}

enum { GYRO_INBOX = 16 };
typedef struct {
    GyroPacket wire;
    uint64_t lease;
    uint32_t session, clip, counts[21];
} GyroArrival;
static struct {
    GyroArrival items[GYRO_INBOX];
    _Atomic uint32_t head, tail;
    uint32_t fault_epoch; /* producer only */
} inbox;
static atomic_flag receiving = ATOMIC_FLAG_INIT;

static void drain_packets(FxZ63RecordingSnapshot take);

/* One additional scheduling opportunity per fresh publication at most.
 * The stream lock serializes this token with slot reuse and STOP. Never
 * wait for the consumer, allocate, or send a request from here. */
__attribute__((visibility("hidden"))) int fxi_gyro_admit_odd(void)
{
    static uint64_t last_lease;
    static uint32_t last_session, last_id, last_samples;
    if (!stream_active() || !fxi_gyro_stream_try()) return 0;
    int admitted = 0;
    FxZ63RecordingSnapshot take = fxi_gyro_movie_snapshot();
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    uint32_t id = fxi_gyro_clip_id(word);
    GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    uint64_t lease = atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire);
    uint32_t n = atomic_load_explicit(&slot->samples, memory_order_relaxed);
    uint32_t num = atomic_load_explicit(&slot->fps_num, memory_order_relaxed);
    uint32_t den = atomic_load_explicit(&slot->fps_den, memory_order_relaxed);
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_acquire);
    const uint32_t ready = GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES;
    if (lease && take.phase == 2u && take.session &&
        (word & (ready | GYRO_CLIP_SKIP)) == ready &&
        atomic_load_explicit(&slot->session, memory_order_relaxed) == take.session &&
        atomic_load_explicit(&ring->packets, memory_order_acquire) &&
        atomic_load_explicit(&slot->fps_source, memory_order_relaxed) == FX_Z63_GYRO_FPS_SRC_SETTING &&
        ((num == 240000u && den == 1001u) || (num == 200u && den == 1u)) &&
        n && (lease != last_lease || take.session != last_session || id != last_id || n != last_samples) &&
        (head + GYRO_PACKET_CAP - tail) % GYRO_PACKET_CAP < GYRO_PACKET_CAP * 3u / 4u &&
        !atomic_load_explicit(&slot->dropped, memory_order_relaxed) && stream_active()) {
        last_lease = lease;
        last_session = take.session;
        last_id = id;
        last_samples = n;
        atomic_fetch_add_explicit(&fxi_gyro_clocks[9], 1u, memory_order_relaxed);
        admitted = 1;
    }
    fxi_gyro_stream_give();
    return admitted;
}

static int retain_packet(uint64_t ticks, uint64_t lease, uint32_t session, uint32_t clip)
{
    if (atomic_flag_test_and_set_explicit(&receiving, memory_order_acquire)) return 0;
    uint32_t head = atomic_load_explicit(&inbox.head, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&inbox.tail, memory_order_acquire);
    GyroArrival *a = &inbox.items[head % GYRO_INBOX];
    /* A full FIFO can outlive contention by one callback. Reclaim its
     * slots once, only if the consumer lock is already available. */
    if (head - tail == GYRO_INBOX && fxi_gyro_stream_try()) {
        drain_packets(fxi_gyro_movie_snapshot());
        fxi_gyro_stream_give();
        tail = atomic_load_explicit(&inbox.tail, memory_order_acquire);
    }
    int ok = (head - tail) < GYRO_INBOX && ticks != UINT64_MAX &&
             copy_packet(&a->wire, ticks);
    if (ok) {
        for (unsigned i = 0; i < 8u; ++i)
            a->counts[i] = atomic_load_explicit(&fxi_gyro_clocks[i], memory_order_relaxed);
        /* Snapshot faults before publication, never at FIFO drain. If a
         * row is lost, the epoch change survives until a committed row. */
        if (atomic_exchange_explicit(&fxi_gyro_clocks[8], 0u, memory_order_acq_rel))
            ++inbox.fault_epoch;
        a->counts[8] = inbox.fault_epoch;
        for (unsigned i = 9u; i < 21u; ++i)
            a->counts[i] = atomic_load_explicit(&fxi_gyro_clocks[i], memory_order_relaxed);
        a->lease = lease;
        a->session = session;
        a->clip = clip;
        atomic_store_explicit(&inbox.head, head + 1u, memory_order_release);
    }
    atomic_flag_clear_explicit(&receiving, memory_order_release);
    return ok;
}

/* Called under the stream lock before a transition, including stop. A
 * bounded snapshot prevents new arrivals from extending the drain. */
static void drain_packets(FxZ63RecordingSnapshot take)
{
    uint32_t tail = atomic_load_explicit(&inbox.tail, memory_order_relaxed);
    uint32_t head = atomic_load_explicit(&inbox.head, memory_order_acquire);
    while (tail != head) {
        GyroArrival *a = &inbox.items[tail % GYRO_INBOX];
        uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
        int valid = a->lease && a->lease == atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire) &&
            atomic_load_explicit(&fxi_gyro.ring.packets, memory_order_acquire) && stream_active();
        if (valid && fxi_gyro_other_session(word, a->session) && take.session == a->session &&
            ((fxi_gyro_clip_id(word) + 1u) & GYRO_CLIP_MASK) == a->clip)
            word = fxi_gyro_clip_transition(0u, a->wire.ticks);
        if (valid && fxi_gyro_clip_id(word) == a->clip &&
            !fxi_gyro_other_session(word, a->session) &&
            ((word & (GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES)) || take.session == a->session)) {
            fxi_gyro_sync_unbound(word, a->session);
            GyroClipSlot *slot = &fxi_gyro_clips[a->clip % GYRO_CLIPS];
            uint32_t saved = atomic_load_explicit(&slot->samples, memory_order_relaxed);
            if (saved && a->counts[8] == slot->arrival_counts[8] &&
                a->wire.sequence == slot->motion_serial + 1u) {
                /* H9: evaluations, even/odd (2,0) inputs, rejects,
                 * requests, elapsed check, standard 20/21, alternate. */
                static const uint8_t limits[8] = {3, 2, 2, 2, 3, 1, 1, 1};
                uint32_t code = 0;
                for (unsigned i = 0; i < 8u; ++i) {
                    uint32_t limit = limits[i];
                    uint32_t delta = a->counts[i] - slot->arrival_counts[i];
                    code = code * (limit + 1u) + bounded_count(delta, limit);
                }
                /* Index 8 is the fault epoch, not a count. */
                code = code * 4u + bounded_count(a->counts[9] - slot->arrival_counts[9], 3u);
                code = midframe_code(a->counts, slot->arrival_counts, code);
                a->wire.flags |= (uint16_t)(0x2000u | ((code & 511u) << 4));
                a->wire.slot |= (uint8_t)((code >> 9) << 3);
            } else {
                a->wire.flags |= 0x0400u; /* H9 baseline */
            }
            store_sample(word, a->session, 0u, 0u, &a->wire);
            if (atomic_load_explicit(&slot->samples, memory_order_relaxed) != saved)
                for (unsigned i = 0; i < 21u; ++i) slot->arrival_counts[i] = a->counts[i];
        } else if (valid) {
            /* A late publication may no longer have a writable clip. */
            if (fxi_gyro_clip_id(word) == a->clip && !fxi_gyro_other_session(word, a->session))
                fxi_gyro_missed_sample(word);
            else
                atomic_fetch_add_explicit(&fxi_gyro.ring.dropped, 1u, memory_order_relaxed);
        }
        atomic_store_explicit(&inbox.tail, ++tail, memory_order_release);
    }
}

/* No timer, frame callback, card I/O or retry on the producer side.
 * Capture the arrival counter before movie bookkeeping and keep it even
 * if the consumer cannot run until a later callback. */
void fx_z63_gyro_packet_hook(void)
{
    if (!atomic_load_explicit(&fxi_gyro.ring.packets, memory_order_acquire) || !stream_active()) return;
    uint64_t lease = atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire);
    uint64_t ticks = fw_ticks();
    FxZ63RecordingSnapshot take = fxi_gyro_movie_snapshot();
    int retained = 0;
    if (take.phase == 2u) {
        uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
        uint32_t id = (fxi_gyro_clip_id(word) + (uint32_t)fxi_gyro_other_session(word, take.session)) & GYRO_CLIP_MASK;
        retained = retain_packet(ticks, lease, take.session, id);
        if (!retained)
            fxi_gyro_missed_sample(word);
    }
    if (fxi_gyro_stream_try()) {
        void *notify = NULL;
        if (stream_active() && lease == atomic_load_explicit(&fxi_gyro_lease, memory_order_acquire)) {
            FxZ63RecordingSnapshot current = fxi_gyro_movie_snapshot();
            uint32_t word = fxi_gyro_clip_observe(current);
            if (retained && current.phase == 2u && current.session == take.session)
                notify = packet_wait_ready(word, current.session, lease, ticks);
        }
        fxi_gyro_stream_give();
        packet_wait_signal(notify);
    }
}
