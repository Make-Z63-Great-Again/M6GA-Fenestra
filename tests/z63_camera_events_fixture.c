/* Exercise the real directory service and recorder together, without firmware or files. */
#include <assert.h>
#include <string.h>
#define FX_Z63_SERVICE_BINDING FX_Z63_EVENTS_BINDING
#define FX_Z63_SERVICE_VERSION FX_Z63_EVENTS_VERSION
#include "../src/platform/z63_c201/services/camera_events/service.c"

_Atomic uint32_t fx_port_media_lost, fx_port_format_state;
extern _Atomic uint32_t fx_z63_recording_word;
static uint32_t pipeline = 2u, samples;
static uint8_t screen = 1u, movie;
static uint64_t now;
static int master = 1;
int fx_z63_port_master_on(void) { return master; }
uint64_t fx_test_ticks(void) { return now; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    ++samples;
    if (at == Z63_GRID_MODE_ADDR && bytes == 1u) return &movie;
    if (at == Z63_DS_SHOOTING_SCREEN && bytes == 1u) return &screen;
    if (at == Z63_DS_PIPE_STATE && bytes == 4u) return (const uint8_t *)&pipeline;
    return 0;
}
void power_status_read(PowerReading *p) { *p = (PowerReading){PORT_POWER_BATTERY, 5u, 1u}; }
int fx_test_z63_ev_ds_get(uint32_t key, uint32_t *out) { *out = key ^ 0x5a5au; return 1; }

static FxPlatformOwner a = {.owner = 3, .generation = 7}, b = {.owner = 4, .generation = 9};
static FxServiceReply reply;
static uint64_t key(FxPlatformOwner *owner) {
    return ((uint64_t)owner->owner << 48) | ((uint64_t)owner->generation << 16) | 1u;
}
static FxResult request(FxPlatformOwner *o, uint32_t cmd) {
    FxServiceRequest q = {.arg = {0u, 0u, cmd}};
    memset(&reply, 0, sizeof(reply));
    return service.shared(FX_RESOURCE_CALL, o, key(o), &q, &reply);
}
static FxZ63CameraSnapshot snapshot(FxPlatformOwner *o) {
    FxZ63CameraSnapshot s;
    assert(request(o, FX_Z63_EVENTS_SNAPSHOT) == FX_OK && reply.bytes == sizeof(s));
    memcpy(&s, reply.data, sizeof(s));
    return s;
}
static FxZ63CameraEvent take(FxPlatformOwner *o, uint32_t kind, uint32_t session) {
    FxZ63CameraEvent e;
    assert(request(o, FX_Z63_EVENTS_NEXT) == FX_OK && reply.bytes == sizeof(e));
    memcpy(&e, reply.data, sizeof(e));
    assert(e.kind == kind && e.session == session);
    return e;
}

int main(void) {
    tick();
    fx_z63_events_publish(FX_Z63_EV_SETTING, 0, 1, 1);
    assert(!samples && !head);
    assert(events(FX_RESOURCE_ATTACH, &a, key(&a), 0, 0) == FX_OK);
    assert(events(FX_RESOURCE_ATTACH, &b, key(&b), 0, 0) == FX_OK);
    assert(events(FX_RESOURCE_ATTACH, &a, key(&a), 0, 0) == FX_OK && fx_z63_event_users == 2);
    assert(events(FX_RESOURCE_PANIC, &b, key(&a), 0, 0) == FX_STALE);
    uint64_t original = key(&a);
    ++a.generation;
    assert(events(FX_RESOURCE_CALL, &a, original, 0, 0) == FX_STALE);
    --a.generation;
    assert(request(&a, 99u) == FX_ARGUMENT);
    FxZ63CameraSnapshot first = snapshot(&a);
    assert(first.view == FX_Z63_VIEW_PHOTO && snapshot(&b).sequence == 0u);
    assert(first.kinds_mask & (1u << FX_Z63_EV_SWITCH));
    uint32_t rejected = fx_z63_recording_begin();
    fx_z63_recording_resolve(rejected, 1, 0, 0);
    uint32_t session = fx_z63_recording_begin();
    uint32_t ticket = fx_z63_recording_word;
    fx_z63_recording_created(ticket);
    fx_z63_recording_opened(session, 1);
    fx_z63_recording_opened(session, 1);
    fx_z63_recording_opened(session, 2);
    fx_z63_recording_resolve(session, 1, 1, 3);
    fx_z63_events_publish(FX_Z63_EV_SPLIT, session, 0, 8);
    fx_z63_recording_stopped();
    uint32_t other = fx_z63_recording_begin();
    fx_z63_recording_created(ticket); /* A delayed create cannot belong to the next take. */
    fx_z63_recording_finish(session);
    fx_z63_recording_finish(fx_z63_recording_aborting());
    for (int i = 0; i < 2; ++i) {
        FxPlatformOwner *o = i ? &b : &a;
        assert(take(o, FX_Z63_EV_PREPARE, rejected).sequence == 1);
        take(o, FX_Z63_EV_REJECT, rejected);
        take(o, FX_Z63_EV_PREPARE, session);
        take(o, FX_Z63_EV_FILE_CREATE, session);
        assert(take(o, FX_Z63_EV_WRITER_OPEN, session).value == 1);
        assert(take(o, FX_Z63_EV_WRITER_OPEN, session).value == 3);
        assert(take(o, FX_Z63_EV_ACTIVE, session).key == 3);
        assert(take(o, FX_Z63_EV_SPLIT, session).value == 8);
        take(o, FX_Z63_EV_DRAIN, session);
        take(o, FX_Z63_EV_IDLE, session);
        take(o, FX_Z63_EV_PREPARE, other);
        take(o, FX_Z63_EV_ABORT, other);
        take(o, FX_Z63_EV_IDLE, other);
        assert(request(o, FX_Z63_EVENTS_NEXT) == FX_EMPTY);
    }
    for (unsigned n = 0; n <= HISTORY; ++n) {
        fx_z63_events_publish(FX_Z63_EV_SETTING, 0, 42, n);
        assert(take(&a, FX_Z63_EV_SETTING, 0).value == n);
    }
    assert(request(&b, FX_Z63_EVENTS_NEXT) == FX_STALE);
    assert(snapshot(&b).phase == FX_Z63_TAKE_IDLE);
    busy = 1;
    fx_z63_events_publish(FX_Z63_EV_PHOTO_PASS, 0, 1, 0);
    assert(request(&a, FX_Z63_EVENTS_NEXT) == FX_BUSY);
    busy = 0;
    assert(request(&a, FX_Z63_EVENTS_NEXT) == FX_STALE && request(&b, FX_Z63_EVENTS_NEXT) == FX_STALE);
    assert(snapshot(&a).sequence == snapshot(&b).sequence);
    movie = 1;
    fx_port_format_state = 1;
    now += fw_rate(); tick();
    assert(take(&b, FX_Z63_EV_MEDIA, 0).value == FX_Z63_MEDIA_FORMAT_BUSY);
    assert(take(&b, FX_Z63_EV_VIEW, 0).value == FX_Z63_VIEW_VIDEO);
    screen = 0;
    fx_port_format_state = 0;
    fx_port_media_lost = 1;
    assert(power_status_attach(1u) == FX_OK);
    FxServiceRequest floor = {.bytes = sizeof(PortPowerFloor), .data = {10}};
    assert(power_status_call(1u, PORT_POWER_FLOOR, &floor, &reply) == FX_OK);
    now += fw_rate(); tick();
    assert(take(&b, FX_Z63_EV_MEDIA, 0).value == (FX_Z63_MEDIA_LOST | FX_Z63_MEDIA_HOLD_SETTINGS | FX_Z63_MEDIA_HOLD_FILES));
    assert(take(&b, FX_Z63_EV_VIEW, 0).value == FX_Z63_VIEW_UNKNOWN);
    assert(request(&b, FX_Z63_EVENTS_NEXT) == FX_EMPTY);
    assert(events(FX_RESOURCE_PANIC, &b, key(&b), 0, 0) == FX_OK);
    assert(request(&b, FX_Z63_EVENTS_NEXT) == FX_STALE);
    for (uint32_t j = 1; j <= READERS; ++j) {
        FxResult result = events(FX_RESOURCE_ATTACH, &a, key(&a) + j, 0, 0);
        assert(result == (j == READERS ? FX_BUDGET : FX_OK));
    }
    assert(events(FX_RESOURCE_DETACH, &a, key(&a), 0, 0) == FX_OK);
    service.stop();
    assert(!fx_z63_event_users && request(&a, FX_Z63_EVENTS_NEXT) == FX_STALE);
    master = 0;
    assert(events(FX_RESOURCE_ATTACH, &a, key(&a), 0, 0) == FX_INTERRUPTED && !fx_z63_event_users);
    return 0;
}
