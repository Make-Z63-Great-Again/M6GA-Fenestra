/* Nothing here needs a lock that the photo task and a module's worker would both hold: they meet in the atomic `phase`
 * of a seat. */
#include "photo_finish.h"
#include "fenestra_memory.h"
#include "fenestra_resources.h"
#include <stdatomic.h>

enum { SEATS = 8u, SHOTS = 16u, HANDLED = 8u,
       SHOT_LIFE_MS = 60000u,                  /* development to the last step; an older mark is of another photo */
       TWICE_LIFE_MS = 5000u,                  /* from one last step of a photo to the other */
       STREAK_MS = 10000u, STREAK_GAP_MS = 500u, /* photos that wait behind each other: no longer than this in all */
       COPY_WAIT_MS = 1000u };                 /* a copy takes a few ms; longer: its task is gone */

/* FREE: not registered. OFFERED and TAKEN are ended by the photo task (time over), the module (DONE, UNREGISTER) or
 * its removal; whoever changes the word first decides. */
enum { FREE, READY, OFFERED, TAKEN, FINISHED };
typedef struct {
    _Atomic uint64_t token;
    _Atomic(FxPlatformOwner *) owner;
    _Atomic uint32_t writing, stopping, offered_ms;
    _Atomic uint32_t phase, copying, report;   /* report: number of a refused picture not told yet, 0 none */
    _Atomic uint32_t order, limit, age, lease, changed;
    FxPhotoPicture picture, refused;
} Seat;
static Seat seats[SEATS];
static _Atomic uint32_t picture_lock, ages, leases, sequence, reports;
/* the picture the photo task waits with (picture_lock held) */
static struct { uint8_t *y, *c; uint32_t y_stride, c_stride, width, height, written; } now;
static struct { uint64_t photo, memory; uint32_t at_ms; } handled[HANDLED];
static uint32_t handled_next;
static uint32_t held_ms, held_until;                     /* how long the photo task was held without a pause, and until when */
/* the last developed shots, and which were developed as log */
static struct { _Atomic uint64_t photo; _Atomic uint32_t log, stamp, at_ms; } shots[SHOTS];
static _Atomic uint32_t shot_stamp, log_on;

static uint32_t clock_ms(void) { return fx_photo_ms(); }
static int nap(void) { return fx_photo_wait(); }

/* ---- the module's side ---- */
static Seat *seat_of(uint64_t token)
{
    for (uint32_t i = 0u; i < SEATS; ++i) if (atomic_load(&seats[i].token) == token) return &seats[i];
    return 0;
}
static FxResult sit(FxPlatformOwner *owner, uint64_t token)
{
    if (seat_of(token)) return FX_OK;
    for (uint32_t i = 0u; i < SEATS; ++i) {
        uint64_t none = 0u;
        if (atomic_load(&seats[i].copying) || !atomic_compare_exchange_strong(&seats[i].token, &none, token)) continue;
        atomic_store(&seats[i].stopping, 0u);
        atomic_store(&seats[i].owner, owner);
        atomic_store(&seats[i].report, 0u);
        return FX_OK;
    }
    return FX_BUDGET;
}
static void leave(uint64_t token)
{
    Seat *s = seat_of(token);
    if (!s) return;
    atomic_store(&s->phase, FREE);
    atomic_store(&s->owner, 0);
    atomic_store(&s->token, 0u);
}

/* The same worker checks STOP between calls. Only finish an already modified lease. */
int fx_photo_defer_stop(FxPlatformOwner *owner)
{
    if (!owner) return 0;
    int pending = 0;
    for (uint32_t i = 0u; i < SEATS; ++i) {
        Seat *s = &seats[i];
        if (atomic_load(&s->owner) != owner) continue;
        atomic_store(&s->stopping, 1u);
        if (atomic_load(&s->phase) != TAKEN || !atomic_load(&s->writing)) continue;
        if (clock_ms() - atomic_load(&s->offered_ms) < atomic_load(&s->limit)) pending = 1;
        else atomic_store(&s->writing, 0u);
    }
    return pending;
}

static FxResult enlist(Seat *s, const FxServiceRequest *q, FxServiceReply *a)
{
    FxPhotoRegister r;
    if (q->bytes != sizeof r) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof r);
    if (r.reserved[0] || r.reserved[1]) return FX_ARGUMENT;
    if (fx_photo_finish_place()) { atomic_store(&s->phase, FREE); return FX_STALE; }
    const uint32_t limit = r.limit_ms < FX_PHOTO_LIMIT_MIN_MS ? FX_PHOTO_LIMIT_MIN_MS :
                           r.limit_ms > FX_PHOTO_LIMIT_MAX_MS ? FX_PHOTO_LIMIT_MAX_MS : r.limit_ms;
    uint32_t phase = atomic_load(&s->phase);
    if (phase != FREE && phase != READY) return FX_BUSY;
    atomic_store(&s->order, r.order);
    atomic_store(&s->limit, limit);
    if (phase == FREE) {
        atomic_store(&s->report, 0u);
        atomic_store(&s->age, atomic_fetch_add(&ages, 1u) + 1u);
        atomic_store(&s->phase, READY);
    }
    a->value[0] = limit;
    return FX_OK;
}

static FxResult hand_over(Seat *s, FxServiceReply *a)
{
    uint32_t phase = atomic_load(&s->phase);
    if (phase == FREE) return FX_STATE;
    if (phase == OFFERED && atomic_compare_exchange_strong(&s->phase, &phase, TAKEN)) phase = TAKEN;
    if (phase == TAKEN) {
        const uint32_t lease = atomic_load(&s->lease);
        memcpy(a->data, &s->picture, sizeof s->picture);
        a->bytes = (uint32_t)sizeof s->picture;
        return atomic_load(&s->phase) == TAKEN && atomic_load(&s->lease) == lease ? FX_OK : FX_STATE;
    }
    if (phase == FREE) return FX_STATE;
    uint32_t report = atomic_load(&s->report);
    if (!report) return FX_EMPTY;
    memcpy(a->data, &s->refused, sizeof s->refused);
    if (!atomic_compare_exchange_strong(&s->report, &report, 0u)) return FX_EMPTY;   /* a newer one is being written */
    a->bytes = (uint32_t)sizeof s->refused;
    return FX_OK;
}

static FxResult copy_rows(Seat *s, FxPlatformOwner *owner, const FxPhotoRows *r, int to_picture)
{
    if (atomic_load(&s->phase) != TAKEN || atomic_load(&s->lease) != r->lease) return FX_STALE;
    const uint32_t w = now.width;
    if (r->stride < w) return FX_ARGUMENT;
    if (r->first >= now.height || (uint64_t)r->first + (uint64_t)(r->rows - 1u) * r->every >= now.height) return FX_BOUNDS;
    const uint64_t bytes = (uint64_t)(r->rows - 1u) * r->stride + w;
    if (bytes > UINT32_MAX) return FX_BOUNDS;
    const uint64_t plane[2] = {r->y, r->c};
    for (uint32_t p = 0u; p < 2u; ++p)
        if (plane[p] && fx_platform_module_range(owner, plane[p], (uint32_t)bytes, !to_picture) != FX_OK) return FX_BOUNDS;
    if (to_picture) {
        if (atomic_load(&s->stopping) && !atomic_load(&s->writing)) return FX_INTERRUPTED;
        atomic_store(&s->writing, 1u);
        now.written = 1u;
    }
    for (uint32_t p = 0u; p < 2u; ++p) {
        if (!plane[p]) continue;
        const uint64_t step = p ? now.c_stride : now.y_stride;
        uint8_t *at = (p ? now.c : now.y) + r->first * step, *mine = (uint8_t *)(uintptr_t)plane[p];
        for (uint32_t i = 0u; i < r->rows; ++i, at += r->every * step, mine += r->stride)
            if (to_picture) memcpy(at, mine, w); else memcpy(mine, at, w);
    }
    return FX_OK;
}
static FxResult rows(Seat *s, FxPlatformOwner *owner, const FxServiceRequest *q, int to_picture)
{
    FxPhotoRows r;
    if (q->bytes != sizeof r) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof r);
    if (r.reserved || !r.rows || r.rows > FX_PHOTO_ROWS_MAX || !r.every || (!r.y && !r.c)) return FX_ARGUMENT;
    if (atomic_exchange(&s->copying, 1u)) return FX_BUSY;      /* seen by the photo task before it lets the picture go */
    const FxResult e = copy_rows(s, owner, &r, to_picture);
    atomic_store(&s->copying, 0u);
    return e;
}

FxResult fx_photo_finish(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_RESOURCE_ATTACH) return sit(owner, token);
    if (op != FX_RESOURCE_CALL) { leave(token); return FX_OK; }
    Seat *s = seat_of(token);
    if (!s) return FX_STALE;
    const uint32_t what = (uint32_t)q->arg[2];
    if (what == FX_PHOTO_REGISTER) return enlist(s, q, a);
    if (what == FX_PHOTO_READ || what == FX_PHOTO_WRITE) return rows(s, owner, q, what == FX_PHOTO_WRITE);
    if (what == FX_PHOTO_DONE) {
        FxPhotoDone d;
        if (q->bytes != sizeof d) return FX_ARGUMENT;
        memcpy(&d, q->data, sizeof d);
        if (d.changed > 1u) return FX_ARGUMENT;
        uint32_t taken = TAKEN;
        if (atomic_load(&s->phase) != TAKEN || atomic_load(&s->lease) != d.lease) return FX_STALE;
        atomic_store(&s->changed, d.changed);
        return atomic_compare_exchange_strong(&s->phase, &taken, FINISHED) ? FX_OK : FX_STALE;
    }
    if (q->bytes || (what != FX_PHOTO_UNREGISTER && what != FX_PHOTO_TAKE)) return FX_ARGUMENT;
    if (what == FX_PHOTO_TAKE) return hand_over(s, a);
    atomic_store(&s->phase, FREE);
    return FX_OK;
}

/* ---- the camera's photo tasks ---- */
/* how long the pictures of all registered modules may take, for a photo that waits behind another */
static uint32_t longest_ms(void)
{
    uint32_t sum = 1000u;
    for (uint32_t i = 0u; i < SEATS; ++i)
        if (atomic_load(&seats[i].phase) != FREE) sum += atomic_load(&seats[i].limit) + COPY_WAIT_MS;
    return sum;
}
static int alone(void)
{
    const uint32_t from = clock_ms();
    for (;;) {
        uint32_t idle = 0u;
        if (atomic_compare_exchange_strong(&picture_lock, &idle, 1u)) return 1;
        if (clock_ms() - from >= longest_ms() || !nap()) return 0;
    }
}

int fx_photo_developed(uint64_t photo, int can)
{
    const uint32_t log = can && atomic_load(&log_on);
    /* the entry of this photo, else the oldest of all */
    uint32_t at = 0u, oldest = UINT32_MAX;
    const uint32_t stamp = atomic_fetch_add(&shot_stamp, 1u) + 1u;
    for (uint32_t i = 0u; i < SHOTS; ++i) {
        if (atomic_load(&shots[i].photo) == photo) { at = i; break; }
        const uint32_t age = atomic_load(&shots[i].stamp);
        if (age < oldest) { oldest = age; at = i; }
    }
    atomic_store(&shots[at].stamp, stamp);
    atomic_store(&shots[at].log, log);
    atomic_store(&shots[at].at_ms, clock_ms());
    atomic_store(&shots[at].photo, photo);
    return (int)log;
}
static int developed_as_log(uint64_t photo)
{
    for (uint32_t i = 0u; photo && i < SHOTS; ++i)
        if (atomic_load(&shots[i].photo) == photo)
            return atomic_load(&shots[i].log) && clock_ms() - atomic_load(&shots[i].at_ms) < SHOT_LIFE_MS;
    return 0;
}

static void flush(void)
{
    fx_photo_sync(now.y, (uint64_t)now.y_stride * (now.height - 1u) + now.width);
    fx_photo_sync(now.c, (uint64_t)now.c_stride * (now.height - 1u) + now.width);
}

/* waits until the module is done with the picture; 1: it says it changed it */
static uint32_t turn(Seat *s, const FxPhotoPicture *p)
{
    uint32_t phase = READY, changed = 0u;
    if (atomic_load(&s->phase) != READY) return 0u;
    atomic_store(&s->writing, 0u);
    if (atomic_load(&s->stopping)) return 0u;
    s->picture = *p;
    do s->picture.lease = atomic_fetch_add(&leases, 1u) + 1u; while (!s->picture.lease);
    atomic_store(&s->changed, 0u);
    atomic_store(&s->report, 0u);
    atomic_store(&s->lease, s->picture.lease);
    const uint32_t from = clock_ms(), limit = atomic_load(&s->limit);
    atomic_store(&s->offered_ms, from);
    if (!atomic_compare_exchange_strong(&s->phase, &phase, OFFERED)) return 0u;
    for (;;) {
        phase = atomic_load(&s->phase);
        if (phase == FINISHED) {
            changed = atomic_load(&s->changed);
            (void)atomic_compare_exchange_strong(&s->phase, &phase, READY);
            break;
        }
        if (phase != OFFERED && phase != TAKEN) break;                       /* it went away */
        if (clock_ms() - from >= (phase == OFFERED ? FX_PHOTO_TAKE_MS : limit) || !nap()) {
            if (atomic_compare_exchange_strong(&s->phase, &phase, FREE)) break;
        }
    }
    /* no copy starts any more; let a running one end */
    const uint32_t over = clock_ms();
    while (atomic_load(&s->copying) && clock_ms() - over < COPY_WAIT_MS && nap()) {}
    return changed;
}

int fx_photo_finish_wanted(void)
{
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < SEATS; ++i) any |= atomic_load(&seats[i].phase);
    return any != 0u;
}

void fx_photo_finished(const FxPhotoFound *f)
{
    FxPhotoPicture p = f->picture;
    if (developed_as_log(f->photo)) p.flags |= FX_PHOTO_LOG;
    if (!alone()) { atomic_fetch_add(&sequence, 1u); return; }               /* it goes on as the camera made it */
    int twice = 0;
    for (uint32_t i = 0u; i < HANDLED; ++i) {
        if (!f->photo || handled[i].photo != f->photo || handled[i].memory != f->memory) continue;
        if (f->pass == FX_PHOTO_AGAIN && clock_ms() - handled[i].at_ms < TWICE_LIFE_MS) twice = 1;
        handled[i].photo = 0u;
    }
    /* A series piles up behind a module that needs seconds for one photo: the camera then seems to hang, and what
     * still waits is lost when it is switched off. */
    if (clock_ms() - held_until >= STREAK_GAP_MS) held_ms = 0u;
    if (!p.refused && (f->burst || held_ms >= STREAK_MS)) p.refused = FX_PHOTO_BURST;
    if (!twice) {
        const uint32_t from = clock_ms();
        p.sequence = atomic_fetch_add(&sequence, 1u) + 1u;
        now.y = f->y; now.c = f->c; now.y_stride = f->y_stride; now.c_stride = f->c_stride;
        now.width = p.width; now.height = p.height; now.written = 0u;
        if (!p.refused) flush();                                             /* the hardware wrote it */
        /* by order, equal orders by age; each seat at most once */
        for (uint32_t done = 0u;;) {
            Seat *best = 0;
            for (uint32_t i = 0u; i < SEATS; ++i) {
                Seat *s = &seats[i];
                if ((done >> i & 1u) || atomic_load(&s->phase) != READY) continue;
                const uint32_t o = atomic_load(&s->order), b = best ? atomic_load(&best->order) : 0u;
                if (!best || o < b || (o == b && (int32_t)(atomic_load(&s->age) - atomic_load(&best->age)) < 0)) best = s;
            }
            if (!best) break;
            done |= 1u << (best - seats);
            if (p.refused) {
                uint32_t number;
                do number = atomic_fetch_add(&reports, 1u) + 1u; while (!number);
                atomic_store(&best->report, 0u);
                best->refused = p;
                atomic_store(&best->report, number);
            } else if (turn(best, &p)) p.flags |= FX_PHOTO_CHANGED;
        }
        if (!p.refused) {
            held_until = clock_ms(); held_ms += held_until - from;
            if (now.written) flush();                                        /* the hardware reads it next */
            if (f->pass == FX_PHOTO_FIRST) {
                const uint32_t at = handled_next++ % HANDLED;
                handled[at].photo = f->photo; handled[at].memory = f->memory; handled[at].at_ms = clock_ms();
            }
        }
    }
    atomic_store(&picture_lock, 0u);
}

/* ---- camera.photo.log ---- */
FxResult fx_photo_log_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    FxPhotoLog l;
    (void)owner; (void)a;
    if (op != FX_PHOTO_LOG_SET || q->bytes != sizeof l) return FX_ARGUMENT;
    memcpy(&l, q->data, sizeof l);
    if (l.on > 1u || l.reserved) return FX_ARGUMENT;
    if (l.on && fx_photo_log_place()) return FX_STALE;
    atomic_store(&log_on, l.on);
    return FX_OK;
}
void fx_photo_log_stop(void) { atomic_store(&log_on, 0u); }
