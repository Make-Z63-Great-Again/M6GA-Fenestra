#define FX_Z63_RECORD_HOST 1
#include "../src/platform/z63_c201/record_session.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_rec_file_type, fx_test_z63_rec_size;
uint32_t fx_test_z63_media_error;
int fx_test_z63_boot_card_ready;
int fx_z63_port_media_removed(void) { return 0; }
void fx_z63_port_media_latch(FxZ63PortState *state, uint32_t error) { (void)state; (void)error; }
void fx_z63_port_card_io_rejected(void) {}
uint32_t fx_z63_media_stock_remount(const void *context) { (void)context; return 0u; }
int32_t fx_z63_stock_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{ (void)path; (void)flags; (void)attributes; return -1; }
uint32_t fx_z63_stock_journal_native_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg)
{ (void)fd; (void)data; (void)bytes; (void)done; (void)arg; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_journal_native_remove(const char *path) { (void)path; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_open(const char *path, int32_t *directory)
{ (void)path; if (directory) *directory = -1; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_next(int32_t directory, void *entry)
{ (void)directory; (void)entry; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_directory_close(int32_t directory) { (void)directory; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_pixel_card_rename(const char *from, const char *to)
{ (void)from; (void)to; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_card_mkdir(const char *path) { (void)path; return UINT32_C(0x80000001); }
uint32_t fx_z63_stock_card_seek64(int32_t fd, int64_t offset, uint32_t whence, uint64_t *position)
{ (void)fd; (void)offset; (void)whence; if (position) *position = 0u; return UINT32_C(0x80000001); }

uint64_t fx_z63_movie_stock_open(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3) {
    (void)a0; (void)a1; (void)a2; (void)a3;
    return UINT64_MAX;
}
uint64_t fx_z63_movie_stock_stop(void) { return 0u; }
uint32_t fx_z63_movie_stock_flush(uint32_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_close(uint64_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_write(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_media_stock_xlate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_thermal_stock_sample(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}
uint64_t fx_z63_thermal_stock_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0u;
}

static uint32_t stock_movie_state;
uintptr_t fx_z63_record_host_movie = (uintptr_t)&stock_movie_state;
static uint32_t releases, prores_drains, drained_state;

uint64_t fx_z63_record_stock_release(void) { return ++releases; }

/* Strong override of the ProRes weak hook: the release route calls it after
 * the stock release and without holding video_lock. */
static int lock_stuck;
void fx_z63_prores_stop_drained(FxZ63PortState *port, uint32_t movie) {
    assert(port == &host_port);
    assert(atomic_load(&port->video_lock) == (lock_stuck ? 1u : 0u));
    drained_state = movie;
    ++prores_drains;
}

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }

static uint64_t release(void) {
    return fx_z63_record_release(0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u);
}

static FxResult call(FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                     uint32_t op, const void *data, uint32_t bytes, FxServiceReply *reply) {
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    memset(reply, 0, sizeof(*reply));
    request.arg[2] = op;
    request.bytes = bytes;
    if (data) memcpy(request.data, data, bytes);
    return fx_z63_record_resource(FX_RESOURCE_CALL, owner, token, cookie, &request, reply);
}

/* Every ordinary recording ends here. */
static void test_release(void) {
    memset(&host_port, 0, sizeof(host_port));
    fx_z63_record_session_init(&host_port.record);
    fx_z63_item51_init(&host_port.item51);
    stock_movie_state = 5u;
    uint32_t epoch = atomic_load(&host_port.movie_trace.session_epoch);
    assert(release() == 1u && releases == 1u);
    assert(prores_drains == 1u && drained_state == 5u);
    assert(atomic_load(&host_port.movie_trace.session_epoch) == epoch + 1u);
    assert(atomic_load(&host_port.video_lock) == 0u);

    /* A lock that never comes free: stock still releases, nothing else moves. */
    lock_stuck = 1;
    atomic_store(&host_port.video_lock, 1u);
    assert(release() == 2u && prores_drains == 2u);
    assert(atomic_load(&host_port.movie_trace.session_epoch) == epoch + 1u);
    assert(atomic_load(&host_port.video_lock) == 1u);
    atomic_store(&host_port.video_lock, 0u);
    lock_stuck = 0;

    atomic_store(&host_port.record.phase, FX_Z63_RECORD_ACTIVE);
    assert(fx_z63_record_active());
    assert(release() == 3u);
    assert(atomic_load(&host_port.movie_trace.session_epoch) == epoch + 1u);
    atomic_store(&host_port.record.phase, FX_Z63_RECORD_IDLE);
    assert(!fx_z63_record_active());
}

/* An existing plugin still attaches and publishes; the Port keeps nothing. */
static void test_binding(void) {
    memset(&host_port, 0, sizeof(host_port));
    FxPlatformOwner owner = {.owner = 0x51u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    const uint64_t token = UINT64_C(0x0051000100000001);
    uint64_t cookie = 0u;
    FxServiceReply reply;
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &owner, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == token);
    assert(fx_z63_record_resource(FX_RESOURCE_ATTACH, &owner, token, &cookie, 0, 0) == FX_BUSY);

    FxZ63RecordStatus status;
    assert(call(&owner, token, &cookie, FX_Z63_RECORD_STATUS, 0, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(status));
    memcpy(&status, reply.data, sizeof(status));
    assert(status.phase == FX_Z63_RECORD_IDLE && status.active == 0u && status.revision == 1u);

    FxZ63RecordPolicySet policy;
    memset(&policy, 0xa5, sizeof(policy));
    policy.expected_revision = 99u;
    assert(call(&owner, token, &cookie, FX_Z63_RECORD_POLICY, &policy,
                sizeof(policy), &reply) == FX_STALE);
    policy.expected_revision = 1u;
    assert(call(&owner, token, &cookie, FX_Z63_RECORD_POLICY, &policy,
                sizeof(policy) - 1u, &reply) == FX_ARGUMENT);
    FxZ63PortState before;
    memcpy(&before, &host_port, sizeof(before));
    assert(call(&owner, token, &cookie, FX_Z63_RECORD_POLICY, &policy,
                sizeof(policy), &reply) == FX_OK);
    assert(reply.value[0] == 2u);
    atomic_store(&before.record_hook.revision, 2u);
    assert(memcmp(&before, &host_port, sizeof(before)) == 0);

    assert(call(&owner, token, &cookie, FX_Z63_RECORD_BEGIN, 0, 0u, &reply) == FX_CAPABILITY);
    assert(call(&owner, token, &cookie, FX_Z63_RECORD_STOP, 0, 0u, &reply) == FX_OK);
    assert(call(&owner, token, &cookie, 9u, 0, 0u, &reply) == FX_ARGUMENT);
    assert(call(&owner, token + 1u, &cookie, FX_Z63_RECORD_STATUS, 0, 0u, &reply) == FX_STALE);
    assert(fx_z63_record_resource(FX_RESOURCE_PANIC, &owner, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == token);
    assert(fx_z63_record_resource(FX_RESOURCE_DETACH, &owner, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u);
}

int main(void) {
    test_release();
    test_binding();
    return 0;
}
