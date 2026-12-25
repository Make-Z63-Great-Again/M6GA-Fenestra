#include "grid.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

static _Atomic uint32_t photo_sel = GRID_OFF;
static _Atomic uint32_t video_sel = GRID_OFF;

static int valid_sel(uint32_t v)
{
    return v < GRID_COUNT || v == GRID_OFF;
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
    } else if (op != GRID_STATUS || q->bytes) {
        return FX_ARGUMENT;
    }
    const GridStatus st = {
        .photo = atomic_load_explicit(&photo_sel, memory_order_acquire),
        .video = atomic_load_explicit(&video_sel, memory_order_acquire),
        .reason = reason,
        .reserved = 0u
    };
    memcpy(a->data, &st, sizeof(st));
    a->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

void fx_grid_stop(void)
{
    atomic_store_explicit(&photo_sel, GRID_OFF, memory_order_release);
    atomic_store_explicit(&video_sel, GRID_OFF, memory_order_release);
}
