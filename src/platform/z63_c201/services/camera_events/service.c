/* One bounded history. A stalled WLM never drains another reader's events. */
#include "services.h"
#include "recording_state.h"
#include "live_view.h"
#include "ms_addrs.h"
#include "core/power_status.h"
#include "port_camera_events.h"
#include "port_media.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

enum { HISTORY = 64, READERS = 16 };
typedef struct {
    _Atomic uint64_t token;
    uint64_t cursor;
    uint32_t gap;
} Reader;
static Reader readers[READERS];
extern _Atomic uint32_t fx_z63_event_users;
static _Atomic uint32_t busy, gaps;
static uint64_t head;
static FxZ63CameraEvent history[HISTORY];
static uint32_t last_media, last_view, last_output, last_output_valid;
static uint64_t last_sample;
_Static_assert((unsigned)Z63_VIEW_PHOTO == FX_Z63_VIEW_PHOTO && (unsigned)Z63_VIEW_VIDEO == FX_Z63_VIEW_VIDEO,
               "live view codes");

static uint32_t media_flags(void)
{
    uint32_t power = power_status_holds();
    return (fx_port_media_removed() ? FX_Z63_MEDIA_LOST : 0u) |
           (fx_port_format_busy() ? FX_Z63_MEDIA_FORMAT_BUSY : 0u) |
           (power & PORT_POWER_HOLD_FILES ? FX_Z63_MEDIA_HOLD_FILES : 0u) |
           (power & PORT_POWER_HOLD_SETTINGS ? FX_Z63_MEDIA_HOLD_SETTINGS : 0u);
}

static void append(uint32_t kind, uint32_t session, uint32_t key, uint32_t value)
{
    history[head % HISTORY] = (FxZ63CameraEvent){head + 1u, kind, session, key, value};
    ++head;
}

/* Never wait for a worker from a native task. A missed publication invalidates cursors. */
void fx_z63_events_publish(uint32_t kind, uint32_t session, uint32_t key, uint32_t value)
{
    if (!atomic_load_explicit(&fx_z63_event_users, memory_order_acquire)) return;
    if (atomic_exchange_explicit(&busy, 1u, memory_order_acquire)) {
        atomic_fetch_add(&gaps, 1u);
        return;
    }
    append(kind, session, key, value);
    atomic_store_explicit(&busy, 0u, memory_order_release);
}

/* Loader task only. A lost card stops workers before they can necessarily poll again. */
static void tick(void)
{
    if (!atomic_load(&fx_z63_event_users)) return;
    uint64_t now = fw_ticks();
    if (now - last_sample < fw_rate() / 10u) return;
    last_sample = now;
    uint32_t media = media_flags(), view = fx_z63_live_view();
    if (atomic_exchange_explicit(&busy, 1u, memory_order_acquire)) return;
    if (media != last_media) append(FX_Z63_EV_MEDIA, 0u, last_media, media);
    if (view != last_view) append(FX_Z63_EV_VIEW, 0u, last_view, view);
    last_media = media;
    last_view = view;
    const volatile uint8_t *evf = fw_view(Z63_DS_EVF_SELECTED, 1u);
    if (evf) {
        uint32_t out = *evf ? 1u : 0u;
        if (last_output_valid && out != last_output) append(FX_Z63_EV_OUTPUT, 0u, last_output, out);
        last_output = out;
        last_output_valid = 1u;
    }
    atomic_store_explicit(&busy, 0u, memory_order_release);
}

static FxResult read_event(Reader *r, uint32_t command, FxServiceReply *a)
{
    if (command == FX_Z63_EVENTS_SNAPSHOT) {
        r->gap = atomic_load(&gaps);
        r->cursor = head;
        const FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
        const FxZ63CameraSnapshot state = {head, take.session, take.phase, media_flags(), HISTORY,
                                            fx_z63_live_view(), (2u << FX_Z63_EV_OUTPUT) - 2u};
        memcpy(a->data, &state, sizeof(state));
        a->bytes = sizeof(state);
        return FX_OK;
    }
    if (command != FX_Z63_EVENTS_NEXT) return FX_ARGUMENT;
    if (r->gap != atomic_load(&gaps) || head - r->cursor > HISTORY) return FX_STALE;
    if (r->cursor == head) return FX_EMPTY;
    memcpy(a->data, &history[r->cursor++ % HISTORY], sizeof(FxZ63CameraEvent));
    a->bytes = sizeof(FxZ63CameraEvent);
    return FX_OK;
}

static void stop(void)
{
    for (uint32_t i = 0; i < READERS; ++i)
        if (atomic_exchange(&readers[i].token, 0u)) atomic_fetch_sub(&fx_z63_event_users, 1u);
}

static FxResult events(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                       const FxServiceRequest *q, FxServiceReply *a)
{
    if (!token || !owner || !owner->owner || !owner->generation) return FX_ARGUMENT;
    if ((token >> 48) != owner->owner || (uint32_t)(token >> 16) != owner->generation) return FX_STALE;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        for (uint32_t i = 0; i < READERS; ++i) {
            uint64_t expected = token;
            if (atomic_compare_exchange_strong(&readers[i].token, &expected, 0u)) {
                atomic_fetch_sub(&fx_z63_event_users, 1u);
                break;
            }
        }
        return FX_OK;
    }
    if (op != FX_RESOURCE_ATTACH && op != FX_RESOURCE_CALL) return FX_ARGUMENT;
    if (op == FX_RESOURCE_CALL && (!q || !a || q->bytes || q->arg[3] || q->arg[2] > UINT32_MAX))
        return FX_ARGUMENT;
    if (atomic_exchange_explicit(&busy, 1u, memory_order_acquire)) return FX_BUSY;
    FxResult result = op == FX_RESOURCE_ATTACH ? FX_BUDGET : FX_STALE;
    Reader *slot = 0;
    for (uint32_t i = 0; i < READERS; ++i) {
        Reader *r = &readers[i];
        const uint64_t current = atomic_load(&r->token);
        if (!current && !slot) slot = r;
        if (current != token) continue;
        result = op == FX_RESOURCE_ATTACH ? FX_OK : read_event(r, (uint32_t)q->arg[2], a);
        slot = 0;
        break;
    }
    if (op == FX_RESOURCE_ATTACH && slot) {
        slot->cursor = head;
        slot->gap = atomic_load(&gaps);
        if (!atomic_fetch_add(&fx_z63_event_users, 1u)) {
            last_media = media_flags();
            last_view = fx_z63_live_view();
        }
        atomic_store(&slot->token, token);
        result = FX_OK;
        /* A master-off sweep may have run between the common guard and publication. */
        if (!fx_z63_port_master_on()) {
            if (atomic_exchange(&slot->token, 0u)) atomic_fetch_sub(&fx_z63_event_users, 1u);
            result = FX_INTERRUPTED;
        }
    }
    atomic_store_explicit(&busy, 0u, memory_order_release);
    return result;
}

static const FxZ63ModuleService service = {.shared = events, .stop = stop};
FX_Z63_REGISTER_SERVICE(service, tick);
