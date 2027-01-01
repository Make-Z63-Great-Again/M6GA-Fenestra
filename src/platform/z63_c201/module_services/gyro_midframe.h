/* H17: bounded, worker-only event 62 notice. No timer in a recording
 * callback, no direct sensor command and no artificial packet timestamps. */
#pragma once
__attribute__((visibility("hidden"))) _Atomic uint64_t fxi_gyro_anchor;

/* H12 uses previously reserved codes only when new telemetry exists.
 * Diagnostic bits denote occurrence within a packet interval, not
 * elapsed time or proof of a response. H9-only intervals are unchanged. */
static uint32_t midframe_code(const uint32_t *a, const uint32_t *b, uint32_t legacy)
{
    /* Ordinary requests, early, late, waiting for fresh data, in window,
     * unavailable queue, extra notices, command 7 attempts. */
    static const uint8_t indices[] = {4,11,15,16,14,12,13,10};
    static const uint8_t radix[] = {3,2,2,2,2,2,2,3};
    /* A tail notice implies both window entry and notice. Drop these
     * two digits to fit 144 combinations in the remaining code space. */
    int tail = a[17] != b[17];
    int ahead = a[19] != b[19];
    int signalled = ahead || a[18] != b[18];
    int compact = signalled && !tail && a[12] == b[12];
    int prearmed = compact && ahead && a[15] == b[15];
    uint32_t code = 0, activity = 0;
    for (unsigned i = 0; i < sizeof(indices); ++i) {
        unsigned k = indices[i];
        if ((tail || compact) && (k == 14u || k == 13u)) continue;
        if (compact && k == 12u) continue;
        if (prearmed && k == 15u) continue;
        uint32_t delta = a[k] - b[k];
        if (signalled && (k == 13u || k == 14u)) delta = 1u;
        if (i) activity |= delta;
        code = code * radix[i] + (delta < radix[i] ? delta : radix[i] - 1u);
    }
    /* Preserve every H15 digit. Mark only unambiguous single-command
     * intervals with no other diagnostics. Leave 16383 invalid. */
    if (a[20] != b[20] && !tail && a[4] == b[4] && a[11] == b[11] &&
        a[15] == b[15] && a[16] == b[16] && a[12] == b[12] &&
        a[10] - b[10] == 1u && (signalled || a[13] != b[13]))
        return 16380u + (ahead ? 2u : signalled ? 1u : 0u);
    if (prearmed) return 16344u + code;
    if (compact) return 16272u + code;
    if (tail) return 16128u + code;
    return activity ? 15552u + code : legacy;
}

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "fenestra_worker_wait.h"
/* The stream lock protects registration and consumption. Only the
 * persistent native wait object crosses the unlock, never module state. */
static struct {
    void *wait;
    uint64_t anchor, lease, first, last, until;
    uint32_t session, owner, generation;
} packet_wait;
static _Atomic uint64_t wake_grant, ahead_grant, park_until;

static void *packet_wait_ready(uint32_t word, uint32_t session, uint64_t lease, uint64_t ticks)
{
    void *wait = packet_wait.wait;
    if (!wait) return NULL;
    uint64_t anchor = atomic_load(&fxi_gyro_anchor);
    int ahead = packet_wait.until != 0;
    /* The current extra reply has no grant. It cannot spend a wait
     * registered for the following ordinary request. */
    if (ahead && (!anchor || anchor <= packet_wait.anchor)) return NULL;
    packet_wait.wait = NULL;
    atomic_store(&park_until, 0u);
    if (ahead ? ticks > packet_wait.until : anchor != packet_wait.anchor) return NULL;
    GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(word) % GYRO_CLIPS];
    if (anchor != atomic_load(&fxi_gyro_anchor) || lease != packet_wait.lease ||
        session != packet_wait.session || packet_wait.owner != atomic_load(&fxi_gyro_owner) ||
        packet_wait.generation != atomic_load(&fxi_gyro_generation) ||
        atomic_load(&slot->session) != session || atomic_load(&slot->dropped) ||
        atomic_load(&slot->last_ticks) != ticks || ticks <= anchor ||
        ticks - anchor < packet_wait.first || fw_ticks() - anchor > packet_wait.last) return NULL;
    if (ahead) atomic_store(&ahead_grant, anchor);
    atomic_store_explicit(&wake_grant, anchor, memory_order_release);
    return wait;
}

static void packet_wait_signal(void *wait)
{
    if (wait) fx_worker_wait_signal(wait);
}
#else
static void *packet_wait_ready(uint32_t word, uint32_t session, uint64_t lease, uint64_t ticks)
{
    (void)word; (void)session; (void)lease; (void)ticks;
    return NULL;
}
static void packet_wait_signal(void *wait) { (void)wait; }
#endif

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define GYRO_AT(type, addr) (*(volatile const type *)(uintptr_t)(addr))
static int notice_ready(void)
{
    /* Only the known mode-1 state-0 pair maps to C. Leave both the
     * secondary operation and any unconsumed notification alone. */
    return GYRO_AT(uint32_t, Z63_GYRO_ACTIVE_MODE) == 1u &&
           GYRO_AT(uint32_t, Z63_GYRO_QUEUE_MODE) == 1u &&
           GYRO_AT(uint64_t, Z63_GYRO_NOTICE_SLOT) == Z63_GYRO_NOTICE_FN &&
           !GYRO_AT(uint32_t, Z63_GYRO_SUBSTATE) &&
           !GYRO_AT(uint8_t, Z63_GYRO_PENDING62) &&
           !GYRO_AT(uint8_t, Z63_GYRO_SUPPRESSED) &&
           !GYRO_AT(uint8_t, Z63_GYRO_BUSY_C) &&
           !GYRO_AT(uint8_t, Z63_GYRO_BUSY_C + 1u);
}
#undef GYRO_AT

/* Stream lock held. One ordinary publication after the current grant
 * must already be safely in this clip. Never issue catch-up work. */
typedef struct {
    uint32_t session, saved;
    uint64_t ticks;
} GyroProgress;

/* Private to the service lock. Do not take a late opportunity after
 * seeing a busy queue on this grant, or without two new publications
 * since a previous notice (a single normal reply is insufficient). */
static GyroProgress last_notice;
static uint64_t busy_grant;

static uint32_t midframe_fps(uint64_t anchor, GyroProgress *progress, uint32_t *pending)
{
    FxZ63RecordingSnapshot take = fxi_gyro_movie_snapshot();
    uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
    const uint32_t ready = GYRO_CLIP_HAS_PATH | GYRO_CLIP_HAS_SAMPLES;
    if (take.phase != 2u || !take.session || (word & (ready | GYRO_CLIP_SKIP)) != ready)
        return 0;
    GyroClipSlot *slot = &fxi_gyro_clips[fxi_gyro_clip_id(word) % GYRO_CLIPS];
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    uint32_t used = (atomic_load(&ring->head) + GYRO_PACKET_CAP -
                     atomic_load(&ring->tail)) % GYRO_PACKET_CAP;
    if (!used || used >= GYRO_PACKET_CAP * 3u / 4u || !atomic_load(&ring->packets) ||
        atomic_load(&slot->session) != take.session || atomic_load(&slot->dropped) ||
        !atomic_load(&slot->samples) ||
        atomic_load(&slot->fps_source) != FX_Z63_GYRO_FPS_SRC_SETTING) return 0;
    uint32_t n = atomic_load(&slot->fps_num), d = atomic_load(&slot->fps_den);
    uint32_t fps = 0;
    if (d == 1001u && (n == 24000u || n == 30000u || n == 60000u || n == 120000u || n == 240000u))
        fps = n / 1000u;
    if (d == 1u && (n == 25u || n == 50u || n == 100u || n == 200u)) fps = n;
    progress->session = take.session;
    progress->ticks = atomic_load(&slot->last_ticks);
    if (fps && progress->ticks <= anchor) {
        *pending = fps;
        atomic_fetch_add_explicit(&fxi_gyro_clocks[16], 1u, memory_order_relaxed);
        return 0;
    }
    progress->saved = atomic_load(&slot->samples);
    return fps;
}

#include "gyro_family.h"

static void midframe_try(uint64_t anchor, void *wait, uint32_t *park)
{
    uint64_t rate = fw_rate();
    if (rate < 1000000u || rate > 1000000000u || fw_ticks() - anchor > rate / 23u) return;
    if (!fxi_gyro_stream_try()) return;
    GyroProgress progress = {0};
    uint32_t pending = 0;
    uint32_t fps = midframe_fps(anchor, &progress, &pending);
    packet_wait.wait = NULL;
    atomic_store(&park_until, 0u);
    uint32_t setting = pending ? pending : fps;
    if (atomic_load_explicit(&fxi_gyro_anchor, memory_order_acquire) == anchor) {
        setting = family_cadence(anchor, rate, setting, progress.session);
        if (fps) fps = setting;
    } else {
        setting = 0u;
    }
    if (setting && wait)
        *park = register_packet_wait(anchor, rate, setting, progress.session, !pending, wait);
    fxi_gyro_stream_give();
    if (!fps || atomic_load_explicit(&fxi_gyro_anchor, memory_order_acquire) != anchor) return;

    if (fps < 200u) {
        family_poll(anchor, rate, fps, &progress);
        return;
    }
    if (fw_ticks() - anchor > rate / 200u) return;
    uint32_t ordinary = atomic_load_explicit(&fxi_gyro_clocks[4], memory_order_relaxed);
    if (!pair_available(ordinary, &progress, fps)) {
        (void)atomic_compare_exchange_strong(&fxi_gyro_anchor, &anchor, 0u);
        return;
    }
    /* Keep the H12 opening. Even the extension leaves >1.16 ms to
     * the next nominal frame. Never wait or move a deadline. */
    uint64_t first = rate * (fps == 200u ? 15u : 12u) / 10000u;
    uint64_t normal = rate * (fps == 200u ? 33u : 28u) / 10000u;
    uint64_t last = rate * (fps == 200u ? 375u : 300u) / 100000u;
    if (pair.used || busy_grant == anchor || (progress.session == last_notice.session &&
        progress.saved <= last_notice.saved + 1u)) last = normal;
    uint64_t elapsed = fw_ticks() - anchor;
    if (elapsed < first) {
        atomic_fetch_add_explicit(&fxi_gyro_clocks[11], 1u, memory_order_relaxed);
        return;
    }
    if (elapsed > last) {
        if (atomic_compare_exchange_strong(&fxi_gyro_anchor, &anchor, 0u))
            atomic_fetch_add_explicit(&fxi_gyro_clocks[15], 1u, memory_order_relaxed);
        return;
    }
    atomic_fetch_add_explicit(&fxi_gyro_clocks[14], 1u, memory_order_relaxed);
    if (!notice_ready()) {
        busy_grant = anchor;
        atomic_fetch_add_explicit(&fxi_gyro_clocks[12], 1u, memory_order_relaxed);
        return;
    }
    if (!stream_active() || fx_port_media_removed()) return;
    elapsed = fw_ticks() - anchor;
    if (elapsed > last ||
        !atomic_compare_exchange_strong(&fxi_gyro_anchor, &anchor, 0u)) return;
    /* Same event as the firmware wake path. Its queue owns command
     * arbitration, clocks, callbacks and publication. No per-frame VR
     * settings are rewritten. A wake is not counted as a response. */
    uint32_t status = 0;
    if (pair.used) atomic_fetch_add_explicit(&fxi_gyro_clocks[20], 1u, memory_order_relaxed);
    ++pair.used;
    last_notice = progress;
    uint32_t counter = elapsed > normal ? 17u : notice_counter(anchor);
    atomic_fetch_add_explicit(&fxi_gyro_clocks[counter],
                              1u, memory_order_relaxed);
    ((void (*)(uint32_t, uint32_t *))(uintptr_t)Z63_GYRO_NOTICE_FN)(2u, &status);
}
#endif

uint32_t fx_z63_gyro_worker_poll(uint32_t owner, uint32_t generation, void *wait)
{
    uint32_t park = 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire) ||
        owner != atomic_load(&fxi_gyro_owner) || generation != atomic_load(&fxi_gyro_generation)) return 0;
    uint64_t anchor = atomic_load_explicit(&fxi_gyro_anchor, memory_order_acquire);
    if (!anchor) {
        uint64_t until = atomic_load(&park_until);
        return wait && until && fw_ticks() < until && stream_active();
    }
    if (!fxi_gyro_take()) return 0;
    if (owner == atomic_load(&fxi_gyro_owner) && generation == atomic_load(&fxi_gyro_generation) &&
        atomic_load(&fxi_gyro_lease) && stream_active()) midframe_try(anchor, wait, &park);
    fxi_gyro_give();
#else
    (void)owner;
    (void)generation;
    (void)wait;
#endif
    return park;
}
