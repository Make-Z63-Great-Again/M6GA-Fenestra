#include "highlight_metering.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

static _Atomic int32_t extra, last_camera, last_total;
static _Atomic uint32_t updates;

static int32_t within(int32_t value, int32_t limit) { return value > limit ? limit : value < -limit ? -limit : value; }

int32_t fx_highlight_value(int32_t camera, int32_t per_sixth)
{
    const int32_t more = atomic_load_explicit(&extra, memory_order_acquire);
    int32_t total = camera;
    if (per_sixth <= 0) return camera;
    /* a value that is out of the range already is not ours to judge */
    const int32_t limit = fx_highlight_limits.total_max * per_sixth;
    if (more && camera >= -limit && camera <= limit) total = within(camera + more * per_sixth, limit);
    atomic_store_explicit(&last_camera, camera / per_sixth, memory_order_relaxed);
    atomic_store_explicit(&last_total, total / per_sixth, memory_order_relaxed);
    atomic_fetch_add_explicit(&updates, 1u, memory_order_release);
    return total;
}

FxResult fx_highlight_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    HighlightStatus status = {.reason = fx_highlight_place(), .extra_max = fx_highlight_limits.extra_max,
                              .total_max = fx_highlight_limits.total_max};
    if (op == HIGHLIGHT_SET) {
        HighlightSet set;
        if (q->bytes != sizeof(set)) return FX_ARGUMENT;
        memcpy(&set, q->data, sizeof(set));
        if (set.reserved || set.extra > status.extra_max || set.extra < -status.extra_max) return FX_ARGUMENT;
        if (status.reason != HIGHLIGHT_READY) {
            /* A missing route must not leave an old offset on the remaining routes. */
            if (!set.extra) fx_highlight_stop();
            return FX_STATE;
        }
        atomic_store_explicit(&extra, set.extra, memory_order_release);
    } else if (op != HIGHLIGHT_STATUS || q->bytes) return FX_ARGUMENT;
    status.extra = atomic_load_explicit(&extra, memory_order_acquire);
    status.updates = atomic_load_explicit(&updates, memory_order_acquire);
    status.camera = atomic_load_explicit(&last_camera, memory_order_relaxed);
    status.total = atomic_load_explicit(&last_total, memory_order_relaxed);
    fx_highlight_selected(&status.photo, &status.video);
    memcpy(a->data, &status, sizeof(status));
    a->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

void fx_highlight_stop(void) { atomic_store_explicit(&extra, 0, memory_order_release); }
