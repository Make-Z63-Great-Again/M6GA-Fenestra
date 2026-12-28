/* Per-reader bounded rings so one stalled WLM or a broad stream never drains another
 * reader's events, and a DSID filter only queues keys that reader subscribed to. */
#include "services.h"
#include "recording_state.h"
#include "live_view.h"
#include "ms_addrs.h"
#include "core/power_status.h"
#include "port_camera_events.h"
#include "addrs.h"
#include "port_media.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

enum { HISTORY = 64, READERS = 16, FILTER_MAX = 32 };
typedef struct {
    _Atomic uint64_t token;
    uint64_t head, cursor;
    uint32_t gap;
    uint32_t filter_count;
    uint32_t filter[FILTER_MAX];
    FxZ63CameraEvent ring[HISTORY];
} Reader;
static Reader readers[READERS];
extern _Atomic uint32_t fx_z63_event_users;
static _Atomic uint32_t busy, gaps;
static uint64_t head __attribute__((unused));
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
    for (uint32_t i = 0; i < READERS; ++i) {
        Reader *r = &readers[i];
        if (!atomic_load_explicit(&r->token, memory_order_relaxed)) continue;
        if (kind == FX_Z63_EV_SETTING && r->filter_count) {
            uint32_t hit = 0;
            for (uint32_t j = 0; j < r->filter_count; ++j)
                if (r->filter[j] == key) { hit = 1; break; }
            if (!hit) continue;
        }
        r->ring[r->head % HISTORY] = (FxZ63CameraEvent){r->head + 1u, kind, session, key, value};
        ++r->head;
    }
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

/* Commits whose per-key values cannot be enumerated ask readers to resync. */
void fx_z63_events_invalidate(void)
{
    if (!atomic_load_explicit(&fx_z63_event_users, memory_order_acquire)) return;
    if (atomic_exchange_explicit(&busy, 1u, memory_order_acquire)) {
        atomic_fetch_add(&gaps, 1u);
        return;
    }
    atomic_fetch_add(&gaps, 1u);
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

static FxResult setting_filter(const FxServiceRequest *q, Reader *r)
{
    if (q->bytes < 4u || (q->bytes & 3u)) return FX_ARGUMENT;
    uint32_t count;
    memcpy(&count, q->data, sizeof(count));
    if (count > FILTER_MAX || q->bytes != 4u + 4u * count) return FX_ARGUMENT;
    uint32_t keys[FILTER_MAX];
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t key;
        memcpy(&key, q->data + 4u + 4u * i, sizeof(key));
        if (!key || key >= (uint32_t)EV_DS_KEY_MAX) return FX_ARGUMENT;
        keys[i] = key;
    }
    r->filter_count = count;
    for (uint32_t i = 0; i < count; ++i) r->filter[i] = keys[i];
    r->cursor = r->head;
    r->gap = atomic_load(&gaps);
    return FX_OK;
}

static FxResult read_event(Reader *r, uint32_t command, FxServiceReply *a)
{
    if (command == FX_Z63_EVENTS_SNAPSHOT) {
        r->gap = atomic_load(&gaps);
        r->cursor = r->head;
        const FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
        const FxZ63CameraSnapshot state = {r->head, take.session, take.phase, media_flags(), HISTORY,
                                            fx_z63_live_view(), (2u << FX_Z63_EV_LENS_OP) - 2u};
        memcpy(a->data, &state, sizeof(state));
        a->bytes = sizeof(state);
        return FX_OK;
    }
    if (command == FX_Z63_EVENTS_DISPLAY_GET) {
        FxZ63CameraDisplay d;
        const volatile uint8_t *evf = fw_view(Z63_DS_EVF_SELECTED, 1u);
        const volatile uint32_t *st = (const volatile uint32_t *)(const volatile void *)fw_view(EV_DISP_STATE, 4u);
        const volatile uint8_t *osd = fw_view(EV_OSD_BYTE, 1u);
        d.view = fx_z63_live_view();
        d.evf_selected = evf ? *evf : 0u;
        d.osd_ready = osd ? *osd : 0u;
        d.disp_state = st ? *st : 0u;
        memcpy(a->data, &d, sizeof(d));
        a->bytes = sizeof(d);
        return FX_OK;
    }
    if (command != FX_Z63_EVENTS_NEXT) return FX_ARGUMENT;
    if (r->gap != atomic_load(&gaps) || r->head - r->cursor > HISTORY) return FX_STALE;
    if (r->cursor == r->head) return FX_EMPTY;
    memcpy(a->data, &r->ring[r->cursor++ % HISTORY], sizeof(FxZ63CameraEvent));
    a->bytes = sizeof(FxZ63CameraEvent);
    return FX_OK;
}

static uint32_t setting_get(const FxServiceRequest *q, FxServiceReply *a)
{
    if (q->bytes != 4u) return FX_ARGUMENT;
    uint32_t key;
    memcpy(&key, q->data, sizeof(key));
    if (!key || key >= (uint32_t)EV_DS_KEY_MAX) return FX_ARGUMENT;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    const volatile uint32_t *site = (const volatile uint32_t *)(const volatile void *)fw_view(EV_DS_GETTER_SITE, 4u);
    if (!site || *site != (uint32_t)EV_DS_GETTER_WORD) return FX_STATE;
    typedef uint32_t (*GetFn)(uint32_t);
    uint32_t value = ((GetFn)(uintptr_t)EV_DS_GETTER)(key);
#else
    extern int fx_test_z63_ev_ds_get(uint32_t key, uint32_t *out);
    uint32_t value = 0u;
    if (!fx_test_z63_ev_ds_get(key, &value)) value = 0u;
#endif
    memcpy(a->data, &value, sizeof(value));
    a->bytes = sizeof(value);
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
    if (op == FX_RESOURCE_CALL && (!q || !a || q->arg[3] || q->arg[2] > UINT32_MAX ||
                                   ((uint32_t)q->arg[2] != FX_Z63_EVENTS_SETTING_GET &&
                                    (uint32_t)q->arg[2] != FX_Z63_EVENTS_SETTING_FILTER && q->bytes)))
        return FX_ARGUMENT;
    if (atomic_exchange_explicit(&busy, 1u, memory_order_acquire)) return FX_BUSY;
    FxResult result = op == FX_RESOURCE_ATTACH ? FX_BUDGET : FX_STALE;
    Reader *slot = 0;
    for (uint32_t i = 0; i < READERS; ++i) {
        Reader *r = &readers[i];
        const uint64_t current = atomic_load(&r->token);
        if (!current && !slot) slot = r;
        if (current != token) continue;
        if (op == FX_RESOURCE_ATTACH) {
            result = FX_OK;
        } else if ((uint32_t)q->arg[2] == FX_Z63_EVENTS_SETTING_GET) {
            result = setting_get(q, a);
        } else if ((uint32_t)q->arg[2] == FX_Z63_EVENTS_SETTING_FILTER) {
            result = setting_filter(q, r);
        } else {
            result = read_event(r, (uint32_t)q->arg[2], a);
        }
        slot = 0;
        break;
    }
    if (op == FX_RESOURCE_ATTACH && slot) {
        slot->head = 0;
        slot->cursor = 0;
        slot->filter_count = 0;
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
