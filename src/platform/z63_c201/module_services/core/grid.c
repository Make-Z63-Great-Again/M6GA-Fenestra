#include "grid.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

static _Atomic uint32_t photo_sel = GRID_OFF;
static _Atomic uint32_t video_sel = GRID_OFF;

/* Extension rows match Nikon Z6III C2.01 stock menu ordering in d16/g17:
 * Photo stock (5): 3x3(0), 4x4(1), 5:4(4), 1:1(6), 16:9(7)
 * Video stock (7): 3x3(0), 4x4(1), 2.35:1(2), 1.85:1(3), 4:3(5), 1:1(6), 90%(8) */
static const uint8_t k_photo_is_ext[GRID_COUNT] = {0u, 0u, 1u, 1u, 0u, 1u, 0u, 0u, 1u};
static const uint8_t k_video_is_ext[GRID_COUNT] = {0u, 0u, 0u, 0u, 1u, 0u, 0u, 1u, 0u};

static int valid_sel(uint32_t v)
{
    return v < GRID_COUNT || v == GRID_OFF;
}

int fx_grid_is_extension(uint32_t mode, uint32_t value)
{
    if (mode > 1u || value >= GRID_COUNT) return 0;
    return mode ? k_video_is_ext[value] != 0u : k_photo_is_ext[value] != 0u;
}

void fx_grid_select_from_menu(uint32_t mode, uint32_t value)
{
    if (mode > 1u || value >= GRID_COUNT || !fx_grid_is_unlocked()) return;
    _Atomic uint32_t *sel = mode ? &video_sel : &photo_sel;
    uint32_t previous = atomic_load_explicit(sel, memory_order_acquire);
    /* A late menu callback must not undo STOP's GRID_OFF. */
    if (previous < GRID_COUNT)
        (void)atomic_compare_exchange_strong_explicit(sel, &previous, value, memory_order_release, memory_order_relaxed);
}

int fx_grid_override(uint32_t mode, uint32_t *out_value)
{
    if (mode > 1u || !out_value) return 0;
    const uint32_t v = atomic_load_explicit(mode ? &video_sel : &photo_sel, memory_order_acquire);
    if (v >= GRID_COUNT) return 0;
    *out_value = v;
    return 1;
}

FxResult fx_grid_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    const uint32_t reason = fx_grid_place();
    if (op == GRID_SET) {
        GridSet set;
        if (q->bytes != sizeof(set)) return FX_ARGUMENT;
        memcpy(&set, q->data, sizeof(set));
        if (!valid_sel(set.photo) || !valid_sel(set.video)) return FX_ARGUMENT;
        if (reason != GRID_READY) return FX_STATE;
        atomic_store_explicit(&photo_sel, set.photo, memory_order_release);
        atomic_store_explicit(&video_sel, set.video, memory_order_release);
    } else if (op == GRID_SET_UNLOCK) {
        GridUnlock u;
        if (q->bytes != sizeof(u)) return FX_ARGUMENT;
        memcpy(&u, q->data, sizeof(u));
        if (u.reserved || u.enable > 1u || !valid_sel(u.photo) || !valid_sel(u.video))
            return FX_ARGUMENT;
        if (reason != GRID_READY) return FX_STATE;
        if (!u.enable) {
            (void)fx_grid_set_unlock(0);
            atomic_store_explicit(&photo_sel, GRID_OFF, memory_order_release);
            atomic_store_explicit(&video_sel, GRID_OFF, memory_order_release);
        } else {
            uint32_t ps = u.photo < GRID_COUNT ? u.photo : fx_grid_read_stock(0u);
            uint32_t vs = u.video < GRID_COUNT ? u.video : fx_grid_read_stock(1u);
            if (ps >= GRID_COUNT) ps = 0u;
            if (vs >= GRID_COUNT) vs = 0u;
            atomic_store_explicit(&photo_sel, ps, memory_order_release);
            atomic_store_explicit(&video_sel, vs, memory_order_release);
            if (!fx_grid_set_unlock(1)) return FX_BUDGET;
        }
    } else if (op != GRID_STATUS || q->bytes) {
        return FX_ARGUMENT;
    }
    const GridStatus st = {
        .photo = atomic_load_explicit(&photo_sel, memory_order_acquire),
        .video = atomic_load_explicit(&video_sel, memory_order_acquire),
        .reason = reason,
        .unlocked = fx_grid_is_unlocked() ? 1u : 0u
    };
    memcpy(a->data, &st, sizeof(st));
    a->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

void fx_grid_stop(void)
{
    (void)fx_grid_set_unlock(0);
    atomic_store_explicit(&photo_sel, GRID_OFF, memory_order_release);
    atomic_store_explicit(&video_sel, GRID_OFF, memory_order_release);
}
