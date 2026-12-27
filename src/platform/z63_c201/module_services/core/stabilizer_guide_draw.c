#include "stabilizer_guide_internal.h"

static SgOverlay wanted;
static SgTry painting;
_Atomic uint32_t sg_ov_changed;
static struct {
    SgOverlay pen;
    uint8_t row[256];  /* Last covering box + 1, protected by painting, off the firmware task stack. */
    uint8_t *shown, *covered;
    uint16_t x, y, width, height;
} paint;
uint32_t sg_ov_draws, sg_ov_refused;
uint64_t sg_ov_unit;

static const SgBox *box_at(const SgOverlay *o, uint32_t x, uint32_t y)
{
    for (uint32_t i = o->count; i--;) {
        const SgBox *b = &o->box[i];
        if (x >= b->x && x - b->x < b->width && y >= b->y && y - b->y < b->height) return b;
    }
    return 0;
}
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
            !sg_cam_mark(l->colour + (o->y + y) * l->colour_stride + (o->x + pair) * 2u,
                         l->alpha + (o->y + y) * l->alpha_stride + o->x + pair)) ++opaque;
    }
    return !seen || opaque * 2u > seen;
}
static void draw_ov(const SgLayer *l, const SgOverlay *o)
{
    for (uint32_t y = 0; y < o->height; ++y) {
        uint8_t *a = l->alpha + (o->y + y) * l->alpha_stride + o->x;
        uint8_t *c = l->colour + (o->y + y) * l->colour_stride + o->x * 2u;
        uint32_t wrote = 0u;
        memset(paint.row, 0, o->width);
        for (uint32_t i = 0; i < o->count; ++i) {
            const SgBox *b = &o->box[i];
            if (y >= b->y && y - b->y < b->height) memset(paint.row + b->x, (int)i + 1, b->width);
        }
        for (uint32_t x = 0; x < o->width; x += 2u) {
            const uint32_t i = paint.row[x], j = paint.row[x + 1u];
            if (!i && !j && (!(a[x] | a[x + 1u]) || sg_cam_mark(c + x * 2u, a + x))) continue;
            const SgBox *left = i ? &o->box[i - 1u] : 0, *right = j ? &o->box[j - 1u] : 0;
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
void sg_ov_refresh(uint32_t what)
{
    if (!sg_try_lock(&painting)) { atomic_store_explicit(&sg_ov_changed, 1u, memory_order_release); return; }
    const uint32_t fresh = atomic_exchange_explicit(&sg_ov_changed, 0u, memory_order_acq_rel);
    const uint64_t was = sg_guard_enter();
    paint.pen = wanted;
    sg_guard_leave(was);
    SgOverlay *o = &paint.pen;
    const int same_place = o->count && o->x == paint.x && o->y == paint.y && o->width == paint.width && o->height == paint.height;
    if (!same_place && paint.shown) {
        static SgOverlay old;
        old.x = paint.x; old.y = paint.y; old.width = paint.width; old.height = paint.height;
        SgLayer l;
        if (what == SG_SAME_BUFFER && sg_cam_layer(sg_ov_unit, &old, &l) && l.colour == paint.shown) { draw_ov(&l, &old); sg_cam_painted(); }
        paint.shown = 0;
    }
    SgLayer l;
    if (!o->count) goto out;
    if (!sg_cam_layer(sg_ov_unit, o, &l)) {
        ++sg_ov_refused;
        if (fresh) atomic_store_explicit(&sg_ov_changed, 1u, memory_order_release);
        goto out;
    }
    if (what == SG_SAME_BUFFER && paint.covered == l.colour) goto out;
    if (what == SG_SAME_BUFFER && paint.shown == l.colour && !fresh) goto out;
    if ((what == SG_NEW_BUFFER || paint.shown != l.colour) && covered(&l, o)) {
        paint.covered = l.colour;
        if (paint.shown == l.colour) paint.shown = 0;
        goto out;
    }
    draw_ov(&l, o);
    if (what == SG_SAME_BUFFER) sg_cam_painted();
    paint.covered = 0;
    paint.shown = l.colour; paint.x = o->x; paint.y = o->y; paint.width = o->width; paint.height = o->height;
    ++sg_ov_draws;
out:
    sg_unlock(&painting);
}
void sg_ov_clear(void)
{
    const uint64_t was = sg_guard_enter();
    memset(&wanted, 0, sizeof wanted);
    sg_guard_leave(was);
    atomic_store_explicit(&sg_ov_changed, 1u, memory_order_release);
}
void sg_ov_reset_stats(void)
{
    sg_ov_draws = sg_ov_refused = 0u;
    atomic_store(&sg_ov_changed, 1u);
}
FxResult sg_ov_set(const FxServiceRequest *q)
{
    SgOverlay o;
    if (q->bytes != sizeof o) return FX_ARGUMENT;
    memcpy(&o, q->data, sizeof o);
    if (o.reserved || o.count > SG_BOXES_MAX) return FX_ARGUMENT;
    if (o.count) {
        if ((o.x & 1u) || (o.width & 1u) || !o.width || !o.height || o.width > sizeof paint.row || o.height > 256u ||
            (uint32_t)o.x + o.width > sg_camera.layer_width || (uint32_t)o.y + o.height > sg_camera.layer_height) return FX_BOUNDS;
        for (uint32_t i = 0; i < o.count; ++i) {
            const SgBox *b = &o.box[i];
            if (!b->width || !b->height || (uint32_t)b->x + b->width > o.width || (uint32_t)b->y + b->height > o.height) return FX_BOUNDS;
        }
    }
    const uint64_t was = sg_guard_enter();
    wanted = o;
    sg_guard_leave(was);
    atomic_store_explicit(&sg_ov_changed, 1u, memory_order_release);
    return FX_OK;
}
