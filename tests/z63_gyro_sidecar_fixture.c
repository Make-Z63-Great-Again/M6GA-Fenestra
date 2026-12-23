#include "gyro_bridge.h"
#include "port.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
int fx_test_z63_media_removed, fx_test_z63_video_file_dead;
uint64_t fx_test_z63_ticks = 24000000ULL;
static void later(uint32_t ms) { fx_test_z63_ticks += (uint64_t)ms * 24000u; }
/* The camera is idle again and has closed every file. */
static void stop_movie(void) {
    const uint64_t now = fx_test_z63_ticks;
    fx_test_z63_movie_state = 0u;
    later(2000u);
    for (uint32_t i = 0u; i < 32u; ++i) {
        fx_z63_gyro_video_closed(i);
        fx_z63_gyro_video_closed(1u << 16 | i);
    }
    fx_test_z63_ticks = now;
}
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
    fx_test_z63_ticks = 24000000ULL;
    memset(&host_port, 0, sizeof(host_port));
    stop_movie();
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

static uint8_t evr_block[0x1300];

/* n samples whose first axis is `mark`. */
static void sample(int16_t mark, uint32_t n) {
    memcpy(evr_block + 0x1210u, &mark, sizeof(mark));
    while (n--) (void)fx_z63_gyro_evr_hook((uint64_t)(uintptr_t)evr_block);
}

static void movie_open(const char *path) { fx_z63_gyro_note_video_open(path, 1); }

static void record(int16_t mark, uint32_t n, const char *path) {
    fx_test_z63_movie_state = 1u;
    movie_open(path);
    fx_test_z63_movie_state = 2u;
    sample(mark, n);
    stop_movie();
    sample(mark, 1u);
}

static uint32_t clip_get(FxZ63GyroClip *clip) {
    FxServiceReply reply;
    assert(call(FX_Z63_GYRO_CLIP_GET, 0, 0, &reply) == FX_OK);
    if (!reply.value[0]) { assert(reply.bytes == 0u); return 0u; }
    assert(reply.bytes == sizeof(*clip));
    memcpy(clip, reply.data, sizeof(*clip));
    return 1u;
}

/* Reads recording `id` to its end; every sample must carry `mark`. */
static uint32_t clip_read(uint32_t id, int16_t mark) {
    FxServiceReply reply;
    FxZ63GyroClipRequest request = { id, 48u };
    uint32_t total = 0u;
    for (;;) {
        assert(call(FX_Z63_GYRO_CLIP_SAMPLES, &request, sizeof(request), &reply) == FX_OK);
        uint32_t n = (uint32_t)reply.value[0];
        assert(reply.bytes == n * sizeof(FxZ63GyroSampleWire));
        if (!n) return total;
        for (uint32_t i = 0u; i < n; ++i) {
            FxZ63GyroSampleWire wire;
            memcpy(&wire, reply.data + i * sizeof(wire), sizeof(wire));
            assert(wire.v[0] == mark);
        }
        total += n;
    }
}

static FxResult clip_release(uint32_t id) {
    FxServiceReply reply;
    FxZ63GyroClipRequest request = { id, 0u };
    return call(FX_Z63_GYRO_CLIP_RELEASE, &request, sizeof(request), &reply);
}

static void test_recordings_stay_apart(void) {
    FxZ63GyroClip clip;
    FxServiceReply reply;
    reset_all();
    arm();
    attach();
    assert(!clip_get(&clip));
    fx_test_z63_movie_state = 1u;
    movie_open("A:\\DCIM\\100NV\\DSC_0001.~OV");
    fx_test_z63_movie_state = 2u;
    sample(11, 100u);
    assert(!clip_get(&clip));                       /* still being recorded */
    movie_open("B:\\DCIM\\100NV\\DSC_0001.~OV");     /* the second card */
    movie_open("A:\\MISC\\INDEX.DAT");
    stop_movie();
    record(22, 60u, "A:\\DCIM\\100NV\\DSC_0002.~EV");  /* begins before the first is read */
    assert(clip_get(&clip) && clip.samples == 100u && clip.dropped == 0u &&
           clip.tick_hz == 24000000u && clip.start_ticks == 24000000u);
    assert(strcmp(clip.path, "A:\\DCIM\\100NV\\DSC_0001.~OV") == 0);
    FxZ63GyroClipRequest wrong = { clip.id + 1u, 48u };
    assert(call(FX_Z63_GYRO_CLIP_SAMPLES, &wrong, sizeof(wrong), &reply) == FX_STALE);
    wrong.id = clip.id; wrong.max_samples = 49u;
    assert(call(FX_Z63_GYRO_CLIP_SAMPLES, &wrong, sizeof(wrong), &reply) == FX_ARGUMENT);
    assert(clip_read(clip.id, 11) == 100u);
    assert(clip_release(clip.id) == FX_OK && clip_release(clip.id) == FX_STALE);
    assert(clip_get(&clip) && clip.samples == 60u);
    assert(strcmp(clip.path, "A:\\DCIM\\100NV\\DSC_0002.~EV") == 0);
    assert(clip_release(clip.id) == FX_OK);         /* unread samples go with it */
    assert(!clip_get(&clip) && status_now().ring_count == 0u);

    /* A name from a start that recorded nothing does not reach the next one. */
    record(0, 0u, "A:\\DCIM\\100NV\\DSC_0003.~OV");
    fx_test_z63_movie_state = 2u;
    sample(33, 5u);
    stop_movie();
    assert(clip_get(&clip) && clip.samples == 0u && clip.start_ticks == UINT64_MAX);
    assert(clip_release(clip.id) == FX_OK);
    assert(clip_get(&clip) && clip.samples == 5u && clip.path[0] == '\0');

    /* Switching off forgets the recordings and their numbers. */
    uint32_t old = clip.id;
    fx_z63_gyro_set_enabled(&host_port, 0);
    fx_z63_gyro_set_enabled(&host_port, 1);
    assert(!clip_get(&clip) && clip_release(old) == FX_STALE);
}

static void test_too_many_recordings(void) {
    FxZ63GyroClip clip;
    char path[] = "A:\\DCIM\\100NV\\DSC_0000.~OV";
    reset_all();
    arm();
    attach();
    for (int16_t i = 0; i < 12; ++i) {
        path[17] = (char)('a' + i);
        record(i, 10u, path);
    }
    /* While another is recorded, all that were kept can be read, no more. */
    fx_test_z63_movie_state = 2u;
    sample(50, 10u);
    int16_t got = 0;
    while (clip_get(&clip)) {
        assert(clip_read(clip.id, got) == 10u && clip.path[17] == (char)('a' + got));
        assert(clip_release(clip.id) == FX_OK);
        ++got;
    }
    assert(got == 8);
    /* The one in progress has lost its start, so it is left out as a whole. */
    sample(50, 10u);
    stop_movie();
    assert(!clip_get(&clip));
    record(60, 10u, "A:\\DCIM\\100NV\\DSC_0060.~OV");
    assert(clip_get(&clip) && clip_read(clip.id, 60) == 10u);
}

static void test_full_buffer(void) {
    FxZ63GyroClip clip;
    reset_all();
    arm();
    attach();
    record(1, FX_Z63_GYRO_RING_CAP + 20u, "A:\\DCIM\\100NV\\DSC_0001.~OV");
    record(2, 7u, "A:\\DCIM\\100NV\\DSC_0002.~OV");
    assert(clip_get(&clip) && clip.samples == FX_Z63_GYRO_RING_CAP - 1u && clip.dropped == 21u);
    assert(clip_read(clip.id, 1) == clip.samples && clip_release(clip.id) == FX_OK);
    assert(clip_get(&clip) && clip.samples == 0u && clip.dropped == 7u &&
           clip.start_ticks == 24000000u);
}

static void test_close_without_the_handle(void) {
    FxServiceReply reply;
    FxZ63GyroFileOpen open;
    FxZ63GyroFileHandle any = { FX_Z63_GYRO_HANDLE_ANY, 0u };
    reset_all();
    arm();
    attach();
    assert(call(FX_Z63_GYRO_FILE_CLOSE, &any, sizeof(any), &reply) == FX_STALE);
    memset(&open, 0, sizeof(open));
    strcpy(open.path, "A:\\DCIM\\100NV\\DSC_0001.tmp");
    open.flags = 0x302u;
    assert(call(FX_Z63_GYRO_FILE_OPEN, &open, sizeof(open), &reply) == FX_OK);
    assert(call(FX_Z63_GYRO_FILE_CLOSE, &any, sizeof(any), &reply) == FX_OK && close_calls == 1u);
    assert(call(FX_Z63_GYRO_FILE_CLOSE, &any, sizeof(any), &reply) == FX_STALE && close_calls == 1u);
}

static FxZ63GyroTrace trace_now(void) {
    FxServiceReply reply;
    FxZ63GyroTrace trace;
    assert(call(FX_Z63_GYRO_TRACE, 0, 0, &reply) == FX_OK && reply.bytes == sizeof(trace));
    memcpy(&trace, reply.data, sizeof(trace));
    return trace;
}

/* The camera can make a video file in two ways. Both give the recording its
 * name, and only new videos do. */
static void test_both_ways_to_make_a_file(void) {
    FxZ63GyroClip clip;
    reset_all();
    arm();
    attach();
    FxZ63GyroTrace before = trace_now();
    fx_test_z63_movie_state = 1u;
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0001.NEV", 0x301u, 0, 5u);
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0001.MP4", 0x301u, 0, 6u);
    fx_test_z63_movie_state = 2u;
    sample(1, 5u);
    stop_movie();
    assert(clip_get(&clip) && clip.samples == 5u);
    assert(strcmp(clip.path, "A:\\DCIM\\100NV\\DSC_0001.NEV") == 0);
    assert(clip_release(clip.id) == FX_OK);
    FxZ63GyroTrace trace = trace_now();
    assert(trace.open_count == before.open_count + 2u && trace.state_count == before.state_count + 3u);
    assert(trace.revision == trace.open_count + trace.state_count);
    assert(trace.hook_calls[2] == before.hook_calls[2] + 5u);
    const FxZ63GyroTraceOpen *open = &trace.opens[before.open_count % FX_Z63_GYRO_TRACE_OPENS];
    assert(open->state == 1u && open->flags == 0x301u && open->result == 5u &&
           (open->kind & 7u) == (FX_Z63_GYRO_OPEN_NEW | FX_Z63_GYRO_OPEN_NAMED));
    assert(strcmp(open->path, "A:\\DCIM\\100NV\\DSC_0001.NEV") == 0);

    fx_test_z63_movie_state = 1u;
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0002.MOV", 0u, 1, 5u);
    fx_test_z63_movie_state = 2u;
    sample(2, 5u);
    stop_movie();
    assert(clip_get(&clip) && strcmp(clip.path, "A:\\DCIM\\100NV\\DSC_0002.MOV") == 0);
    assert(clip_release(clip.id) == FX_OK);

    /* Playback, a failed open and a file that is no video give no name. */
    before = trace_now();
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0002.MOV", 0u, 0, 5u);
    assert(trace_now().open_count == before.open_count);
    fx_test_z63_movie_state = 1u;
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0002.MOV", 0u, 0, 5u);
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0003.MOV", 0x301u, 0, UINT32_C(0x80000001));
    fx_z63_gyro_video_opened("A:\\NIKON\\X.LOG", 0x302u, 0, 5u);
    fx_test_z63_movie_state = 2u;
    sample(3, 5u);
    stop_movie();
    assert(clip_get(&clip) && clip.path[0] == '\0' && clip_release(clip.id) == FX_OK);
    trace = trace_now();
    assert(trace.open_count == before.open_count + 3u);

    /* Switched off, nothing is looked at. */
    fx_z63_gyro_set_enabled(&host_port, 0);
    fx_test_z63_movie_state = 1u;
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0004.MOV", 0x301u, 0, 5u);
    assert(trace_now().open_count == trace.open_count);
}

/* The button on the camera records without ever changing the movie state word:
 * only the files say when a recording begins and ends. */
static void test_files_alone(void) {
    FxZ63GyroClip clip;
    reset_all();
    arm();
    attach();
    sample(9, 3u);                                  /* live view */
    FxZ63GyroTrace before = trace_now();
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0001.NEV", 0x101u, 0, 0u);
    sample(1, 5u);
    fx_z63_gyro_video_opened("B:\\DCIM\\100NV\\DSC_0001.NEV", 0x101u, 0, 0x10000u);
    later(2000u);
    fx_z63_gyro_video_closed(7u);                   /* some other file */
    fx_z63_gyro_video_closed(0u);
    sample(1, 5u);
    assert(!clip_get(&clip) && trace_now().movie_state == 2u);
    fx_z63_gyro_video_closed(0x10000u);
    sample(9, 3u);
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0002.MOV", 0x101u, 0, 3u);
    sample(2, 4u);
    assert(clip_get(&clip) && clip.samples == 10u && clip_read(clip.id, 1) == 10u);
    assert(strcmp(clip.path, "A:\\DCIM\\100NV\\DSC_0001.NEV") == 0);
    assert(clip_release(clip.id) == FX_OK && !clip_get(&clip));
    /* The card goes away, and no close ever comes. */
    fx_test_z63_media_removed = 1;
    assert(clip_get(&clip) && clip.samples == 4u && clip_release(clip.id) == FX_OK);
    fx_test_z63_media_removed = 0;
    assert(trace_now().movie_state == 0u);
    FxZ63GyroTrace trace = trace_now();
    assert(trace.hook_calls[2] == before.hook_calls[2] + 14u && trace.state_count == before.state_count + 4u);
    assert(trace.opens[before.open_count % FX_Z63_GYRO_TRACE_OPENS].state == 0u &&
           (trace.opens[before.open_count % FX_Z63_GYRO_TRACE_OPENS].kind & FX_Z63_GYRO_OPEN_NAMED));
    /* Playback opens the same names, but makes no file. */
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0002.MOV", 0x1u, 0, 3u);
    assert(trace_now().movie_state == 0u);
    /* Closed while the switch was off. */
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0003.MOV", 0x101u, 0, 3u);
    fx_z63_gyro_set_enabled(&host_port, 0);
    fx_z63_gyro_video_closed(3u);
    fx_z63_gyro_set_enabled(&host_port, 1);
    assert(trace_now().movie_state == 0u && !clip_get(&clip));
}

/* The name is made, closed at once, and opened again to write. */
static void test_file_made_only_for_its_name(void) {
    FxZ63GyroClip clip;
    reset_all();
    arm();
    attach();
    uint32_t opens = trace_now().open_count;
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0001.MOV", 0x101u, 0, 0u);
    sample(1, 2u);
    later(50u);
    fx_z63_gyro_video_closed(0u);
    later(900u);
    sample(1, 3u);
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0001.~OV", 0x2u, 0, 4u);
    later(8000u);
    sample(1, 5u);
    assert(!clip_get(&clip));
    fx_z63_gyro_video_closed(4u);
    assert(clip_get(&clip) && clip.samples == 10u && clip_release(clip.id) == FX_OK);
    assert(strcmp(clip.path, "A:\\DCIM\\100NV\\DSC_0001.MOV") == 0);
    FxZ63GyroTrace trace = trace_now();
    assert(trace.opens[opens % FX_Z63_GYRO_TRACE_OPENS].kind >> FX_Z63_GYRO_OPEN_MS_SHIFT == 50u);
    assert(trace.opens[(opens + 1u) % FX_Z63_GYRO_TRACE_OPENS].kind >> FX_Z63_GYRO_OPEN_MS_SHIFT == 8000u);
    /* A later change to the finished video is no recording. */
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0001.MOV", 0x2u, 0, 4u);
    assert(trace_now().movie_state == 0u);
    fx_z63_gyro_video_closed(4u);

    /* A very short recording ends once the name does not come back... */
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0002.MOV", 0x101u, 0, 1u);
    sample(2, 2u);
    later(500u);
    fx_z63_gyro_video_closed(1u);
    assert(!clip_get(&clip));
    later(5100u);
    assert(clip_get(&clip) && clip.samples == 2u && clip_release(clip.id) == FX_OK);
    /* ...or as soon as another one begins. */
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0003.MOV", 0x101u, 0, 1u);
    sample(3, 2u);
    fx_z63_gyro_video_closed(1u);
    fx_z63_gyro_video_opened("A:\\DCIM\\100NV\\DSC_0004.MOV", 0x101u, 0, 1u);
    sample(4, 2u);
    assert(clip_get(&clip) && clip.samples == 2u && clip.path[21] == '3' && clip_release(clip.id) == FX_OK);
    /* A close that was never seen. */
    fx_test_z63_video_file_dead = 1;
    assert(!clip_get(&clip));
    later(5100u);
    assert(clip_get(&clip) && clip.path[21] == '4' && clip_release(clip.id) == FX_OK);
    fx_test_z63_video_file_dead = 0;
    assert(trace_now().movie_state == 0u);
}

int main(void) {
    test_file_made_only_for_its_name();
    test_files_alone();
    test_both_ways_to_make_a_file();
    test_recordings_stay_apart();
    test_too_many_recordings();
    test_full_buffer();
    test_close_without_the_handle();
    test_routing_and_raw_capture();
    test_file_primitives_and_publish();
    return 0;
}
