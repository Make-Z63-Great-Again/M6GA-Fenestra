/* Included by gyro_midframe.h on the native recording target only. */
#pragma once

/* This state belongs to the single service-lock holder. An ordinary
 * request is the only source of a new train of eligible time slots. */
static struct {
    uint64_t anchor, sent;
    uint32_t session, saved, slot, fps;
} family;

/* One notice per pair on average. Only the next pair can use an
 * unspent notice. It needs two fresh arrivals after its own first
 * notice, and the following frame must then stay ordinary-only. */
static struct {
    uint32_t first, session, fps, number, used, spare, rest;
} pair;

static int pair_available(uint32_t ordinary, const GyroProgress *p, uint32_t fps)
{
    if (pair.session != p->session || pair.fps != fps) {
        pair.first = ordinary;
        pair.session = p->session;
        pair.fps = fps;
        pair.used = pair.number = pair.spare = pair.rest = 0u;
    }
    uint32_t offset = ordinary - pair.first;
    uint32_t number = offset / 2u;
    if (number != pair.number) {
        int following = number == pair.number + 1u;
        pair.spare = following && !pair.used;
        pair.rest = following && pair.used == 2u;
        pair.number = number;
        pair.used = 0u;
    }
    if (pair.rest && !(offset & 1u)) return 0;
    if (!pair.used) return 1;
    return pair.used == 1u && pair.spare && (offset & 1u) &&
           last_notice.session == p->session && p->saved > last_notice.saved + 1u &&
           p->ticks > last_notice.ticks;
}

static uint32_t notice_counter(uint64_t anchor)
{
    if (atomic_exchange_explicit(&wake_grant, 0u, memory_order_acq_rel) != anchor) return 13u;
    return atomic_load(&ahead_grant) == anchor ? 19u : 18u;
}

static uint64_t family_step(uint64_t rate, uint32_t fps)
{
    return fps % 25u == 0u ? rate / 300u : rate * 1001u / 360000u;
}

/* Slow shutter can halve ordinary grant cadence at 50/60p. Confirm
 * one precise or two approximate doubled periods. Count grants too, so a worker
 * missing an ordinary grant cannot fake it. Service lock required. */
static uint32_t family_cadence(uint64_t anchor, uint64_t rate, uint32_t fps,
                               uint32_t session)
{
    static struct {
        uint64_t anchor;
        uint32_t session, fps, ordinary, streak;
    } cadence;
    if (!fps) return 0;
    uint32_t ordinary = atomic_load_explicit(&fxi_gyro_clocks[4], memory_order_relaxed);
    if (cadence.anchor != anchor || cadence.session != session || cadence.fps != fps) {
        uint64_t span = anchor - cadence.anchor;
        uint64_t slow = family_step(rate, fps) * 12u;
        if ((fps == 60u || fps == 50u) && session == cadence.session &&
            fps == cadence.fps && ordinary - cadence.ordinary == 1u &&
            span >= slow - slow / 10u && span <= slow + slow / 10u) {
            if (span >= slow - slow / 40u && span <= slow + slow / 40u)
                cadence.streak = 2u;
            else if (cadence.streak < 2u)
                ++cadence.streak;
        } else {
            cadence.streak = 0u;
        }
        cadence.anchor = anchor;
        cadence.session = session;
        cadence.fps = fps;
        cadence.ordinary = ordinary;
    }
    return cadence.streak == 2u ? fps / 2u : fps;
}

/* Register under the stream lock. At high speed pre-arm only for
 * the immediately following frame. A missing grant expires the wait.
 * At lower speeds, signals remain local to this ordinary request. */
static uint32_t register_packet_wait(uint64_t anchor, uint64_t rate, uint32_t fps,
                                     uint32_t session, int fresh, void *wait)
{
    int pal = fps % 25u == 0u;
    int ahead = fresh && fps >= 200u;
    uint64_t first = rate * (pal ? 15u : fps == 240u ? 12u : 13u) / 10000u;
    uint64_t last = rate * (pal ? 33u : 28u) / 10000u;
    if (fps < 200u) {
        uint64_t step = family_step(rate, fps);
        last = step * ((pal ? 300u : 360u) / fps) - first;
        if (family.anchor == anchor && family.session == session)
            first += family.sent - anchor;
    }
    if (fw_ticks() - anchor > (ahead ? rate / 200u : last)) return 0;
    packet_wait.anchor = anchor;
    packet_wait.first = first;
    packet_wait.last = last;
    packet_wait.until = ahead ? anchor + rate / 100u : 0u;
    packet_wait.lease = atomic_load(&fxi_gyro_lease);
    packet_wait.owner = atomic_load(&fxi_gyro_owner);
    packet_wait.generation = atomic_load(&fxi_gyro_generation);
    packet_wait.session = session;
    packet_wait.wait = wait;
    atomic_store(&park_until, packet_wait.until);
    return 1u;
}

/* Phase is always measured from the original request. Never loop over
 * past slots. A missed reply blocks the train until a fresh publication
 * or a new ordinary grant. No command or synthetic data in the producer. */
static void family_poll(uint64_t anchor, uint64_t rate, uint32_t fps, const GyroProgress *p)
{
    int pal = fps % 25u == 0u;
    uint64_t step = family_step(rate, fps);
    uint32_t slots = (pal ? 300u : 360u) / fps;
    uint64_t gap = rate * (pal ? 15u : 13u) / 10000u;
    uint64_t now = fw_ticks();
    uint64_t elapsed = now - anchor;
    uint64_t end = slots * step - gap;
    if (elapsed > end) {
        if (atomic_compare_exchange_strong(&fxi_gyro_anchor, &anchor, 0u))
            atomic_fetch_add_explicit(&fxi_gyro_clocks[15], 1u, memory_order_relaxed);
        return;
    }
    uint32_t slot = (uint32_t)((elapsed + step / 2u) / step);
    /* At 120p the first ordinary reply can precede slot one by
     * hundreds of microseconds. Start slot one slightly earlier to
     * leave time for the next reply. Keep the following slots fixed. */
    uint64_t opening = step / 2u - rate / 2500u;
    int early_first = fps == 120u && !slot && (family.anchor != anchor) &&
                      elapsed >= opening && elapsed >= gap;
    if (!slot && early_first) slot = 1u;
    /* A half-step can exceed the guard interval. Keep the final
     * slot available up to the deadline, without creating another. */
    int train = fps == 60u || fps == 30u || fps == 50u || fps == 25u;
    uint32_t rounded = early_first ? 0u : slot;
    if (train && slot == slots) --slot;
    if (slot >= slots) return;
    if (!slot || elapsed < gap) {
        atomic_fetch_add_explicit(&fxi_gyro_clocks[11], 1u, memory_order_relaxed);
        return;
    }
    /* A delayed first poll can land just beyond the nearest-slot
     * boundary. Preserve a margin before the next target. Recover
     * only when there is still time for a separate, fresh reply and
     * a later request. Never reopen a slot after the next target. */
    uint64_t margin = train ? step / 16u : step / 4u;
    uint32_t previous = family.anchor == anchor ? family.slot : 0u;
    int extended = slot == rounded && slot == previous + 2u && elapsed + margin < slot * step &&
                   end - elapsed >= gap + step / 8u;
    if (extended) --slot;
    if (family.anchor == anchor) {
        if (family.session != p->session || family.fps != fps || slot <= family.slot ||
            now - family.sent < gap) return;
        if (p->saved <= family.saved || p->ticks <= family.sent) {
            atomic_fetch_add_explicit(&fxi_gyro_clocks[16], 1u, memory_order_relaxed);
            return;
        }
    }
    atomic_fetch_add_explicit(&fxi_gyro_clocks[14], 1u, memory_order_relaxed);
    if (!notice_ready()) {
        atomic_fetch_add_explicit(&fxi_gyro_clocks[12], 1u, memory_order_relaxed);
        return;
    }
    if (!stream_active() || fx_port_media_removed()) return;
    now = fw_ticks();
    uint64_t phase = now - anchor;
    uint64_t current = (phase + step / 2u) / step;
    if (phase > end || (current != rounded && !(early_first && current == 1u))) return;
    if (extended && (now - anchor + margin >= rounded * step ||
                     end - (now - anchor) < gap + step / 8u)) return;
    uint64_t next = slot + 1u == slots ? 0u : anchor;
    if (!atomic_compare_exchange_strong(&fxi_gyro_anchor, &anchor, next)) return;
    family.anchor = anchor;
    family.sent = now;
    family.session = p->session;
    family.saved = p->saved;
    family.slot = slot;
    family.fps = fps;
    uint32_t status = 0;
    if (extended || early_first) atomic_fetch_add_explicit(&fxi_gyro_clocks[20], 1u, memory_order_relaxed);
    atomic_fetch_add_explicit(&fxi_gyro_clocks[notice_counter(anchor)], 1u, memory_order_relaxed);
    ((void (*)(uint32_t, uint32_t *))(uintptr_t)Z63_GYRO_NOTICE_FN)(2u, &status);
}
