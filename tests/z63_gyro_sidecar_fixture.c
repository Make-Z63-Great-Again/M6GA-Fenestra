#include "gyro_bridge.h"
#include "port.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_media_error;
int fx_test_z63_boot_card_ready;
static uint32_t route_word = UINT32_C(0x17c5eae7);
static char opened[128], removed[128], renamed_from[128], renamed_to[128];
static uint32_t open_calls, write_calls, close_calls, remove_calls, rename_calls;
static int32_t open_result = 7;
static uint32_t write_result, close_result, rename_result;
static uint32_t file_length;
static char file_bytes[512];

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
int fx_z63_item51_master(const FxZ63Item51 *state) { (void)state; return 1; }
uint32_t fx_test_z63_gyro_route_word(void) { return route_word; }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
char *fx_strchr(const char *s, int c) { return strchr(s, c); }
int fx_strcmp(const char *a, const char *b) { return strcmp(a, b); }

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{
    (void)flags; (void)attributes;
    ++open_calls;
    for (uint32_t i = 0u; i < sizeof(opened); ++i) {
        opened[i] = path[i];
        if (!path[i]) break;
    }
    return open_result;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *done, void *arg)
{
    (void)fd; (void)arg;
    ++write_calls;
    if (write_result) return write_result;
    assert(file_length + bytes <= sizeof(file_bytes));
    memcpy(file_bytes + file_length, data, bytes);
    file_length += bytes;
    if (done) *done = bytes;
    return 0u;
}
uint32_t fx_card_boot_close(void *context, int32_t fd)
{
    (void)context; (void)fd;
    ++close_calls; return close_result;
}
uint32_t fx_z63_journal_native_remove(const char *path)
{
    ++remove_calls;
    for (uint32_t i = 0u; i < sizeof(removed); ++i) {
        removed[i] = path[i];
        if (!path[i]) break;
    }
    return 0u;
}
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to)
{
    ++rename_calls;
    for (uint32_t i = 0u; i < sizeof(renamed_from); ++i) {
        renamed_from[i] = from[i];
        renamed_to[i] = to[i];
        if (!from[i] && !to[i]) break;
    }
    return rename_result;
}

static FxPlatformOwner owner = {
    .owner = 71u, .generation = 1u, .capabilities = FX_SDK_BINDING,
};
static uint64_t cookie;

static FxResult call(uint32_t command, const void *data, uint32_t bytes,
                     FxServiceReply *reply) {
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.arg[2] = command;
    request.bytes = bytes;
    if (bytes) memcpy(request.data, data, bytes);
    memset(reply, 0, sizeof(*reply));
    return fx_z63_gyro_resource(0, FX_RESOURCE_CALL, 0, &owner, cookie,
                                &cookie, &request, reply);
}

static FxZ63GyroStatus status_now(void) {
    FxServiceReply reply;
    assert(call(FX_Z63_GYRO_STATUS_V2, 0, 0, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63GyroStatus));
    FxZ63GyroStatus status;
    memcpy(&status, reply.data, sizeof(status));
    return status;
}

static void reset_all(void) {
    memset(&host_port, 0, sizeof(host_port));
    fx_test_z63_movie_state = 0u;
    route_word = UINT32_C(0x17c5eae7);
    open_calls = write_calls = close_calls = remove_calls = rename_calls = 0u;
    open_result = 7;
    write_result = close_result = rename_result = 0u;
    file_length = 0u;
    opened[0] = removed[0] = renamed_from[0] = renamed_to[0] = '\0';
    fx_z63_gyro_init(&host_port);
    memset(&owner, 0, sizeof(owner));
    owner.owner = 71u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    cookie = 0u;
}

static void arm(void) {
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    assert(fx_z63_gyro_route_set(&host_port, 1) == 0);
    assert(atomic_load(&host_port.gyro.route_installed) == 1u);
    assert(atomic_load(&fx_z63_gyro_hook_armed) == 1u);
}

static void attach(void) {
    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    assert(fx_z63_gyro_resource(0, FX_RESOURCE_ATTACH, 0, &owner, 0x7171u,
                                &cookie, &request, &reply) == FX_OK);
    assert(cookie == 0x7171u);
}

static void test_routing_and_raw_capture(void) {
    reset_all();
    fx_test_z63_movie_state = 2u;
    uint8_t evr[0x1300];
    memset(evr, 0, sizeof(evr));
    uint16_t axes[6] = { (uint16_t)-100, 200, (uint16_t)-300, 1, 2, 3 };
    memcpy(evr + 0x1210u, axes, sizeof(axes));
    assert(fx_z63_gyro_evr_hook((uint64_t)(uintptr_t)evr) == UINT64_C(0x41025488));
    assert(atomic_load(&host_port.gyro.capturing) == 0u);
    assert(fx_z63_gyro_route_set(&host_port, 1) < 0);
    arm();
    assert(fx_z63_gyro_evr_hook((uint64_t)(uintptr_t)evr) == UINT64_C(0x41025488));
    assert(atomic_load(&host_port.gyro.capturing) == 1u);
    assert(atomic_load(&host_port.gyro.samples) == 1u);
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0001.~OV", 1);
    assert(atomic_load(&host_port.gyro.path_captured) == 1u);

    attach();
    FxZ63GyroStatus status = status_now();
    assert(status.enabled == 1u && status.app_ready == 1u &&
           status.route_installed == 1u && status.hook_armed == 1u);
    assert(status.samples == 1u && status.ring_count == 1u &&
           status.tick_hz == 24000000u && status.path_sequence != 0u);

    FxServiceReply reply;
    assert(call(FX_Z63_GYRO_VIDEO_PATH, 0, 0, &reply) == FX_OK);
    assert(reply.bytes == 260u);
    assert(strcmp((const char *)reply.data, "A:\\DCIM\\100NV\\DSC_0001.~OV") == 0);

    FxZ63GyroReadRequest read = { 12u, 0u };
    assert(call(FX_Z63_GYRO_SAMPLE_READ, &read, sizeof(read), &reply) == FX_OK);
    assert(reply.value[0] == 1u && reply.bytes == sizeof(FxZ63GyroSampleWire));
    FxZ63GyroSampleWire sample;
    memcpy(&sample, reply.data, sizeof(sample));
    assert(sample.ticks == 24000000u && sample.v[0] == -100 &&
           sample.v[1] == 200 && sample.v[2] == -300);
    assert(call(FX_Z63_GYRO_SAMPLE_READ, &read, sizeof(read), &reply) == FX_OK);
    assert(reply.value[0] == 0u && reply.bytes == 0u);
}

static void test_file_primitives_and_publish(void) {
    reset_all();
    attach();
    FxServiceReply reply;
    FxZ63GyroFileOpen open;
    memset(&open, 0, sizeof(open));
    strcpy(open.path, "A:\\DCIM\\100NV\\DSC_0001.tmp");
    open.flags = 0x302u;
    assert(call(FX_Z63_GYRO_FILE_OPEN, &open, sizeof(open), &reply) == FX_INTERRUPTED);
    assert(open_calls == 0u);

    fx_z63_gyro_mark_app_ready(&host_port);
    assert(call(FX_Z63_GYRO_FILE_OPEN, &open, sizeof(open), &reply) == FX_OK);
    assert((uint32_t)reply.value[0] == 7u && open_calls == 1u);
    assert(strcmp(opened, open.path) == 0);
    FxZ63GyroFileWrite write;
    memset(&write, 0, sizeof(write));
    write.handle = 7u;
    write.bytes = 4u;
    memcpy(write.data, "test", 4u);
    assert(call(FX_Z63_GYRO_FILE_WRITE, &write, sizeof(write), &reply) == FX_OK);
    assert((uint32_t)reply.value[0] == 0u && write_calls == 1u &&
           file_length == 4u && memcmp(file_bytes, "test", 4u) == 0);
    FxZ63GyroFileHandle handle = { 7u, 0u };
    assert(call(FX_Z63_GYRO_FILE_CLOSE, &handle, sizeof(handle), &reply) == FX_OK);
    assert(close_calls == 1u && (uint32_t)reply.value[0] == 0u);
    FxZ63GyroFilePath path_file;
    memset(&path_file, 0, sizeof(path_file));
    strcpy(path_file.path, "A:\\DCIM\\100NV\\DSC_0001.gcsv");
    assert(call(FX_Z63_GYRO_FILE_REMOVE, &path_file, sizeof(path_file), &reply) == FX_OK);
    assert(remove_calls == 1u && strcmp(removed, path_file.path) == 0);
    FxZ63GyroFileRename rename_file;
    memset(&rename_file, 0, sizeof(rename_file));
    strcpy(rename_file.from, open.path);
    strcpy(rename_file.to, path_file.path);
    assert(call(FX_Z63_GYRO_FILE_RENAME, &rename_file, sizeof(rename_file), &reply) == FX_OK);
    assert(rename_calls == 1u && strcmp(renamed_to, path_file.path) == 0);

    FxZ63GyroPublish published;
    memset(&published, 0, sizeof(published));
    published.clips_done = 2u;
    published.rows = 12u;
    published.recording = 1u;
    published.last_error = 0u;
    published.open_rc = 0u;
    published.write_rc = 0u;
    published.close_rc = 0u;
    published.commit_rc = 0u;
    published.video_start_events = 3u;
    published.video_end_events = 2u;
    published.path_captured = 4u;
    published.last_movie_state = 2u;
    published.last_live = 1u;
    assert(call(FX_Z63_GYRO_PUBLISH, &published, sizeof(published), &reply) == FX_OK);
    uint32_t legacy[4];
    assert(call(FX_Z63_GYRO_STATUS, 0, 0, &reply) == FX_OK);
    assert(reply.bytes == sizeof(legacy));
    memcpy(legacy, reply.data, sizeof(legacy));
    assert(legacy[0] == 2u && legacy[1] == 12u && legacy[2] == 1u && legacy[3] == 0u);
    uint32_t diag[16];
    fx_z63_gyro_debug_snapshot(&host_port, diag);
    assert(diag[4] == 0u && diag[6] == 3u && diag[7] == 2u && diag[9] == 12u);
}

int main(void) {
    test_routing_and_raw_capture();
    test_file_primitives_and_publish();
    return 0;
}
