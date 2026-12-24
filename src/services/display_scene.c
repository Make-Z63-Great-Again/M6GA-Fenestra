/* See display_scene.h. Two tasks come here: the module's worker (ds_resource) and the camera's display task
 * (ds_layer_switch). The display task never waits: when the lock is taken it leaves its buffer as the camera drew it
 * and the next call of the module paints it. */
#include "display_scene.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef struct { DsArea at; uint8_t y, u, v, none; } Box;        /* even x and w */
typedef struct { uint32_t serial, count; DsArea picture; Box box[DS_COMMANDS]; } Scene;
typedef struct { uint8_t *colour; uint32_t used; Scene painted; } Buffer;      /* painted.count 0: nothing of ours in it */

static _Atomic uint32_t lock;
static _Atomic uint32_t active;                 /* a scene is wanted, or some buffer may still have one */
static _Atomic uint32_t again;                  /* the shown buffer was drawn anew and we could not look at it */
static uint64_t lease;
static _Atomic uint64_t leaving;                /* the binding that was closed; whoever has the lock takes its scene away */
static Scene wanted;                            /* count 0: none */
static Buffer buffers[DS_BUFFERS];
static uint32_t uses, serials, frames, shown;
static uint32_t draws, refused, last_us, max_us;
static _Atomic uint32_t missed;
static _Atomic uint32_t marks[DS_COMMANDS], mark_count;    /* the colours of the present scene, for ds_mark */

static int try_lock(void) { return !atomic_exchange_explicit(&lock, 1u, memory_order_acquire); }
int ds_active(void) { return atomic_load_explicit(&active, memory_order_acquire) != 0u; }

int ds_mark(const uint8_t *c, const uint8_t *a)
{
    if (a[0] != DS_ALPHA || a[1] != DS_ALPHA || c[0] != c[1] || !ds_active()) return 0;
    const uint32_t colour = c[0] | (uint32_t)c[2] << 8 | (uint32_t)c[3] << 16, n = atomic_load_explicit(&mark_count, memory_order_acquire);
    for (uint32_t i = 0u; i < n && i < DS_COMMANDS; ++i) if (atomic_load_explicit(&marks[i], memory_order_relaxed) == colour) return 1;
    return 0;
}
void ds_disturbed(void) { if (ds_active()) atomic_store_explicit(&again, 1u, memory_order_release); }

/* ---- pixels, two at a time: they share their colour ---- */
static void paint(const DsLayer *l, const Box *b)
{
    for (uint32_t y = b->at.y; y < (uint32_t)b->at.y + b->at.h; ++y) {
        uint8_t *c = l->colour + (size_t)y * l->colour_stride + (size_t)b->at.x * 2u;
        uint8_t *a = l->alpha + (size_t)y * l->alpha_stride + b->at.x;
        for (uint32_t i = 0u; i < b->at.w; i += 2u) {
            if (a[i] | a[i + 1u]) continue;                      /* the camera's, or ours from a box above this one */
            c[2u * i] = c[2u * i + 1u] = b->y;
            c[2u * i + 2u] = b->u; c[2u * i + 3u] = b->v;
            a[i] = a[i + 1u] = DS_ALPHA;
        }
    }
}
static int ours(const uint8_t *c, const Scene *s)
{
    for (uint32_t i = 0u; i < s->count; ++i)
        if (c[0] == s->box[i].y && c[1] == s->box[i].y && c[2] == s->box[i].u && c[3] == s->box[i].v) return 1;
    return 0;
}
static void clear(const DsLayer *l, const Scene *s)
{
    for (uint32_t n = 0u; n < s->count; ++n) {
        const DsArea *r = &s->box[n].at;
        for (uint32_t y = r->y; y < (uint32_t)r->y + r->h; ++y) {
            uint8_t *c = l->colour + (size_t)y * l->colour_stride + (size_t)r->x * 2u;
            uint8_t *a = l->alpha + (size_t)y * l->alpha_stride + r->x;
            for (uint32_t i = 0u; i < r->w; i += 2u) {
                if (a[i] != DS_ALPHA || a[i + 1u] != DS_ALPHA || !ours(c + 2u * i, s)) continue;
                c[2u * i] = c[2u * i + 1u] = 0u;                 /* as the camera leaves them: black, alpha 0 */
                c[2u * i + 2u] = c[2u * i + 3u] = 0x80u;
                a[i] = a[i + 1u] = 0u;
            }
        }
    }
}
static void cache(const DsLayer *l, const Scene *s)
{
    for (uint32_t i = 0u; i < s->count; ++i) ds_cam_cache(l, &s->box[i].at);
    ds_cam_barrier();
}

/* ---- buffers ---- */
static Buffer *buffer_at(uint8_t *colour)
{
    Buffer *oldest = &buffers[0];
    for (uint32_t i = 0u; i < DS_BUFFERS; ++i) {
        Buffer *b = &buffers[i];
        if (b->colour == colour) return b;
        if (b->used < oldest->used) oldest = b;
    }
    oldest->colour = colour;
    oldest->painted.count = 0u;
    return oldest;
}
static int same_area(const DsArea *a, const DsArea *b) { return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h; }
static void settle(void)                        /* anything left to do at the next switch? */
{
    uint32_t left = wanted.count;
    for (uint32_t i = 0u; i < DS_BUFFERS; ++i) left |= buffers[i].painted.count;
    atomic_store_explicit(&active, left ? 1u : 0u, memory_order_release);
}
/* Makes the buffer show what it should. The lock is held. finished: the camera has just drawn it anew, so what was
 * painted earlier may be gone in parts, and has to be painted again. */
static void refresh(uint64_t unit, int finished)
{
    DsArea picture;
    DsLayer l;
    const int live = ds_cam_live(&picture);
    const int want = live && wanted.count && same_area(&picture, &wanted.picture);
    if (!ds_cam_layer(unit, &l)) {
        if (want) ++refused;
        if (finished) atomic_store_explicit(&again, 1u, memory_order_release);   /* drawn anew, not looked at */
        shown = 0u;
        return;
    }
    Buffer *b = buffer_at(l.colour);
    b->used = ++uses;
    const int old = b->painted.count && (!want || b->painted.serial != wanted.serial);
    const int fresh = want && (old || finished || !b->painted.count);
    shown = want ? 1u : 0u;
    if (!old && !fresh) return;
    const uint64_t start = ds_cam_ticks();
    if (old) {
        cache(&l, &b->painted);
        clear(&l, &b->painted);
        if (!fresh) cache(&l, &b->painted);
        else for (uint32_t i = 0u; i < b->painted.count; ++i) ds_cam_cache(&l, &b->painted.box[i].at);
        b->painted.count = 0u;
    }
    if (fresh) {
        cache(&l, &wanted);
        for (uint32_t i = wanted.count; i--;) paint(&l, &wanted.box[i]);     /* the last one is on top */
        cache(&l, &wanted);
        b->painted = wanted;
        ++draws;
    }
    const uint64_t rate = ds_cam_tick_rate();
    const uint64_t us = rate ? (ds_cam_ticks() - start) * 1000000u / rate : 0u;
    last_us = us > UINT32_MAX ? UINT32_MAX : (uint32_t)us;
    if (last_us > max_us) max_us = last_us;
}
static void refresh_shown(void)                 /* from the module's task */
{
    if (!ds_active()) return;
    refresh(0u, atomic_exchange_explicit(&again, 0u, memory_order_acq_rel) != 0u);
    settle();
}

static void forget(void)
{
    wanted.count = 0u;
    refresh_shown();                            /* the other buffers: when the camera shows them again */
}
static void unlock(void)
{
    atomic_store_explicit(&lock, 0u, memory_order_release);
    while (atomic_load_explicit(&leaving, memory_order_acquire) && try_lock()) {
        const uint64_t token = atomic_exchange_explicit(&leaving, 0u, memory_order_acq_rel);
        if (token && lease == token) { forget(); lease = 0u; }
        atomic_store_explicit(&lock, 0u, memory_order_release);
    }
}
void ds_layer_switch(uint64_t unit)
{
    if (!ds_active()) return;
    if (!try_lock()) {
        atomic_fetch_add_explicit(&missed, 1u, memory_order_relaxed);
        atomic_store_explicit(&again, 1u, memory_order_release);
        return;
    }
    refresh(unit, 1);
    settle();
    unlock();
}

/* ---- scenes ---- */
static uint8_t clamp(int32_t v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
static void colour_of(uint32_t rgb, Box *b)     /* BT.601, full range */
{
    const int32_t red = (int32_t)(rgb >> 16 & 255u), green = (int32_t)(rgb >> 8 & 255u), blue = (int32_t)(rgb & 255u);
    b->y = clamp((77 * red + 150 * green + 29 * blue + 128) >> 8);
    b->u = clamp((-43 * red - 85 * green + 128 * blue + 32768 + 128) >> 8);
    b->v = clamp((128 * red - 107 * green - 21 * blue + 32768 + 128) >> 8);
}
static FxResult submit(FxPlatformOwner *owner, const FxServiceRequest *q, FxServiceReply *a)
{
    static FxSceneCommand command[DS_COMMANDS];                  /* the lock is held */
    static Scene next;
    FxSceneSubmission s;
    if (q->bytes == sizeof(FxSceneImageSubmission)) return FX_CAPABILITY;
    if (q->bytes != sizeof s) return FX_ARGUMENT;
    memcpy(&s, q->data, sizeof s);
    if (s.abi != FX_SCENE_ABI || s.bytes != sizeof s || !s.page || !s.commands) return FX_ARGUMENT;
    if (s.page != FX_SCENE_GLOBAL_PAGE) return FX_CAPABILITY;
    if (!s.width || !s.height || s.width > FX_SCENE_EXTENT || s.height > FX_SCENE_EXTENT || !s.count) return FX_BOUNDS;
    if (s.count > DS_COMMANDS) return FX_BUDGET;
    FxResult e = fx_platform_module_transfer(owner, s.commands, command, s.count * (uint32_t)sizeof *command, 0u);
    if (e != FX_OK) return e;
    memset(&next, 0, sizeof next);
    uint32_t pixels = 0u;
    for (uint32_t i = 0u; i < s.count; ++i) {
        const FxSceneCommand *c = &command[i];
        if (!i) {
            if (c->kind != FX_SCENE_CLEAR || c->x || c->y || c->glyph) return FX_INTEGRITY;
            if (c->scale == FX_SCENE_CLEAR_TRANSPARENT) { if (c->rgb) return FX_INTEGRITY; }
            else return c->scale ? FX_INTEGRITY : FX_CAPABILITY;             /* it would hide live view */
            continue;
        }
        if (c->kind == FX_SCENE_GLYPH || c->kind == FX_SCENE_IMAGE || c->kind == FX_SCENE_TEXT_UTF8) return FX_CAPABILITY;
        if (c->kind != FX_SCENE_RECT) return c->kind == FX_SCENE_CLEAR ? FX_INTEGRITY : FX_ARGUMENT;
        if (c->rgb > 0xffffffu || !c->glyph || !c->scale || c->x >= s.width || c->y >= s.height ||
            c->glyph > s.width - c->x || c->scale > s.height - c->y) return FX_BOUNDS;
        /* to the layer's pixels, never less than one pair wide and one row high */
        uint32_t x0 = (uint32_t)c->x * ds_cam_width / s.width, x1 = ((uint32_t)c->x + c->glyph) * ds_cam_width / s.width;
        uint32_t y0 = (uint32_t)c->y * ds_cam_height / s.height, y1 = ((uint32_t)c->y + c->scale) * ds_cam_height / s.height;
        x0 &= ~1u;
        x1 = (x1 + 1u) & ~1u;
        if (x1 > ds_cam_width) x1 = ds_cam_width;
        if (x1 <= x0) x1 = x0 + 2u;
        if (y1 <= y0) y1 = y0 + 1u;
        if (x1 > ds_cam_width || y1 > ds_cam_height) return FX_BOUNDS;
        Box *b = &next.box[next.count++];
        b->at = (DsArea){(uint16_t)x0, (uint16_t)y0, (uint16_t)(x1 - x0), (uint16_t)(y1 - y0)};
        colour_of(c->rgb, b);
        pixels += (x1 - x0) * (y1 - y0);
        if (pixels > DS_PIXELS) return FX_BUDGET;
    }
    if (next.count && !ds_cam_live(&next.picture)) return FX_STATE;          /* no picture to belong to */
    next.serial = ++serials;
    wanted = next;
    for (uint32_t i = 0u; i < next.count; ++i)
        atomic_store_explicit(&marks[i], next.box[i].y | (uint32_t)next.box[i].u << 8 | (uint32_t)next.box[i].v << 16, memory_order_relaxed);
    atomic_store_explicit(&mark_count, next.count, memory_order_release);
    ++frames;
    atomic_store_explicit(&active, 1u, memory_order_release);
    refresh_shown();
    a->value[0] = frames;
    return FX_OK;
}
static FxResult answer(uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes || q->arg[3]) return FX_ARGUMENT;
    if (op == FX_SCENE_QUERY) {
        const FxSceneInfo info = {FX_SCENE_ABI, sizeof info, DS_COMMANDS, FX_SCENE_EXTENT,
            1u << FX_SCENE_CLEAR | 1u << FX_SCENE_RECT, 1u, 1u, FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW};
        memcpy(a->data, &info, sizeof info);
        a->bytes = sizeof info;
        return FX_OK;
    }
    if (op == FX_SCENE_HIDE) { forget(); return FX_OK; }
    if (op == FX_SCENE_STATUS) {
        refresh_shown();
        a->value[0] = frames; a->value[1] = shown; a->value[2] = wanted.count ? 1u : 0u; a->value[3] = 0u;
        return FX_OK;
    }
    if (op == FX_SCENE_VIEW) {
        DsArea p = {0u, 0u, 0u, 0u};
        refresh_shown();                        /* a clean screen has no layer switches of its own */
        const int live = ds_cam_live(&p);
        if (!live) p = (DsArea){0u, 0u, 0u, 0u};
        const FxSceneView v = {FX_SCENE_ABI, sizeof v, live ? FX_SCENE_VIEW_LIVE : 0u, ds_cam_width, ds_cam_height, p.x, p.y, p.w, p.h,
                               draws, refused, atomic_load_explicit(&missed, memory_order_relaxed), last_us, max_us};
        memcpy(a->data, &v, sizeof v);
        a->bytes = sizeof v;
        return FX_OK;
    }
    return op == FX_SCENE_CAPACITY || op == FX_SCENE_SET_ZORDER ? FX_CAPABILITY : FX_ARGUMENT;
}

void ds_hide(uint64_t token)
{
    if (!token || !try_lock()) return;          /* the module's next call comes here again */
    if (lease == token && wanted.count) forget();
    unlock();
}
FxResult ds_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_OK;
        *cookie = 0u;
        atomic_store_explicit(&leaving, token, memory_order_release);
        if (try_lock()) unlock();               /* else the task that has the lock does it when it lets go */
        return FX_OK;
    }
    if (!try_lock()) return FX_BUSY;
    FxResult e = FX_OK;
    const int mine = lease == token && *cookie == token;
    if (a) a->bytes = 0u;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie || lease) e = FX_BUSY;
        else {
            lease = *cookie = token;
            draws = refused = last_us = max_us = frames = 0u;
            atomic_store_explicit(&missed, 0u, memory_order_relaxed);
        }
    } else if (op != FX_RESOURCE_CALL || !q || !a) e = FX_ARGUMENT;
    else if (!mine) e = FX_STALE;
    else if (q->arg[2] == FX_SCENE_SUBMIT && !q->arg[3]) e = submit(owner, q, a);
    else e = q->arg[2] > UINT32_MAX ? FX_ARGUMENT : answer((uint32_t)q->arg[2], q, a);
    unlock();
    return e;
}
