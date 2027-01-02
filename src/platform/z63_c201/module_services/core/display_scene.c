/* See display_scene.h. Two tasks come here: the module's worker (ds_resource) and the camera's display task
 * (ds_layer_switch). The display task never waits: when the lock is taken it leaves its buffer as the camera drew it
 * and the next call of the module paints it.
 *
 * Up to DS_CLIENTS bindings may attach concurrently; each owns an independent slot (lease, commands, picture area,
 * dirty serial, and status). Slots composite in fixed order (highest slot index on top) onto the shared OSD buffers. */
#include "display_scene.h"
#include "fenestra_memory.h"
#include <stdatomic.h>
#include "sb.h"
#include "sb_font.h"

/* Protected by the scene lock. Only the meter slot can consume peaks. */
static int meter_slot = -1;
static unsigned meter_result;

typedef struct { DsArea at; uint8_t y, u, v, digits; } Box;        /* even x and w */
typedef struct { uint32_t serial, count; DsArea picture; Box box[DS_COMMANDS]; } Scene;
typedef struct { uint32_t serial, count; Box box[DS_COMMANDS]; } PaintedSlot;
typedef struct {
    _Atomic uint64_t lease;                     /* 0: free slot */
    uint32_t frames, shown;
    uint32_t base_draws, base_refused, base_missed;
    Scene scene;                                /* scene.count 0: empty/hidden */
} Slot;
typedef struct {
    uint8_t *colour;
    uint32_t used;
    PaintedSlot painted[DS_CLIENTS];            /* painted[s].count 0: nothing of slot s in this buffer */
} Buffer;

static _Atomic uint32_t lock;
static _Atomic uint32_t active;                 /* any slot wants to draw, or any buffer still has our pixels */
static _Atomic uint32_t again;                  /* the shown buffer was drawn anew and we could not look at it */
static _Atomic uint64_t leaving[DS_CLIENTS];    /* bindings closed while locked; drained on unlock */
static _Atomic uint64_t hiding[DS_CLIENTS];     /* bindings hidden while locked; drained on unlock */
static Slot slots[DS_CLIENTS];
static Buffer buffers[DS_BUFFERS];
static uint32_t uses, serials;
static uint32_t draws, refused, last_us, max_us;
static _Atomic uint32_t missed;
static _Atomic uint32_t marks[DS_CLIENTS][DS_COMMANDS], mark_count[DS_CLIENTS]; /* per-slot colours for ds_mark */

static int try_lock(void) { return !atomic_exchange_explicit(&lock, 1u, memory_order_acquire); }
int ds_active(void) { return atomic_load_explicit(&active, memory_order_acquire) != 0u; }

int ds_mark(const uint8_t *c, const uint8_t *a)
{
    if (a[0] != DS_ALPHA || a[1] != DS_ALPHA || !ds_active()) return 0;
    const uint32_t colour = c[0] | (uint32_t)c[2] << 8 | (uint32_t)c[3] << 16;
    for (uint32_t s = 0u; s < DS_CLIENTS; ++s) {
        const uint32_t n = atomic_load_explicit(&mark_count[s], memory_order_acquire);
        for (uint32_t i = 0u; i < n && i < DS_COMMANDS; ++i) {
            const uint32_t mark = atomic_load_explicit(&marks[s][i], memory_order_relaxed);
            if (mark == UINT32_MAX ? (c[2] == 127u && c[3] == 129u) : (c[0] == c[1] && mark == colour)) return 1;
        }
    }
    return 0;
}
void ds_disturbed(void) { if (ds_active()) atomic_store_explicit(&again, 1u, memory_order_release); }

/* ---- slots ---- */
static int find_slot(uint64_t token)
{
    if (!token) return -1;
    for (uint32_t i = 0u; i < DS_CLIENTS; ++i)
        if (atomic_load_explicit(&slots[i].lease, memory_order_acquire) == token) return (int)i;
    return -1;
}
static uint32_t active_clients(void)
{
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < DS_CLIENTS; ++i)
        if (atomic_load_explicit(&slots[i].lease, memory_order_acquire)) ++n;
    return n;
}
static void forget_slot(uint32_t s)
{
    slots[s].scene.count = 0u;
    slots[s].shown = 0u;
    atomic_store_explicit(&mark_count[s], 0u, memory_order_release);
}

/* ---- pixels, two at a time: they share their colour ---- */
static void paint(const DsLayer *l, const Box *b)
{
    for (uint32_t y = b->at.y; y < (uint32_t)b->at.y + b->at.h; ++y) {
        uint8_t *c = l->colour + (size_t)y * l->colour_stride + (size_t)b->at.x * 2u;
        uint8_t *a = l->alpha + (size_t)y * l->alpha_stride + b->at.x;
        for (uint32_t i = 0u; i < b->at.w; i += 2u) {
            if (a[i] | a[i + 1u]) continue;                      /* the camera's, or ours from a box above this one */
            if(b->digits){
                unsigned d=b->digits-1u;
                c[2u*i]=sb_luma(d,i,y-b->at.y); c[2u*i+1]=sb_luma(d,i+1u,y-b->at.y);
            }else c[2u * i] = c[2u * i + 1u] = b->y;
            c[2u * i + 2u] = b->u; c[2u * i + 3u] = b->v;
            a[i] = a[i + 1u] = DS_ALPHA;
        }
    }
}
static int ours(const uint8_t *c, const PaintedSlot *s)
{
    for (uint32_t i = 0u; i < s->count; ++i)
        if (!s->box[i].digits && c[0] == s->box[i].y && c[1] == s->box[i].y && c[2] == s->box[i].u && c[3] == s->box[i].v) return 1;
    return 0;
}
static void clear_boxes(const DsLayer *l, const PaintedSlot *s)
{
    for (uint32_t n = 0u; n < s->count; ++n) {
        const DsArea *r = &s->box[n].at;
        for (uint32_t y = r->y; y < (uint32_t)r->y + r->h; ++y) {
            uint8_t *c = l->colour + (size_t)y * l->colour_stride + (size_t)r->x * 2u;
            uint8_t *a = l->alpha + (size_t)y * l->alpha_stride + r->x;
            for (uint32_t i = 0u; i < r->w; i += 2u) {
                if (a[i] != DS_ALPHA || a[i + 1u] != DS_ALPHA) continue;
                if(s->box[n].digits){
                    unsigned d=s->box[n].digits-1u;
                    if(c[2*i+2]!=127u||c[2*i+3]!=129u||c[2*i]!=sb_luma(d,i,y-r->y)||c[2*i+1]!=sb_luma(d,i+1u,y-r->y))continue;
                }else if(!ours(c+2*i,s))continue;
                c[2u * i] = c[2u * i + 1u] = 0u;                 /* as the camera leaves them: black, alpha 0 */
                c[2u * i + 2u] = c[2u * i + 3u] = 0x80u;
                a[i] = a[i + 1u] = 0u;
            }
        }
    }
}
static void cache_boxes(const DsLayer *l, const Box *boxes, uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i) ds_cam_cache(l, &boxes[i].at);
}
static int boxes_overlap(const DsArea *a, const DsArea *b)
{
    return a->x < (uint32_t)b->x + b->w && b->x < (uint32_t)a->x + a->w &&
           a->y < (uint32_t)b->y + b->h && b->y < (uint32_t)a->y + a->h;
}
static int box_list_overlap(const Box *a, uint32_t an, const Box *b, uint32_t bn)
{
    for (uint32_t i = 0u; i < an; ++i)
        for (uint32_t j = 0u; j < bn; ++j)
            if (boxes_overlap(&a[i].at, &b[j].at)) return 1;
    return 0;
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
    for (uint32_t s = 0u; s < DS_CLIENTS; ++s) oldest->painted[s].count = 0u;
    return oldest;
}
static int same_area(const DsArea *a, const DsArea *b) { return a->x == b->x && a->y == b->y && a->w == b->w && a->h == b->h; }
static void settle(void)                        /* anything left to do at the next switch? */
{
    uint32_t left = 0u;
    for (uint32_t s = 0u; s < DS_CLIENTS; ++s) left |= slots[s].scene.count;
    for (uint32_t i = 0u; i < DS_BUFFERS; ++i)
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s)
            left |= buffers[i].painted[s].count;
    atomic_store_explicit(&active, left ? 1u : 0u, memory_order_release);
}
/* Resolve cross-slot overlaps so clearing one slot never leaves holes in another,
 * and painting a higher slot over a lower slot preserves fixed slot Z-order. */
static int mark_overlapping_paint_slots(const Buffer *b, uint32_t s, const uint32_t want[],
                                        uint32_t paint_slot[], uint32_t *any_paint)
{
    int changed = 0;
    for (uint32_t k = 0u; k < DS_CLIENTS; ++k) {
        if (k == s || !want[k] || paint_slot[k] || !b->painted[k].count) continue;
        if (!box_list_overlap(b->painted[s].box, b->painted[s].count,
                              b->painted[k].box, b->painted[k].count)) continue;
        paint_slot[k] = 1u;
        *any_paint = 1u;
        changed = 1;
    }
    return changed;
}
static int mark_overlapping_lower_slots(const Buffer *b, uint32_t s, const uint32_t want[],
                                        uint32_t old[], uint32_t paint_slot[], uint32_t *any_old)
{
    int changed = 0;
    for (uint32_t k = 0u; k < s; ++k) {
        if (!want[k] || old[k] || !b->painted[k].count) continue;
        if (!box_list_overlap(slots[s].scene.box, slots[s].scene.count,
                              b->painted[k].box, b->painted[k].count)) continue;
        old[k] = 1u;
        paint_slot[k] = 1u;
        *any_old = 1u;
        changed = 1;
    }
    return changed;
}
static void resolve_slot_overlaps(const Buffer *b, const uint32_t want[],
                                  uint32_t old[], uint32_t paint_slot[],
                                  uint32_t *any_old, uint32_t *any_paint)
{
    int changed;
    do {
        changed = 0;
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s) {
            if (old[s])
                changed |= mark_overlapping_paint_slots(b, s, want, paint_slot, any_paint);
            if (paint_slot[s])
                changed |= mark_overlapping_lower_slots(b, s, want, old, paint_slot, any_old);
        }
    } while (changed);
}
static void flush_and_update_buffer(const DsLayer *l, Buffer *b, const uint32_t old[],
                                    const uint32_t paint_slot[], uint32_t any_old, uint32_t any_paint)
{
    if (any_old) {
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s)
            if (old[s]) cache_boxes(l, b->painted[s].box, b->painted[s].count);
        ds_cam_barrier();
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s)
            if (old[s]) clear_boxes(l, &b->painted[s]);
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s)
            if (old[s]) cache_boxes(l, b->painted[s].box, b->painted[s].count);
        if (!any_paint) ds_cam_barrier();
    }
    if (any_paint) {
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s)
            if (paint_slot[s]) cache_boxes(l, slots[s].scene.box, slots[s].scene.count);
        ds_cam_barrier();
        /* Fixed slot Z-order: highest slot index on top, last box in each slot on top. */
        for (uint32_t s = DS_CLIENTS; s--;) {
            if (!paint_slot[s]) continue;
            for (uint32_t i = slots[s].scene.count; i--;) paint(l, &slots[s].scene.box[i]);
        }
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s)
            if (paint_slot[s]) cache_boxes(l, slots[s].scene.box, slots[s].scene.count);
        ds_cam_barrier();
        ++draws;
    }
    for (uint32_t s = 0u; s < DS_CLIENTS; ++s) {
        if (paint_slot[s]) {
            b->painted[s].serial = slots[s].scene.serial;
            b->painted[s].count = slots[s].scene.count;
            memcpy(b->painted[s].box, slots[s].scene.box, slots[s].scene.count * sizeof(Box));
        } else if (old[s]) {
            b->painted[s].count = 0u;
        }
    }
}
/* Makes the buffer show all wanted slots composited in fixed order. The lock is held.
 * finished: the camera has just drawn it anew, so what was painted earlier may be gone in parts and must be repainted. */
static int sb_complete(const DsLayer *l,const Box *b){
    unsigned ink=0;
    for(unsigned y=0;y<b->at.h;y++){
        const uint8_t *c=l->colour+(size_t)(y+b->at.y)*l->colour_stride+2u*b->at.x;
        const uint8_t *a=l->alpha+(size_t)(y+b->at.y)*l->alpha_stride+b->at.x;
        for(unsigned x=0;x<b->at.w;x+=2){
            unsigned p=sb_luma(b->digits-1u,x,y), q=sb_luma(b->digits-1u,x+1u,y);
            if(p==22 && q==22)continue;
            if(a[x]!=DS_ALPHA || a[x+1]!=DS_ALPHA || c[2*x]!=p || c[2*x+1]!=q ||
               c[2*x+2]!=127 || c[2*x+3]!=129)return 0;
            ink++;
        }
    }
    return ink!=0;
}
static void refresh(uint64_t unit, int finished)
{
    DsArea picture;
    DsLayer l;
    uint32_t want[DS_CLIENTS], old[DS_CLIENTS], paint_slot[DS_CLIENTS];
    uint32_t any_want = 0u, any_old = 0u, any_paint = 0u;
    const int live = ds_cam_live(&picture);
    for (uint32_t s = 0u; s < DS_CLIENTS; ++s) {
        want[s] = live && slots[s].scene.count && same_area(&picture, &slots[s].scene.picture);
        any_want |= want[s];
    }
    if (!ds_cam_layer(unit, &l)) {
        if (any_want) ++refused;
        if (finished) atomic_store_explicit(&again, 1u, memory_order_release);   /* drawn anew, not looked at */
        for (uint32_t s = 0u; s < DS_CLIENTS; ++s) slots[s].shown = 0u;
        return;
    }
    Buffer *b = buffer_at(l.colour);
    b->used = ++uses;
    for (uint32_t s = 0u; s < DS_CLIENTS; ++s) {
        old[s] = b->painted[s].count && (!want[s] || b->painted[s].serial != slots[s].scene.serial);
        paint_slot[s] = want[s] && (old[s] || finished || !b->painted[s].count);
        any_old |= old[s];
        any_paint |= paint_slot[s];
        slots[s].shown = want[s] ? 1u : 0u;
    }
    if (!any_old && !any_paint) return;
    if (!finished) resolve_slot_overlaps(b, want, old, paint_slot, &any_old, &any_paint);
    const uint64_t start = ds_cam_ticks();
    flush_and_update_buffer(&l, b, old, paint_slot, any_old, any_paint);
    if (!unit && meter_slot >= 0 && paint_slot[meter_slot]) {
        const Scene *meter = &slots[meter_slot].scene;
        if (meter->count == 2u && meter->box[0].digits && meter->box[1].digits)
            meter_result = 2u + (unsigned)sb_complete(&l, &meter->box[0])
                              + 2u * (unsigned)sb_complete(&l, &meter->box[1]);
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

static void unlock(void)
{
    for (;;) {
        int dirty = 0;
        for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
            const uint64_t h = atomic_exchange_explicit(&hiding[i], 0u, memory_order_acq_rel);
            if (h && atomic_load_explicit(&slots[i].lease, memory_order_acquire) == h) {
                forget_slot(i);
                dirty = 1;
            }
            const uint64_t tok = atomic_exchange_explicit(&leaving[i], 0u, memory_order_acq_rel);
            if (tok && atomic_load_explicit(&slots[i].lease, memory_order_acquire) == tok) {
                forget_slot(i);
                if (meter_slot == (int)i) {
                    atomic_store(&sb_armed, 0u);
                    meter_slot = -1;
                }
                atomic_store_explicit(&slots[i].lease, 0u, memory_order_release);
                dirty = 1;
            }
        }
        if (dirty) refresh_shown();
        atomic_store_explicit(&lock, 0u, memory_order_release);
        int pending = 0;
        for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
            if (atomic_load_explicit(&leaving[i], memory_order_acquire) ||
                atomic_load_explicit(&hiding[i], memory_order_acquire)) {
                pending = 1;
                break;
            }
        }
        if (!pending || !try_lock()) break;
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
static FxResult parse_command(const FxSceneCommand *c, uint32_t i, const FxSceneSubmission *s,
                              Scene *next, uint32_t *pixels)
{
    if (!i) {
        if (c->kind != FX_SCENE_CLEAR || c->x || c->y || c->glyph) return FX_INTEGRITY;
        if (c->scale == FX_SCENE_CLEAR_TRANSPARENT) return c->rgb ? FX_INTEGRITY : FX_OK;
        return c->scale ? FX_INTEGRITY : FX_CAPABILITY;
    }
    if(c->kind==0x5304u && atomic_load(&sb_armed)){
        if(i>2u||s->count!=3u||s->width!=1024u||s->height!=682u||c->glyph>100u)return FX_ARGUMENT;
        if (ds_cam_width < 286u || ds_cam_height < 668u) return FX_BOUNDS;
        unsigned d=c->glyph;
        for(unsigned j=0;j<(d==100u||!d?2u:3u);j++)
            if(!sb_glyph(sb_char(d,j)))return FX_INTEGRITY;
        Box *num=&next->box[next->count++];
        num->at=(DsArea){260u,(uint16_t)(i==1u?632u:652u),26u,16u};
        num->digits=(uint8_t)(d+1u);num->u=127;num->v=129;
        *pixels+=416u;
        return FX_OK;
    }
    if (c->kind == FX_SCENE_GLYPH || c->kind == FX_SCENE_IMAGE || c->kind == FX_SCENE_TEXT_UTF8) return FX_CAPABILITY;
    if (c->kind != FX_SCENE_RECT) return c->kind == FX_SCENE_CLEAR ? FX_INTEGRITY : FX_ARGUMENT;
    if (c->rgb > 0xffffffu || !c->glyph || !c->scale || c->x >= s->width || c->y >= s->height ||
        c->glyph > s->width - c->x || c->scale > s->height - c->y) return FX_BOUNDS;
    uint32_t x0 = (uint32_t)c->x * ds_cam_width / s->width;
    uint32_t x1 = ((uint32_t)c->x + c->glyph) * ds_cam_width / s->width;
    uint32_t y0 = (uint32_t)c->y * ds_cam_height / s->height;
    uint32_t y1 = ((uint32_t)c->y + c->scale) * ds_cam_height / s->height;
    x0 &= ~1u;
    x1 = (x1 + 1u) & ~1u;
    if (x1 > ds_cam_width) x1 = ds_cam_width;
    if (x1 <= x0) x1 = x0 + 2u;
    if (y1 <= y0) y1 = y0 + 1u;
    if (x1 > ds_cam_width || y1 > ds_cam_height) return FX_BOUNDS;
    Box *b = &next->box[next->count++];
    b->at = (DsArea){(uint16_t)x0, (uint16_t)y0, (uint16_t)(x1 - x0), (uint16_t)(y1 - y0)};
    colour_of(c->rgb, b);
    *pixels += (x1 - x0) * (y1 - y0);
    return *pixels > DS_PIXELS ? FX_BUDGET : FX_OK;
}
static FxResult submit(uint32_t slot_idx, FxPlatformOwner *owner, const FxServiceRequest *q, FxServiceReply *a)
{
    static FxSceneCommand command[DS_COMMANDS];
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
        if (command[i].kind == 0x5304u && (meter_slot != (int)slot_idx ||
            s.count != 3u || command[1].kind != 0x5304u || command[2].kind != 0x5304u)) return FX_ARGUMENT;
        e = parse_command(&command[i], i, &s, &next, &pixels);
        if (e != FX_OK) return e;
    }
    if (next.count && !ds_cam_live(&next.picture)) return FX_STATE;          /* no picture to belong to */
    next.serial = ++serials;
    if (!next.serial) next.serial = ++serials;
    slots[slot_idx].scene = next;
    for (uint32_t i = 0u; i < next.count; ++i)
        atomic_store_explicit(&marks[slot_idx][i],
                              next.box[i].digits ? UINT32_MAX : next.box[i].y | (uint32_t)next.box[i].u << 8 | (uint32_t)next.box[i].v << 16,
                              memory_order_relaxed);
    atomic_store_explicit(&mark_count[slot_idx], next.count, memory_order_release);
    meter_result = 1u;
    ++slots[slot_idx].frames;
    atomic_store_explicit(&active, 1u, memory_order_release);
    refresh_shown();
    a->value[0] = slots[slot_idx].frames;
    if (next.count == 2u && next.box[0].digits && next.box[1].digits)
        a->value[1] = 0x534200u + meter_result;
    return FX_OK;
}
static FxResult answer(uint32_t slot_idx, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    Slot *sl = &slots[slot_idx];
    if (q->bytes || q->arg[3]) return FX_ARGUMENT;
    if (op == FX_SCENE_QUERY) {
        const FxSceneInfo info = {FX_SCENE_ABI, sizeof info, DS_COMMANDS, FX_SCENE_EXTENT,
            1u << FX_SCENE_CLEAR | 1u << FX_SCENE_RECT, 1u, DS_CLIENTS,
            FX_SCENE_CAP_GLOBAL | FX_SCENE_CAP_ALPHA | FX_SCENE_CAP_VIEW};
        memcpy(a->data, &info, sizeof info);
        a->bytes = sizeof info;
        return FX_OK;
    }
    if (op == FX_SCENE_HIDE) {
        forget_slot(slot_idx);
        refresh_shown();
        return FX_OK;
    }
    if (op == FX_SCENE_STATUS) {
        refresh_shown();
        a->value[0] = sl->frames; a->value[1] = sl->shown; a->value[2] = sl->scene.count ? 1u : 0u; a->value[3] = 0u;
        return FX_OK;
    }
    if (op == FX_SCENE_VIEW) {
        DsArea p = {0u, 0u, 0u, 0u};
        refresh_shown();                        /* a clean screen has no layer switches of its own */
        const int live = ds_cam_live(&p);
        if (!live) p = (DsArea){0u, 0u, 0u, 0u};
        const uint32_t m = atomic_load_explicit(&missed, memory_order_relaxed);
        const FxSceneView v = {FX_SCENE_ABI, sizeof v, live ? FX_SCENE_VIEW_LIVE : 0u, ds_cam_width, ds_cam_height, p.x, p.y, p.w, p.h,
                               draws - sl->base_draws, refused - sl->base_refused, m - sl->base_missed, last_us, max_us};
        memcpy(a->data, &v, sizeof v);
        a->bytes = sizeof v;
        return FX_OK;
    }
    return op == FX_SCENE_CAPACITY || op == FX_SCENE_SET_ZORDER ? FX_CAPABILITY : FX_ARGUMENT;
}

void ds_hide(uint64_t token)
{
    if (!token) return;
    for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
        if (atomic_load_explicit(&slots[i].lease, memory_order_acquire) == token) {
            atomic_store_explicit(&hiding[i], token, memory_order_release);
            break;
        }
    }
    if (try_lock()) unlock();                   /* else the task that has the lock hides it when it lets go */
}
FxResult ds_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_OK;
        *cookie = 0u;
        for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
            if (atomic_load_explicit(&slots[i].lease, memory_order_acquire) == token) {
                atomic_store_explicit(&leaving[i], token, memory_order_release);
                break;
            }
        }
        if (try_lock()) unlock();               /* else the task that has the lock does it when it lets go */
        return FX_OK;
    }
    if (!try_lock()) return FX_BUSY;
    FxResult e = FX_OK;
    if (a) a->bytes = 0u;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie || find_slot(token) >= 0) e = FX_BUSY;
        else {
            int free_idx = -1;
            for (uint32_t i = 0u; i < DS_CLIENTS; ++i) {
                if (!atomic_load_explicit(&slots[i].lease, memory_order_acquire)) {
                    free_idx = (int)i;
                    break;
                }
            }
            if (free_idx < 0) e = FX_BUSY;
            else {
                if (!active_clients()) {
                    draws = refused = last_us = max_us = 0u;
                    atomic_store_explicit(&missed, 0u, memory_order_relaxed);
                }
                Slot *sl = &slots[free_idx];
                sl->frames = sl->shown = 0u;
                sl->scene.count = 0u;
                sl->scene.serial = 0u;
                sl->base_draws = draws;
                sl->base_refused = refused;
                sl->base_missed = atomic_load_explicit(&missed, memory_order_relaxed);
                atomic_store_explicit(&mark_count[free_idx], 0u, memory_order_release);
                atomic_store_explicit(&hiding[free_idx], 0u, memory_order_release);
                atomic_store_explicit(&leaving[free_idx], 0u, memory_order_release);
                atomic_store_explicit(&sl->lease, token, memory_order_release);
                *cookie = token;
            }
        }
    } else if (op != FX_RESOURCE_CALL || !q || !a) e = FX_ARGUMENT;
    else {
        const int idx = find_slot(token);
        if (idx < 0 || *cookie != token) e = FX_STALE;
        else if (q->arg[2] == SB_READ && !q->bytes && !q->arg[3]) {
            if (meter_slot >= 0 && meter_slot != idx) e = FX_BUSY;
            else {
                e = sb_read(a);
                if (e == FX_OK) meter_slot = idx;
            }
        }
        else if (q->arg[2] == FX_SCENE_SUBMIT && !q->arg[3]) e = submit((uint32_t)idx, owner, q, a);
        else e = q->arg[2] > UINT32_MAX ? FX_ARGUMENT : answer((uint32_t)idx, (uint32_t)q->arg[2], q, a);
    }
    unlock();
    return e;
}
