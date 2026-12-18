#include "video_controls.h"
#include "port.h"
#include "prores.h"
#include "prores_writer_routes.h"
#include "fenestra_memory.h"

#define MONITOR_VOLUME_KEY UINT32_C(0x03000f33)
#define MONITOR_VOLUME_BIT (1u << Z63_VIDEO_MONITOR_VOLUME)
#define PRORES_BIT (1u << Z63_VIDEO_PRORES_422)
#define NRAW_QUALITY_KEY UINT32_C(0x05000f55)
#define NRAW_QUALITY_BIT (1u << Z63_VIDEO_NRAW_BITRATE)
#define NRAW_QUALITY_MAX 1u

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
extern void fx_z63_video_native_monitor(uint32_t active);

#if defined(__aarch64__)
#define MOVIE_STATE (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0))
#define MONITOR_DISPATCH (*(const volatile int32_t *)(uintptr_t)UINT64_C(0xa03ab97c8))
#define MONITOR_ACK (*(const volatile int32_t *)(uintptr_t)UINT64_C(0xa03ab97e8))
#define MONITOR_ACTIVE (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03ab983c))
#define MONITOR_APPLIED (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03ab9840))
#else
extern uint32_t fx_test_z63_movie_state;
extern int32_t fx_test_z63_monitor_dispatch, fx_test_z63_monitor_ack;
extern uint32_t fx_test_z63_monitor_active, fx_test_z63_monitor_applied;
#define MOVIE_STATE fx_test_z63_movie_state
#define MONITOR_DISPATCH fx_test_z63_monitor_dispatch
#define MONITOR_ACK fx_test_z63_monitor_ack
#define MONITOR_ACTIVE fx_test_z63_monitor_active
#define MONITOR_APPLIED fx_test_z63_monitor_applied
#endif

typedef struct {
    uint32_t volume, mon_readable, mon_writable;
    uint32_t grade, pr_readable, pr_writable;
    uint32_t nraw, nw_readable, nw_writable;
    uint32_t readable, writable, observed;
} VideoView;

static int admitted(FxZ63PortState *port, FxPlatformOwner *owner)
{
    return atomic_load_explicit(&owner->phase, memory_order_acquire) == FX_OWNER_RUNNING &&
        !(atomic_load_explicit(&port->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP) &&
        fx_z63_port_admits_modules();
}

static int read_monitor(uint32_t *volume)
{
    return fx_z63_video_native_get(MONITOR_VOLUME_KEY, volume) == 1u && *volume <= Z63_VIDEO_MONITOR_MAX;
}

/* The stock G2 N-RAW tier is a two-value scalar (0/1) behind the same pair of
 * native accessors the volume path uses. */
static int read_nraw(uint32_t *value)
{
    return fx_z63_video_native_get(NRAW_QUALITY_KEY, value) == 1u && *value <= NRAW_QUALITY_MAX;
}

static int can_set_monitor(void)
{
    return MOVIE_STATE == 0u && MONITOR_ACTIVE == 1u && MONITOR_DISPATCH > 0 && MONITOR_ACK > 0;
}

/* fx_z63_record_active() only reports the ACTIVE phase whose three stock
 * fields still match, so ARMED, STOPPING, FAULT, a bound lease, a BEGIN that
 * already asked the stock path and the reserve/release window all slip
 * through it. The session block itself is the authority here: any phase other
 * than IDLE, a pending request or a bound lease keeps the tier read-only. */
static int record_busy(FxZ63PortState *port)
{
    if (atomic_load_explicit(&port->record.phase, memory_order_acquire) != FX_Z63_RECORD_IDLE)
        return 1;
    if (atomic_load_explicit(&port->record.requested, memory_order_acquire))
        return 1;
    return atomic_load_explicit(&port->record.bound, memory_order_acquire) != 0u;
}

/* Unlike the monitor path the tier has no output stage, but it must not move
 * while a stock recording or a Fenestra record lease is active. */
static int can_set_nraw(FxZ63PortState *port)
{
    return MOVIE_STATE == 0u && !record_busy(port);
}

static int video_view(FxZ63PortState *port, uint32_t movie, VideoView *view)
{
    uint32_t volume = 0u, grade = 0u, pr_readable = 0u, pr_writable = 0u;
    view->volume = 0u;
    view->mon_readable = read_monitor(&volume) ? MONITOR_VOLUME_BIT : 0u;
    view->mon_writable = movie == 0u && can_set_monitor() ? view->mon_readable : 0u;
    if (view->mon_readable) view->volume = volume;
    /* A dead ProRes getter hides only the ProRes row; the headphone volume
     * keeps its own readiness and stays writable on an idle camera. */
    if (!fx_z63_prores_read(port, &grade, &pr_readable, &pr_writable, movie, 1)) {
        grade = 0u;
        pr_readable = 0u;
        pr_writable = 0u;
    }
    view->grade = grade;
    view->pr_readable = pr_readable ? PRORES_BIT : 0u;
    view->pr_writable = pr_writable ? PRORES_BIT : 0u;
    uint32_t nraw = 0u;
    view->nw_readable = read_nraw(&nraw) ? NRAW_QUALITY_BIT : 0u;
    view->nw_writable = can_set_nraw(port) ? view->nw_readable : 0u;
    view->nraw = view->nw_readable ? nraw : 0u;
    view->readable = view->mon_readable | view->pr_readable | view->nw_readable;
    view->writable = view->mon_writable | view->pr_writable | view->nw_writable;
    view->observed = view->readable | (view->writable << 1) | ((view->volume & 31u) << 8) |
        ((movie ? 1u : 0u) << 16) | ((view->grade & 3u) << 20) |
        ((port->prores_captured ? 1u : 0u) << 24) | ((view->nraw & 1u) << 26);
    return 1;
}

/* CALL refuses a busy lock with FX_BUSY; DETACH/PANIC and the record release
 * hook must not drop their one restoration attempt, so they spin briefly. */
static int video_spin_lock(FxZ63PortState *port)
{
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&port->video_lock, 1u, memory_order_acquire)) {
        if (++spins >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

static FxResult bump_revision(FxZ63PortState *port, uint32_t observed)
{
    if (!port->video_revision || observed != port->video_observed) {
        if (port->video_revision == UINT32_MAX) return FX_BUDGET;
        ++port->video_revision;
        port->video_observed = observed;
    }
    return FX_OK;
}

static void make_status(FxZ63PortState *port, const VideoView *view, FxServiceReply *reply)
{
    Z63VideoStatus status = {.revision = port->video_revision,
                             .readable = view->readable, .writable = view->writable};
    if (view->mon_readable) status.value[Z63_VIDEO_MONITOR_VOLUME] = (uint8_t)view->volume;
    if (view->pr_readable) status.value[Z63_VIDEO_PRORES_422] = (uint8_t)view->grade;
    if (view->nw_readable) status.value[Z63_VIDEO_NRAW_BITRATE] = (uint8_t)view->nraw;
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = sizeof(status);
}

static FxResult apply_monitor(FxZ63PortState *port, FxPlatformOwner *owner,
                              const Z63VideoSet *set, const VideoView *view)
{
    if (!view->mon_readable) return FX_IO;
    if (!view->mon_writable || !can_set_monitor()) return FX_BUSY;
    if (set->value == view->volume && MONITOR_APPLIED == view->volume) return FX_OK;
    if (port->video_revision == UINT32_MAX) return FX_BUDGET;
    ++port->video_revision;
    if (!admitted(port, owner)) return FX_INTERRUPTED;
    if (!can_set_monitor()) return FX_BUSY;
    uint32_t volume = view->volume;
    if (set->value != volume) {
        if (fx_z63_video_native_set(MONITOR_VOLUME_KEY, set->value) != 1u) return FX_IO;
        if (!read_monitor(&volume) || volume != set->value) return FX_INTEGRITY;
    }
    if (!admitted(port, owner)) return FX_INTERRUPTED;
    if (!can_set_monitor()) return FX_BUSY;
    /* The stock menu reapplies the output level from the just-written setting. */
    fx_z63_video_native_monitor(1u);
    return MONITOR_APPLIED == set->value && read_monitor(&volume) && volume == set->value
        ? FX_OK : FX_INTEGRITY;
}

static FxResult apply_nraw(FxZ63PortState *port, FxPlatformOwner *owner,
                           const Z63VideoSet *set, const VideoView *view)
{
    if (!view->nw_readable) return FX_IO;
    if (!view->nw_writable || !can_set_nraw(port)) return FX_BUSY;
    if (set->value == view->nraw) return FX_OK; /* already at the requested tier */
    if (port->video_revision == UINT32_MAX) return FX_BUDGET;
    ++port->video_revision;
    if (!admitted(port, owner)) return FX_INTERRUPTED;
    if (!can_set_nraw(port)) return FX_BUSY;
    uint32_t value = view->nraw;
    if (fx_z63_video_native_set(NRAW_QUALITY_KEY, set->value) != 1u) {
        /* A failed setter may still have moved the stock key; put the original
         * tier back before reporting the failure. */
        if (read_nraw(&value) && value != view->nraw)
            (void)fx_z63_video_native_set(NRAW_QUALITY_KEY, view->nraw);
        return FX_IO;
    }
    if (!read_nraw(&value) || value != set->value) {
        (void)fx_z63_video_native_set(NRAW_QUALITY_KEY, view->nraw);
        return FX_INTEGRITY;
    }
    return FX_OK;
}

static FxResult access_video(FxZ63PortState *port, FxPlatformOwner *owner, uint64_t token,
                             const Z63VideoSet *set, FxServiceReply *reply)
{
    if (!admitted(port, owner)) return FX_INTERRUPTED;
    /* Complete any deferred restore (recording drain or a DETACH that could
     * not take the lock) before publishing a new view. */
    fx_z63_prores_service_locked(port);
    const uint32_t movie = MOVIE_STATE;
    VideoView view;
    if (!video_view(port, movie, &view)) return FX_STATE;
    FxResult result = bump_revision(port, view.observed);
    if (result != FX_OK) return result;
    if (!set) {
        make_status(port, &view, reply);
        return FX_OK;
    }
    if (set->expected_revision != port->video_revision) return FX_STALE;
    if (set->control == Z63_VIDEO_MONITOR_VOLUME) {
        result = apply_monitor(port, owner, set, &view);
        if (result == FX_OK && video_view(port, movie, &view))
            (void)bump_revision(port, view.observed);
        return result;
    }
    if (set->control == Z63_VIDEO_NRAW_BITRATE) {
        result = apply_nraw(port, owner, set, &view);
        if (result == FX_OK && video_view(port, movie, &view))
            (void)bump_revision(port, view.observed);
        return result;
    }
    if (set->control != Z63_VIDEO_PRORES_422) return FX_CAPABILITY;
    if (!view.pr_readable) return FX_IO;
    if (movie != 0u) return FX_BUSY;
    if (!view.pr_writable) return FX_CAPABILITY;
    if (port->prores_captured &&
        (port->prores_owner != (uintptr_t)owner ||
         (token && port->prores_token && token != port->prores_token))) return FX_BUSY;
    result = fx_z63_prores_apply(port, set->value, movie, 1);
    if (result != FX_OK) return result;
    if (port->prores_captured) {
        port->prores_owner = (uintptr_t)owner;
        port->prores_token = token;
    }
    if (!video_view(port, movie, &view)) return FX_STATE;
    return bump_revision(port, view.observed);
}

FxResult fx_z63_video_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                               uint64_t *cookie, const FxServiceRequest *request, FxServiceReply *reply)
{
    (void)cookie;
    FxZ63PortState *port = fx_z63_port_state();
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (!port) return FX_OK;
        if (!video_spin_lock(port)) {
            /* A service call still owns the state. Queue the requester's
             * identity in an empty slot only; the next lock holder verifies
             * it before retiring. A full queue stays BUSY so the Core keeps
             * the lease for a retry. */
            return fx_z63_prores_retire_queue(port, owner, token) ? FX_OK : FX_BUSY;
        }
        FxResult restored = FX_OK;
        if (port->prores_captured && port->prores_owner == (uintptr_t)owner &&
            !(token && port->prores_token && token != port->prores_token)) {
            restored = fx_z63_prores_restore(port, MOVIE_STATE);
            if (restored != FX_OK) {
                /* Deferred (still recording) or a partial native write: the
                 * lease stays with its owner until a retry restores it. */
                port->prores_pending = 1u;
                atomic_store_explicit(&port->prores_deferred, 1u,
                                      memory_order_release);
                if (restored == FX_BUSY) restored = FX_OK;
            }
        }
        atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
        return restored;
    }
    if (op == FX_RESOURCE_ATTACH) return FX_OK;
    if (op != FX_RESOURCE_CALL || !request || !reply || request->arg[3]) return FX_ARGUMENT;
    if (!owner || !(owner->capabilities & FX_SDK_BINDING)) return FX_CAPABILITY;
    Z63VideoSet set;
    const Z63VideoSet *change = 0;
    if (request->arg[2] == Z63_VIDEO_SET) {
        if (request->bytes != sizeof(set)) return FX_ARGUMENT;
        memcpy(&set, request->data, sizeof(set));
        if (set.control >= Z63_VIDEO_CONTROL_COUNT) return FX_ARGUMENT;
        if (set.control != Z63_VIDEO_MONITOR_VOLUME && set.control != Z63_VIDEO_PRORES_422 &&
            set.control != Z63_VIDEO_NRAW_BITRATE)
            return FX_CAPABILITY;
        if (!set.expected_revision) return FX_ARGUMENT;
        if (set.control == Z63_VIDEO_MONITOR_VOLUME && set.value > Z63_VIDEO_MONITOR_MAX)
            return FX_ARGUMENT;
        if (set.control == Z63_VIDEO_PRORES_422 && set.value >= 4u) return FX_ARGUMENT;
        if (set.control == Z63_VIDEO_NRAW_BITRATE && set.value > NRAW_QUALITY_MAX)
            return FX_ARGUMENT;
        change = &set;
    } else if (request->arg[2] != Z63_VIDEO_STATUS || request->bytes) {
        return FX_ARGUMENT;
    }
    if (!port) return FX_STATE;
    if (atomic_exchange_explicit(&port->video_lock, 1u, memory_order_acquire)) return FX_BUSY;
    FxResult result = access_video(port, owner, token, change, reply);
    atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
    return result;
}
