/* camera.stabilizer.guide v1: the part that does not depend on the camera. See stabilizer_guide.h.
 *
 * Who runs what:
 *   the module's worker    requests; also moves a settings change on
 *   sg_tick()              moves a settings change on, also after the module is gone
 *   the stabiliser task    reports: events, painting, the keeper
 *   the display tasks      screen steps, layer switches
 * Nothing here waits in a firmware task: a lock that is taken means "at the next report". */
#include "stabilizer_guide.h"
#include "fenestra_memory.h"
#include "../card_boot_native.h"
#include <stdatomic.h>

#define CHIP_SETTINGS (SG_HOLD_CENTER | SG_SLOW_DRIFT | SG_STEADY_PIXEL_SHIFT)
enum { QUEUE = 256u, CHECK_MS = 300u, REFUSED_MS = 3000u, ANSWER_MS = 1500u, LATE_MS = 5000u, AFTER_COMMAND_MS = 60u,
       AFTER_EXPOSURE_MS = 300u, LONGEST_MS = 900000u, STOP_MS = 1500u, KEPT_MAGIC = 0x4b474753u };

SgCounts sg_counts;


enum { STEP_START = 0u, STEP_BLOCK, STEP_PIECES, STEP_END };
static struct {
    _Atomic uint32_t live, state;
    uint32_t settings, target, reason, stuck, have;     /* have: sg_cam_kept.block is the chip's own block */
    int32_t detail;
    uint32_t can;                               /* chip settings whose own values are known */
    uint32_t can_reason;
    uint32_t step, at, tries;
    uint8_t ours[SG_PIECES_MAX][SG_PIECE_MAX];
    /* what the hooks remember, also while the service is off */
    _Atomic uint32_t command_ms, busy_ms, commanded, dark, dark_exposure;
    uint32_t open;                              /* an exposure of unknown length has begun */
    _Atomic uint32_t abandoned;                 /* the module is gone: everything has to go back */
    uint32_t reports, exposures, exposure_kept;
    struct { uint32_t checks, held, lost, restored, failed, guards; } n;
} s;

static uint32_t now_ms(void) { return (uint32_t)(sg_cam_ticks() * 1000u / sg_cam_tick_rate()); }
static int passed(uint32_t now, uint32_t then) { return (int32_t)(now - then) >= 0; }
uint32_t sg_live(void) { return atomic_load_explicit(&s.live, memory_order_acquire); }
static uint32_t state(void) { return atomic_load_explicit(&s.state, memory_order_acquire); }

typedef _Atomic uint32_t Try;
static int try_lock(Try *l) { return !atomic_exchange_explicit(l, 1u, memory_order_acquire); }
static void unlock(Try *l) { atomic_store_explicit(l, 0u, memory_order_release); }

/* For a few instructions: no task switch on this core, the other cores wait. */
static Try guard;
static uint64_t enter(void)
{
    uint64_t was = 0u;
#if defined(__aarch64__)
    __asm__ volatile("mrs %0, daif; msr daifset, #3" : "=r"(was) : : "memory");
#endif
    while (!try_lock(&guard)) { }
    return was;
}
static void leave(uint64_t was)
{
    unlock(&guard);
#if defined(__aarch64__)
    __asm__ volatile("msr daif, %0" : : "r"(was) : "memory");
#else
    (void)was;
#endif
}

/* ---- events ---- */
static struct { uint32_t head, tail, lost, lost_all; SgEvent e[QUEUE]; } events;
static _Atomic uint64_t last_report;
static struct { uint64_t last, any; uint32_t shots, ended, kept, expect; } shot;   /* guarded like the queue */

static void put_locked(uint32_t kind, uint32_t flags, uint32_t exposure_us, const int16_t *motion, const int16_t *position, uint64_t now)
{
    if (events.tail - events.head == QUEUE) { ++events.head; ++events.lost; ++events.lost_all; }
    SgEvent *e = &events.e[events.tail % QUEUE];
    memset(e, 0, sizeof *e);
    e->ticks = now; e->kind = (uint16_t)kind; e->flags = (uint16_t)flags; e->exposure_us = exposure_us;
    for (uint32_t i = 0; i < 3u && motion; ++i) { e->motion[i] = motion[i]; e->position[i] = position[i]; }
    ++events.tail;
}
static uint32_t shift_flags(uint32_t live)
{
    return !sg_cam_pixel_shift() ? 0u : SG_F_PIXEL_SHIFT | (live & SG_STEADY_PIXEL_SHIFT ? (uint32_t)SG_F_STEADY : 0u);
}

/* ---- overlay ---- */
static SgOverlay wanted;                        /* guarded */
static Try painting;
static _Atomic uint32_t changed;                /* wanted is not on the screen yet */
static struct {                                 /* under `painting` */
    SgOverlay pen;                              /* the copy that is being painted */
    uint8_t *shown, *covered;                   /* the buffer the overlay is in; the buffer that shows a menu */
    uint16_t x, y, width, height;               /* where it is in `shown` */
    uint32_t draws, refused;
    uint64_t unit;
} paint;

static const SgBox *box_at(const SgOverlay *o, uint32_t x, uint32_t y)
{
    for (uint32_t i = o->count; i--;) {
        const SgBox *b = &o->box[i];
        if (x >= b->x && x - b->x < b->width && y >= b->y && y - b->y < b->height) return b;
    }
    return 0;
}
/* A menu or a full picture of the firmware's: most of 25 points are opaque where the overlay itself is clear. */
static int covered(const SgLayer *l, const SgOverlay *o)
{
    uint32_t seen = 0u, opaque = 0u;
    for (uint32_t i = 0; i < 25u; ++i) {
        const uint32_t x = (i % 5u * 2u + 1u) * o->width / 10u, y = (i / 5u * 2u + 1u) * o->height / 10u;
        const SgBox *b = box_at(o, x, y);
        if (b && b->alpha >= 0x80u) continue;
        ++seen;
        const uint32_t pair = x & ~1u;
        if (l->alpha[(o->y + y) * l->alpha_stride + o->x + x] >= 0x80u &&
            !sg_cam_mark(l->colour + (o->y + y) * l->colour_stride + (o->x + pair) * 2u, l->alpha + (o->y + y) * l->alpha_stride + o->x + pair)) ++opaque;
    }
    return !seen || opaque * 2u > seen;
}
/* The area as `o` wants it. Only bytes that differ are written, so a shown buffer does not flicker. */
static void draw(const SgLayer *l, const SgOverlay *o)
{
    for (uint32_t y = 0; y < o->height; ++y) {
        uint8_t *a = l->alpha + (o->y + y) * l->alpha_stride + o->x, *c = l->colour + (o->y + y) * l->colour_stride + o->x * 2u;
        uint32_t wrote = 0u;
        for (uint32_t x = 0; x < o->width; x += 2u) {
            const SgBox *left = box_at(o, x, y), *right = box_at(o, x + 1u, y);
            if (!left && !right && a[x] && sg_cam_mark(c + x * 2u, a + x)) continue;
            const SgBox *both = !left ? right : !right ? left : left > right ? left : right;
            uint8_t want[4] = {c[x * 2u], c[x * 2u + 1u], c[x * 2u + 2u], c[x * 2u + 3u]};
            if (left) want[0] = left->luma;
            if (right) want[1] = right->luma;
            if (both) { want[2] = both->u; want[3] = both->v; }
            for (uint32_t k = 0; k < 4u; ++k) if (c[x * 2u + k] != want[k]) { c[x * 2u + k] = want[k]; wrote = 1u; }
            const uint8_t a0 = left ? left->alpha : 0u, a1 = right ? right->alpha : 0u;
            if (a[x] != a0) { a[x] = a0; wrote = 1u; }
            if (a[x + 1u] != a1) { a[x + 1u] = a1; wrote = 1u; }
        }
        if (wrote) { sg_cam_flush(a, o->width); sg_cam_flush(c, o->width * 2u); }
    }
}
enum { NEW_BUFFER, SAME_BUFFER };
static void refresh(uint32_t what)
{
    if (!try_lock(&painting)) { atomic_store_explicit(&changed, 1u, memory_order_release); return; }
    const uint32_t fresh = atomic_exchange_explicit(&changed, 0u, memory_order_acq_rel);
    const uint64_t was = enter();
    paint.pen = wanted;
    leave(was);
    SgOverlay *o = &paint.pen;
    const int same_place = o->count && o->x == paint.x && o->y == paint.y && o->width == paint.width && o->height == paint.height;
    if (!same_place && paint.shown) {                       /* the old place first */
        static SgOverlay old;                               /* not on a firmware task's stack; never has a box */
        old.x = paint.x; old.y = paint.y; old.width = paint.width; old.height = paint.height;
        SgLayer l;
        if (what == SAME_BUFFER && sg_cam_layer(paint.unit, &old, &l) && l.colour == paint.shown) { draw(&l, &old); sg_cam_painted(); }
        paint.shown = 0;
    }
    SgLayer l;
    if (!o->count) goto out;
    if (!sg_cam_layer(paint.unit, o, &l)) {
        ++paint.refused;
        if (fresh) atomic_store_explicit(&changed, 1u, memory_order_release);
        goto out;
    }
    if (what == SAME_BUFFER && paint.covered == l.colour) goto out;             /* until the firmware has drawn it anew */
    if (what == SAME_BUFFER && paint.shown == l.colour && !fresh) goto out;
    if ((what == NEW_BUFFER || paint.shown != l.colour) && covered(&l, o)) {
        paint.covered = l.colour;
        if (paint.shown == l.colour) paint.shown = 0;
        goto out;
    }
    draw(&l, o);
    if (what == SAME_BUFFER) sg_cam_painted();
    paint.covered = 0;
    paint.shown = l.colour; paint.x = o->x; paint.y = o->y; paint.width = o->width; paint.height = o->height;
    ++paint.draws;
out:
    unlock(&painting);
}
static void no_overlay(void)
{
    const uint64_t was = enter();
    memset(&wanted, 0, sizeof wanted);
    leave(was);
    atomic_store_explicit(&changed, 1u, memory_order_release);
}

/* ---- the chip: one request at a time, under `chip` ---- */
static Try chip;
static struct {
    uint32_t phase, piece, waiting, late, asked_ms, sent_ms;   /* late: an answer is still due and nobody waits for it */
    _Atomic uint32_t answered, good;
    uint8_t buffer[SG_CHUNK];              /* the firmware writes here until it has answered */
} io;
static struct { uint32_t looking, repairing, failures, known, held, check_ms, held_ms, lost_ms; } keeper;
enum { WAIT = 0, MOVED = 1, ALL_DONE = 2 };     /* or -SG_WHY_... */

void sg_chip_answered(int good)
{
    atomic_store_explicit(&io.good, good ? 1u : 0u, memory_order_relaxed);
    atomic_store_explicit(&io.answered, 1u, memory_order_release);
}
/* no exposure is on its way, and none has ended within the last 300 ms */
static int quiet(uint32_t now)
{
    return (!atomic_load(&s.commanded) || passed(now, atomic_load(&s.busy_ms))) && !atomic_load(&s.dark_exposure);
}
/* Sends the request once it may go, then waits for its answer: WAIT, MOVED when answered well, or the reason. */
static int request(int write, uint32_t at, uint32_t bytes, const uint8_t *from, int hook)
{
    const uint32_t now = now_ms();
    if (io.waiting) {
        if (!atomic_load_explicit(&io.answered, memory_order_acquire)) {
            if (now - io.sent_ms < ANSWER_MS) return WAIT;
            io.waiting = 0u; io.late = 1u; io.asked_ms = 0u;
            return -(int)SG_WHY_SILENT;
        }
        io.waiting = io.asked_ms = 0u;
        return atomic_load_explicit(&io.good, memory_order_relaxed) ? MOVED : -(int)SG_WHY_SILENT;
    }
    if (io.late && (atomic_load_explicit(&io.answered, memory_order_acquire) || now - io.sent_ms > LATE_MS)) io.late = 0u;
    if (write && !quiet(now)) { io.asked_ms = 0u; return WAIT; }                /* as long as it takes */
    if (!io.asked_ms) io.asked_ms = now | 1u;
    const int may = !io.late && sg_cam_chip_ready() && (!atomic_load(&s.commanded) || now - atomic_load(&s.command_ms) >= AFTER_COMMAND_MS);
    if (may) {
        atomic_store_explicit(&io.answered, 0u, memory_order_release);
        io.sent_ms = now;
        if (write ? sg_cam_write(at, bytes, from, hook) : sg_cam_read(at, bytes, io.buffer, hook)) { io.waiting = 1u; return WAIT; }
    }
    if (hook || now - (io.asked_ms & ~1u) <= REFUSED_MS) return WAIT;           /* reports may pause for long: no limit there */
    io.asked_ms = 0u;
    return -(int)SG_WHY_SILENT;
}

static const uint8_t *piece_own(uint32_t p) { return sg_cam_kept.block + sg_camera.piece[p].at; }
/* every word is the chip's own or ours: also true for a write that stopped half way */
static int piece_known(uint32_t p, const uint8_t *now)
{
    const uint8_t *own = piece_own(p), *ours = s.ours[p];
    for (uint32_t i = 0; i < sg_camera.piece[p].bytes; i += 2u)
        if (memcmp(now + i, own + i, 2u) && memcmp(now + i, ours + i, 2u)) return 0;
    return 1;
}
enum { READ = 0u, LOOKED, WROTE, CHECKED };
/* Brings the pieces, one after another, to what `target` wants: read, compare, write, read back. */
static int pieces(uint32_t target, int hook)
{
    if (io.piece == sg_camera.piece_count || !s.have) return ALL_DONE;
    const uint32_t p = io.piece, bytes = sg_camera.piece[p].bytes, bit = 1u << p;
    const int mine = (target & sg_camera.piece[p].setting) != 0u;
    if (!mine && !(sg_cam_kept.touched & bit)) { ++io.piece; io.phase = READ; return MOVED; }
    const uint8_t *want = mine ? s.ours[p] : piece_own(p);
    const int e = request(io.phase == WROTE, sg_camera.piece[p].at, bytes, want, hook);
    if (e != MOVED) {
        if (io.phase == WROTE && io.waiting && mine) sg_cam_kept.touched |= bit;
        return e;
    }
    if (io.phase == WROTE) { io.phase = CHECKED; memset(io.buffer, 0xa5, bytes); return MOVED; }
    if (!memcmp(io.buffer, want, bytes)) {
        if (mine) sg_cam_kept.touched |= bit; else sg_cam_kept.touched &= ~bit;
        ++io.piece; io.phase = READ;
        return MOVED;
    }
    if (io.phase == CHECKED) return -(int)SG_WHY_WRITE;
    if (!piece_known(p, io.buffer)) return -(int)SG_WHY_UNKNOWN;
    io.phase = WROTE;
    return MOVED;
}
static void restart(void) { io.piece = 0u; io.phase = READ; io.asked_ms = 0u; }

/* ---- a change of settings: one step; 0 when there is nothing to do now ---- */
static void evaluate(void)
{
    s.can = CHIP_SETTINGS; s.can_reason = SG_FINE;
    for (uint32_t p = 0; p < sg_camera.piece_count; ++p) {
        const int e = sg_cam_ours(p, piece_own(p), s.ours[p]);
        if (e == SG_OWN_GOOD) continue;
        s.can &= sg_camera.piece[p].setting == SG_SLOW_DRIFT ? ~(uint32_t)SG_SLOW_DRIFT : ~(uint32_t)CHIP_SETTINGS;
        s.can_reason = e == SG_OWN_CHANGED ? SG_WHY_LEFTOVER : SG_WHY_UNKNOWN;
    }
}
static uint8_t reading[SG_BLOCK_MAX];
/* the whole block was read; 0: it is another chip's */
static int block_read(void)
{
    if (!sg_cam_block_known(reading)) return 0;
    if (sg_cam_kept.magic == KEPT_MAGIC && sg_cam_kept.touched) {         /* a cancelled power-off: is it our own work that we see? */
        evaluate();
        int known = 1;
        for (uint32_t p = 0; p < sg_camera.piece_count; ++p) known &= piece_known(p, reading + sg_camera.piece[p].at);
        if (known) return s.have = 1u, 1;
    }
    memcpy(sg_cam_kept.block, reading, sg_camera.block_bytes);
    sg_cam_kept.magic = KEPT_MAGIC; sg_cam_kept.touched = 0u;
    s.have = 1u;
    evaluate();
    return 1;
}
static void missing(uint32_t bits, uint32_t why, int32_t detail)
{
    s.target &= ~bits;
    s.reason = why; s.detail = detail;
}
static void finish(void)
{
    if (!s.target) {
        /* the overlay leaves the shown buffer, then nothing here acts any more */
        no_overlay();
        refresh(SAME_BUFFER);
        if (atomic_load(&changed)) return;                  /* somebody is painting: at the next step */
        atomic_store_explicit(&s.live, 0u, memory_order_release);
        sg_cam_steady(0);
        if (!s.stuck) sg_cam_accept(0);
    } else {
        if (!s.have) s.target &= ~(uint32_t)(SG_PARAMETERS | CHIP_SETTINGS);
        atomic_store_explicit(&s.live, s.target, memory_order_release);
        sg_cam_steady((s.target & SG_STEADY_PIXEL_SHIFT) != 0u);
    }
    if (!(s.target & (SG_PARAMETERS | SG_HOLD_CENTER)) && !sg_cam_kept.touched) s.have = sg_cam_kept.magic = 0u;
    if (s.stuck) s.reason = SG_WHY_RESTORE;
    const uint32_t now = now_ms();
    memset(&keeper, 0, sizeof keeper);
    keeper.known = keeper.held = 1u; keeper.check_ms = keeper.held_ms = now;
    atomic_store_explicit(&s.state, s.stuck ? SG_STUCK : s.target ? SG_ON : SG_OFF, memory_order_release);
}
static int change(void)
{
    int e;
    switch (s.step) {
    case STEP_START: {
        s.reason = SG_FINE; s.detail = 0; s.stuck = 0u; s.tries = 0u; s.at = 0u;
        if (s.target) {
            int32_t detail = 0;
            const uint32_t why = sg_cam_routes(&detail);
            if (why) missing(s.target, why, detail);
        }
        const uint32_t live = sg_live(), on = SG_ENABLE | SG_SCREEN_PIXEL_SHIFT | SG_SCREEN_EXPOSURE;
        if (!(s.target & SG_STEADY_PIXEL_SHIFT)) sg_cam_steady(0);
        if (s.target) sg_cam_accept(1);
        /* off: the chip first, the firmware's steps stay as they are until then */
        atomic_store_explicit(&s.live, s.target ? (live & s.target) | (s.target & on) : live & ~(uint32_t)SG_STEADY_PIXEL_SHIFT, memory_order_release);
        restart();
        s.step = (s.target & SG_PARAMETERS) && !s.have ? STEP_BLOCK : STEP_PIECES;
        return 1;
    }
    case STEP_BLOCK:
        e = request(0, s.at, SG_CHUNK, 0, 0);
        if (e == WAIT) return 0;
        if (e == MOVED) {
            memcpy(reading + s.at, io.buffer, SG_CHUNK);
            s.at += SG_CHUNK;
            if (s.at < sg_camera.block_bytes) return 1;
        }
        if (e != MOVED) missing(SG_PARAMETERS | CHIP_SETTINGS, (uint32_t)-e, (int32_t)s.at);
        else if (!block_read()) missing(SG_PARAMETERS | CHIP_SETTINGS, SG_WHY_UNKNOWN, -1);
        s.step = STEP_PIECES;
        return 1;
    case STEP_PIECES: {
        const uint32_t cannot = s.have ? s.target & CHIP_SETTINGS & ~s.can : 0u;
        if (cannot) { missing(cannot, s.can_reason, -2); restart(); }
        e = pieces(s.target, 0);
        if (e == WAIT) return 0;
        if (e == MOVED) return 1;
        if (e == ALL_DONE) { s.step = STEP_END; return 1; }
        const uint32_t p = io.piece, set = sg_camera.piece[p].setting;
        if (s.target & set) {                               /* without it, and what was written goes back */
            missing(set == SG_SLOW_DRIFT ? (uint32_t)SG_SLOW_DRIFT : (uint32_t)CHIP_SETTINGS, (uint32_t)-e, (int32_t)p + 1);
            restart();
        } else if (++s.tries < 3u) { io.phase = READ; io.asked_ms = 0u; }
        else {
            s.stuck = 1u; s.tries = 0u; s.detail = (int32_t)p + 1;
            io.piece = -e == (int)SG_WHY_SILENT ? sg_camera.piece_count : p + 1u; io.phase = READ; io.asked_ms = 0u;
        }
        return 1;
    }
    default:
        finish();
        return 0;
    }
}
/* under `chip`: what was going on ends, its answer is waited for before the next request */
static void begin(uint32_t settings)
{
    if (io.waiting) { io.late = 1u; io.waiting = 0u; }
    keeper.repairing = keeper.looking = 0u;
    s.settings = s.target = settings;
    s.step = STEP_START;
    atomic_store_explicit(&s.state, SG_CHANGING, memory_order_release);
}
static void work(void)
{
    if ((state() != SG_CHANGING && !atomic_load(&s.abandoned)) || !try_lock(&chip)) return;
    if (atomic_exchange(&s.abandoned, 0u) && state() != SG_OFF) begin(0u);
    for (uint32_t i = 0; i < 32u && state() == SG_CHANGING && change(); ++i) { }
    unlock(&chip);
}
void sg_tick(void) { work(); }

/* ---- the keeper: the chip loads its own values again whenever it has been off ---- */
static void keeper_failed(uint32_t why)
{
    const uint32_t now = now_ms();
    ++s.n.failed; ++keeper.failures;
    keeper.repairing = keeper.looking = keeper.known = keeper.held = 0u; keeper.check_ms = now;
    if (keeper.failures < 3u) return;
    /* given up: tell what is no longer in effect. The next CONFIGURE starts anew. */
    s.reason = why;
    sg_cam_steady(0);
    atomic_fetch_and_explicit(&s.live, ~(uint32_t)CHIP_SETTINGS, memory_order_acq_rel);
}
static void keep(void)
{
    if (state() != SG_ON || !(sg_live() & SG_HOLD_CENTER) || !try_lock(&chip)) return;
    if (state() != SG_ON) { unlock(&chip); return; }
    const uint32_t now = now_ms();
    if (keeper.repairing) {
        for (uint32_t i = 0; i < 16u; ++i) {
            const int e = pieces(s.target, 1);
            if (e == WAIT) break;
            if (e == MOVED) continue;
            if (e == ALL_DONE) {
                ++s.n.restored;
                keeper.repairing = keeper.failures = 0u; keeper.known = keeper.held = 1u; keeper.held_ms = keeper.check_ms = now;
            } else keeper_failed((uint32_t)-e);
            break;
        }
    } else if (keeper.looking || now - keeper.check_ms >= CHECK_MS) {
        keeper.looking = 1u;
        const int e = request(0, sg_camera.piece[0].at, sg_camera.piece[0].bytes, 0, 1);
        if (e == WAIT) { unlock(&chip); return; }
        keeper.looking = 0u; keeper.check_ms = now;
        ++s.n.checks;
        if (e != MOVED) keeper_failed((uint32_t)-e);
        else if (!memcmp(io.buffer, s.ours[0], sg_camera.piece[0].bytes)) { ++s.n.held; keeper.known = keeper.held = 1u; keeper.failures = 0u; keeper.held_ms = now; }
        else if (!piece_known(0u, io.buffer)) keeper_failed(SG_WHY_UNKNOWN);
        else {
            if (keeper.held) { ++s.n.lost; keeper.lost_ms = now; }
            keeper.known = 1u; keeper.held = 0u;
            keeper.repairing = 1u;
            restart();
        }
    }
    unlock(&chip);
}
/* A single exposure while the chip is known to have its own values, or nobody has looked for 1.5 s: our values go
 * into the queue just ahead of the exposure command. */
static void write_ahead(uint32_t now)
{
    if (state() != SG_ON || !(sg_live() & SG_HOLD_CENTER) || !keeper.known) return;
    if ((atomic_load(&s.commanded) && now - atomic_load(&s.command_ms) < 1500u) || !quiet(now) || !sg_cam_chip_ready()) return;
    if (keeper.held ? now - keeper.check_ms <= 1500u || now - keeper.held_ms >= 600000u : now - keeper.lost_ms >= 10000u) return;
    ++s.n.guards;
    for (uint32_t p = 0; p < sg_camera.piece_count; ++p)
        if ((s.target & sg_camera.piece[p].setting) && !sg_cam_write_ahead(p, s.ours[p])) break;
}

/* ---- from the firmware's tasks ---- */
void sg_exposure(uint32_t exposure_us)
{
    const uint64_t now = sg_cam_ticks(), rate = sg_cam_tick_rate();
    const uint32_t ms = now_ms(), live = sg_live();
    write_ahead(ms);
    uint32_t length = exposure_us / 1000u;
    if (!exposure_us || length > LONGEST_MS) {               /* bulb: until its second command, or the picture is back */
        s.open = !s.open;
        length = s.open ? LONGEST_MS : 0u;
    } else s.open = 0u;
    atomic_store(&s.command_ms, ms);
    atomic_store(&s.busy_ms, ms + length + AFTER_EXPOSURE_MS);
    atomic_store(&s.commanded, 1u);
    const uint32_t flags = shift_flags(live);
    const uint64_t was = enter();
    shot.any = now; shot.expect = 1u;
    if (shot.shots == 1u && atomic_load(&s.dark) && !shot.ended && now - shot.last > rate * 3u / 10u) shot.ended = 1u;    /* the end of one long exposure */
    else {
        if (!shot.shots || now - shot.last > rate || shot.ended) shot.shots = shot.ended = shot.kept = 0u;
        shot.last = now; ++shot.shots;
    }
    if (live & SG_ENABLE) { ++s.exposures; put_locked(SG_EV_EXPOSURE, flags, exposure_us, 0, 0, now); }
    leave(was);
}
void sg_report(const int16_t motion[3], const int16_t position[3])
{
    const uint32_t live = sg_live();
    if (!(live & SG_ENABLE)) return;
    const uint64_t now = sg_cam_ticks();
    const uint32_t flags = shift_flags(live);
    const uint64_t was = enter();
    const uint32_t count = ++s.reports;
    if (shot.expect || atomic_load(&s.dark) || (shot.any && now - shot.any <= sg_cam_tick_rate())) put_locked(SG_EV_REPORT, flags, 0u, motion, position, now);
    shot.expect = 0u;
    leave(was);
    atomic_store(&last_report, now);
    keep();
    if (atomic_load_explicit(&changed, memory_order_acquire) || !(count & 15u)) refresh(SAME_BUFFER);
}
int sg_blank(void)
{
    const uint32_t live = sg_live();
    const uint64_t now = sg_cam_ticks(), was = enter();
    const int exposing = shot.shots && now - shot.last <= sg_cam_tick_rate(), keep_on = exposing && (live & SG_SCREEN_EXPOSURE);
    atomic_store(&s.dark, 1u);
    if (exposing) atomic_store(&s.dark_exposure, 1u);
    if (keep_on) { shot.kept = 1u; ++s.exposure_kept; }
    if (live & SG_ENABLE) put_locked(SG_EV_BLANK, keep_on ? (uint32_t)SG_F_KEPT : 0u, 0u, 0, 0, now);
    leave(was);
    return keep_on;
}
void sg_show(void)
{
    const uint32_t live = sg_live(), end = now_ms() + AFTER_EXPOSURE_MS;
    const uint64_t now = sg_cam_ticks(), was = enter();
    if (atomic_load(&s.dark_exposure)) { atomic_store(&s.busy_ms, end); s.open = 0u; }       /* the exposure is over */
    atomic_store(&s.dark, 0u); atomic_store(&s.dark_exposure, 0u);
    if (live & SG_ENABLE) put_locked(SG_EV_SHOW, 0u, 0u, 0, 0, now);
    leave(was);
}
int sg_keep_planes(void)
{
    const uint64_t now = sg_cam_ticks(), was = enter();
    const int yes = (sg_live() & SG_SCREEN_EXPOSURE) && shot.kept && shot.shots && now - shot.last <= sg_cam_tick_rate();
    leave(was);
    return yes;
}
void sg_layer_switch(uint64_t unit)
{
    if (!(sg_live() & SG_ENABLE)) return;
    paint.unit = unit;
    const uint64_t last = atomic_load(&last_report);
    if (last && sg_cam_ticks() - last <= sg_cam_tick_rate() / 2u) refresh(NEW_BUFFER);       /* else a menu or playback */
}

/* ---- the module's requests ---- */
static FxResult configure(const FxServiceRequest *q)
{
    SgConfigure c;
    if (q->bytes != sizeof c) return FX_ARGUMENT;
    memcpy(&c, q->data, sizeof c);
    const uint32_t w = c.settings;
    if (c.reserved || (w & ~(uint32_t)SG_SETTINGS) || (w && !(w & SG_ENABLE))) return FX_ARGUMENT;
    if ((w & (SG_SLOW_DRIFT | SG_STEADY_PIXEL_SHIFT)) && !(w & SG_HOLD_CENTER)) return FX_ARGUMENT;
    if (state() == SG_CHANGING || atomic_load(&s.abandoned) || !try_lock(&chip)) return FX_BUSY;
    if (state() == SG_CHANGING || atomic_load(&s.abandoned)) { unlock(&chip); return FX_BUSY; }
    if ((w & SG_HOLD_CENTER) && !s.have) { unlock(&chip); return FX_STATE; }
    if ((w & SG_ENABLE) && !(sg_live() & SG_ENABLE)) {
        const uint64_t was = enter();
        events.head = events.tail = events.lost = events.lost_all = 0u;
        s.reports = s.exposures = s.exposure_kept = 0u;
        leave(was);
        memset(&s.n, 0, sizeof s.n); memset(&sg_counts, 0, sizeof sg_counts);
        paint.draws = paint.refused = 0u;
        atomic_store(&changed, 1u);
    }
    begin(w);
    unlock(&chip);
    return FX_OK;
}
static FxResult status(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes) return FX_ARGUMENT;
    const uint32_t live = sg_live(), now = state();
    SgStatus t = {.state = now, .settings = s.settings,
        .active = live ? (live & ~(uint32_t)SG_PARAMETERS) | (s.have ? (uint32_t)SG_PARAMETERS : 0u) : 0u,
        .reason = s.reason, .detail = s.detail, .tick_hz = (uint32_t)sg_cam_tick_rate(),
        .layer_width = sg_camera.layer_width, .layer_height = sg_camera.layer_height, .parameter_bytes = sg_camera.block_bytes,
        .exposures = s.exposures, .reports = s.reports, .events_lost = events.lost_all,
        .sport_as_normal = sg_counts.sport_as_normal, .shift_as_normal = sg_counts.shift_as_normal,
        .shift_screen_kept = sg_counts.shift_screen_kept, .exposure_screen_kept = s.exposure_kept,
        .draws = paint.draws, .draws_refused = paint.refused,
        .keeper_checks = s.n.checks, .keeper_held = s.n.held, .keeper_lost = s.n.lost,
        .keeper_restored = s.n.restored, .keeper_failed = s.n.failed, .keeper_guards = s.n.guards};
    memcpy(a->data, &t, sizeof t);
    a->bytes = sizeof t;
    return FX_OK;
}
static FxResult next(const FxServiceRequest *q, FxServiceReply *a)
{
    SgNext n;
    if (q->bytes != sizeof n) return FX_ARGUMENT;
    memcpy(&n, q->data, sizeof n);
    if (n.reserved || n.wait_ms > SG_WAIT_MAX) return FX_ARGUMENT;
    if (!(sg_live() & SG_ENABLE)) return FX_STATE;
    const uint64_t began = fx_card_boot_clock_ms(0);
    SgEvents *out = (SgEvents *)(void *)a->data;
    _Static_assert(sizeof a->data >= sizeof *out, "a full reply fits");
    memset(out, 0, sizeof *out);
    for (;;) {
        const uint64_t was = enter();
        const uint32_t there = events.tail - events.head;
        out->count = there < SG_EVENTS_MAX ? there : SG_EVENTS_MAX;
        for (uint32_t i = 0; i < out->count; ++i) out->event[i] = events.e[events.head++ % QUEUE];
        if (there) { out->lost = events.lost; events.lost = 0u; }
        leave(was);
        if (there || fx_card_boot_clock_ms(0) - began >= n.wait_ms || fx_card_boot_wait_ms(0, 1u) != FX_OK) break;
        work();
    }
    a->bytes = sizeof *out;
    return FX_OK;
}
static FxResult overlay(const FxServiceRequest *q)
{
    SgOverlay o;
    if (q->bytes != sizeof o) return FX_ARGUMENT;
    memcpy(&o, q->data, sizeof o);
    if (o.reserved || o.count > SG_BOXES_MAX) return FX_ARGUMENT;
    if (o.count) {
        if ((o.x & 1u) || (o.width & 1u) || !o.width || !o.height || o.width > 256u || o.height > 256u ||
            (uint32_t)o.x + o.width > sg_camera.layer_width || (uint32_t)o.y + o.height > sg_camera.layer_height) return FX_BOUNDS;
        for (uint32_t i = 0; i < o.count; ++i) {
            const SgBox *b = &o.box[i];
            if (!b->width || !b->height || (uint32_t)b->x + b->width > o.width || (uint32_t)b->y + b->height > o.height) return FX_BOUNDS;
        }
    }
    const uint64_t was = enter();
    wanted = o;
    leave(was);
    atomic_store_explicit(&changed, 1u, memory_order_release);
    return FX_OK;
}
static FxResult read_area(const FxServiceRequest *q, FxServiceReply *a)
{
    SgRead r;
    if (q->bytes != sizeof r) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof r);
    if (r.reserved || r.area > SG_AREA_RECORDER || !r.bytes || r.bytes > SG_READ_MAX) return FX_ARGUMENT;
    if (r.area != SG_AREA_PARAMETERS || !s.have) return FX_CAPABILITY;          /* no recorder: it is optional */
    if (r.offset > sg_camera.block_bytes || r.bytes > sg_camera.block_bytes - r.offset) return FX_BOUNDS;
    memcpy(a->data, sg_cam_kept.block + r.offset, r.bytes);
    a->bytes = r.bytes;
    a->value[0] = sg_camera.block_bytes;
    return FX_OK;
}
FxResult sg_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    work();
    switch (op) {
    case SG_STATUS: return status(q, a);
    case SG_CONFIGURE: return configure(q);
    case SG_NEXT: return next(q, a);
    case SG_OVERLAY: return overlay(q);
    case SG_READ: return read_area(q, a);
    default: return FX_ARGUMENT;
    }
}
/* As CONFIGURE 0. What is not done after a moment (an exposure is running) the settings task finishes; until then
 * a new user's CONFIGURE gets FX_BUSY. */
void sg_stop(void)
{
    const uint64_t began = fx_card_boot_clock_ms(0);
    no_overlay();
    atomic_store(&s.abandoned, 1u);
    do {
        work();
        if (!atomic_load(&s.abandoned) && state() != SG_CHANGING) return;
    } while (fx_card_boot_clock_ms(0) - began < STOP_MS && fx_card_boot_wait_ms(0, 1u) == FX_OK);
}
