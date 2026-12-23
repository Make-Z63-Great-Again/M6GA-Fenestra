#include "movie_trace_bridge.h"
#include "port_drive.h"
#include "port.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static FxZ63PortState host_port;
static FxZ63RecordSession host_record;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_rec_file_type;
uint32_t fx_test_z63_rec_size;
uint32_t fx_test_z63_media_error;
static int feature_enabled = 1;
static int media_removed;
static uint32_t rejected_calls, latched_errors;
static uint32_t gyro_note_calls;
static uint32_t stock_write_calls, stock_open_calls, stock_close_calls;
static uint32_t stock_flush_calls, stock_stop_calls;
static uint32_t stock_sample_calls, stock_event_calls;
static uint32_t last_flush_handle;
static uint32_t stop_result = 0x55u;
static uint32_t stock_remount_result;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_record; }
void *fx_memset(void *dst, int value, size_t bytes) { return memset(dst, value, bytes); }
void *fx_memcpy(void *dst, const void *src, size_t bytes) { return memcpy(dst, src, bytes); }
void *fx_memmove(void *dst, const void *src, size_t bytes) { return memmove(dst, src, bytes); }
int fx_memcmp(const void *left, const void *right, size_t bytes) {
    return memcmp(left, right, bytes);
}
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    return port == &host_port && feature_enabled && id && strcmp(id, "gyro_gcsv") == 0;
}
int fx_z63_port_media_removed(void) { return media_removed; }
int fx_test_z63_boot_card_ready;
void fx_z63_port_card_io_rejected(void) { ++rejected_calls; }
void fx_z63_port_media_latch(FxZ63PortState *port, uint32_t error) {
    (void)port;
    latched_errors = error;
}
void fx_z63_port_media_reinsert(FxZ63PortState *port) { (void)port; }
void fx_z63_port_merge_early_media(FxZ63PortState *port) { (void)port; }
static uint32_t opened_flags, opened_result;
static int opened_stream;
void fx_z63_gyro_video_opened(const char *path, uint32_t flags, int stream, uint32_t result) {
    assert(path);
    opened_flags = flags; opened_stream = stream; opened_result = result;
    ++gyro_note_calls;
}

static uint32_t gyro_closed = UINT32_MAX;
void fx_z63_gyro_video_closed(uint32_t handle) { gyro_closed = handle; }

uint64_t fx_z63_movie_stock_write(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_write_calls;
    return 0u;
}
uint64_t fx_z63_movie_stock_open(uint64_t path, uint64_t flags, uint64_t mode,
                                 uint64_t create) {
    (void)path; (void)flags; (void)mode;
    ++stock_open_calls;
    (void)create;
    return (uint64_t)stock_open_calls;
}
uint64_t fx_z63_movie_stock_close(uint64_t handle) {
    (void)handle; ++stock_close_calls; return 0u;
}
uint32_t fx_z63_movie_stock_flush(uint32_t handle) {
    ++stock_flush_calls; last_flush_handle = handle; return 0u;
}
uint64_t fx_z63_movie_stock_stop(void) { ++stock_stop_calls; return stop_result; }
uint64_t fx_z63_thermal_stock_sample(uint64_t out, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_sample_calls;
    if (out) {
        int16_t *p = (int16_t *)(uintptr_t)out;
        p[0] = 58; p[1] = 55; p[2] = 60; p[3] = 70;
    }
    return 1u;
}
uint64_t fx_z63_thermal_stock_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_event_calls; return 0x10u;
}
uint64_t fx_z63_media_stock_xlate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return a0 ? FX_Z63_MEDIA_SUSPENDED : 0u;
}
uint32_t fx_z63_media_stock_remount(const void *context) {
    (void)context; return stock_remount_result;
}
static char boot_drive = 'A';
char fx_z63_boot_drive(void) { return boot_drive; }
static char seen[2][64];
static void see(uint32_t i, const char *p) {
    uint32_t n = 0u;
    while (p[n] && n < 63u) { seen[i][n] = p[n]; ++n; }
    seen[i][n] = 0;
}
static int saw(uint32_t i, const char *p) {
    uint32_t n = 0u;
    while (p[n] && seen[i][n] == p[n]) ++n;
    return p[n] == seen[i][n];
}
int32_t fx_z63_stock_journal_native_open(const char *p, uint32_t f, uint32_t a) {
    see(0u, p); (void)f; (void)a; return 7;
}
uint32_t fx_z63_stock_journal_native_write(int32_t fd, const void *d, uint32_t n,
                                           uint32_t *done, void *arg) {
    (void)fd; (void)d; (void)arg; if (done) *done = n; return 0u;
}
uint32_t fx_z63_stock_journal_native_remove(const char *p) { see(0u, p); return 0u; }
uint32_t fx_z63_stock_directory_open(const char *p, int32_t *d) { see(0u, p); *d = 3; return 0u; }
uint32_t fx_z63_stock_directory_next(int32_t d, void *e) { (void)d; (void)e; return 0u; }
uint32_t fx_z63_stock_directory_close(int32_t d) { (void)d; return 0u; }
uint32_t fx_z63_stock_pixel_card_rename(const char *a, const char *b) {
    see(0u, a); see(1u, b); return 0u;
}
uint32_t fx_z63_stock_card_mkdir(const char *p) { see(0u, p); return 0u; }
uint32_t fx_z63_stock_card_seek64(int32_t fd, int64_t off, uint32_t w, uint64_t *pos) {
    (void)fd; (void)off; (void)w; if (pos) *pos = 99u; return 0u;
}

static FxPlatformOwner owner = {
    .owner = 61u, .generation = 1u, .capabilities = FX_SDK_BINDING,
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
    return fx_z63_movie_trace_resource(FX_RESOURCE_CALL, &owner, cookie,
                                       &cookie, &request, reply);
}

static FxZ63MovieTraceStatus status_now(void) {
    FxServiceReply reply;
    assert(call(FX_Z63_MOVIE_TRACE_STATUS, 0, 0u, &reply) == FX_OK);
    assert(reply.bytes == sizeof(FxZ63MovieTraceStatus));
    FxZ63MovieTraceStatus status;
    memcpy(&status, reply.data, sizeof(status));
    return status;
}

static void reset_all(void) {
    if (cookie) {
        FxServiceRequest detach;
        FxServiceReply reply;
        memset(&detach, 0, sizeof(detach));
        (void)fx_z63_movie_trace_resource(
            FX_RESOURCE_DETACH, &owner, cookie, &cookie, &detach, &reply);
    }
    memset(&host_port, 0, sizeof(host_port));
    memset(&host_record, 0, sizeof(host_record));
    fx_test_z63_movie_state = 1u;
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 2u;
    fx_test_z63_media_error = 0u;
    feature_enabled = 1;
    media_removed = 0;
    rejected_calls = latched_errors = gyro_note_calls = 0u;
    stock_write_calls = stock_open_calls = stock_close_calls = 0u;
    stock_flush_calls = stock_stop_calls = 0u;
    stock_sample_calls = stock_event_calls = 0u;
    stock_remount_result = 0u;
    memset(&owner, 0, sizeof(owner));
    owner.owner = 61u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    cookie = 0u;
    host_port.fenestra_gate_enforced = 1u;
    atomic_store_explicit(&host_port.app_ready, 1u, memory_order_release);
    fx_z63_item51_init(&host_port.item51);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    FxServiceRequest request;
    FxServiceReply reply;
    memset(&request, 0, sizeof(request));
    assert(fx_z63_movie_trace_resource(FX_RESOURCE_ATTACH, &owner, 0x6161u,
                                       &cookie, &request, &reply) == FX_OK);
    assert(cookie == 0x6161u);
}

static FxZ63MovieTraceSet base_set(void) {
    FxZ63MovieTraceSet set;
    memset(&set, 0, sizeof(set));
    set.revision = status_now().revision;
    set.track_mask = 3u;
    set.thermal_armed = 1u;
    set.thermal_profile = 0u;
    set.thermal_state = 0u;
    set.thermal_peak_c = (int16_t)(-32768);
    set.thermal_last_c = (int16_t)(-32768);
    set.watermark_limit = 1000u;
    return set;
}

static void test_service_and_mechanical_hooks(void) {
    reset_all();
    FxZ63MovieTraceStatus status = status_now();
    assert(status.revision == 1u && status.writable == 1u && status.recording == 1u);
    assert(status.movie_state == 1u && status.file_type == 2u &&
           status.rec_size == 2u && status.tier == 3u);

    FxServiceReply reply;
    FxZ63MovieTraceSet set = base_set();
    set.revision = 0u;
    assert(call(FX_Z63_MOVIE_TRACE_SET, &set, sizeof(set), &reply) == FX_STALE);
    set.revision = status.revision;
    set.watermark_limit = 1000u;
    assert(call(FX_Z63_MOVIE_TRACE_SET, &set, sizeof(set), &reply) == FX_OK);
    status = status_now();
    assert(status.revision == 2u && status.track_mask == 3u &&
           status.thermal_armed == 1u && status.watermark_limit == 1000u);

    uint64_t path = (uint64_t)(uintptr_t)"A:\\DCIM\\100NV\\DSC_0001.MOV";
    assert(fx_z63_movie_open_gate(path, 0, 0, 1u) == 1u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);
    assert(gyro_note_calls == 1u && opened_stream && opened_result == 1u);
    uint64_t jpg = (uint64_t)(uintptr_t)"A:\\DCIM\\100NV\\DSC_0001.JPG";
    assert(!((uint32_t)fx_z63_movie_open_gate(jpg, 0x301u, 0x20u, 0u) >> 31));
    assert(gyro_note_calls == 2u && !opened_stream && opened_flags == 0x301u);
    uint64_t txt = (uint64_t)(uintptr_t)"A:\\DCIM\\README.TXT";
    (void)fx_z63_movie_open_gate(txt, 0, 0, 0u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);
    uint64_t nev = (uint64_t)(uintptr_t)"A:\\DCIM\\100NV\\DSC_0002.NEV";
    (void)fx_z63_movie_open_gate(nev, 0, 0, 1u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 2u);

    FxZ63MovieTraceCommand cmd = {1u, 0u, 0u, 0u};
    assert(call(FX_Z63_MOVIE_TRACE_COMMAND, &cmd, sizeof(cmd), &reply) == FX_OK);
    status = status_now();
    assert(status.flush_requested == 1u && status.flush_done == 0u);
    assert(fx_z63_movie_write_gate(1u, 0, 0x200u, 0, 0, 0, 0, 0) == 0u);
    status = status_now();
    assert(stock_write_calls == 1u && status.writes == 1u && status.bytes_lo == 0x200u);
    assert(stock_flush_calls == 2u && status.flush_claimed == 1u &&
           status.flush_done == 1u);

    cmd.flush_request = 0u;
    cmd.stop_request = 1u;
    assert(call(FX_Z63_MOVIE_TRACE_COMMAND, &cmd, sizeof(cmd), &reply) == FX_OK);
    fx_z63_movie_trace_tick(&host_port);
    status = status_now();
    assert(stock_stop_calls == 1u && status.stop_started == 1u &&
           status.stop_result == stop_result && status.tick == 1u);

    assert(fx_z63_movie_close_gate(1u) == 0u);
    status = status_now();
    assert(stock_close_calls == 1u && status.handle_count == 1u);
    assert(call(FX_Z63_MOVIE_TRACE_CLEAR, 0, 0u, &reply) == FX_OK);
    status = status_now();
    assert(status.track_mask == 0u && status.thermal_armed == 0u &&
           status.watermark_limit == 0u);
}

/* Button recordings leave the movie request word at 0: the open file counts. */
static void test_open_movie_file_is_a_recording(void) {
    reset_all();
    fx_test_z63_movie_state = 0u;
    for (uint32_t h = 0u; h < 30u; ++h) fx_z63_item51_file_closed(h);
    assert(!fx_z63_item51_record_busy());
    uint64_t mov = (uint64_t)(uintptr_t)"A:\\DCIM\\100NZ6_3\\DSC_0436.MOV";
    (void)fx_z63_movie_open_gate(mov, 0u, 0, 0u);         /* playback */
    assert(!fx_z63_item51_record_busy());
    uint32_t h = (uint32_t)fx_z63_movie_open_gate(mov, 0x101u, 0, 0u);
    assert(fx_z63_item51_record_busy());
    (void)fx_z63_movie_open_gate((uint64_t)(uintptr_t)"A:\\DCIM\\DSC_0436.WAV", 0x101u, 0, 0u);
    (void)fx_z63_movie_close_gate(h + 1u);
    assert(fx_z63_item51_record_busy());
    (void)fx_z63_movie_close_gate(h);
    assert(!fx_z63_item51_record_busy());
    h = (uint32_t)fx_z63_movie_open_gate((uint64_t)(uintptr_t)"B:\\DCIM\\DSC_0437.N~V", 2u, 0, 0u);
    assert(!fx_z63_item51_record_busy());
    const char *names[] = {"B:\\X.NEV", "B:\\X.mp4", "B:\\X.~EV", "B:\\X.~OV", "B:\\X.~P4"};
    for (uint32_t i = 0u; i < 5u; ++i) {
        fx_z63_item51_file_opened(names[i], 2u, 0u, 0x10000u + i);
        assert(fx_z63_item51_record_busy());
        fx_z63_item51_file_closed(0x10000u + i);
        assert(!fx_z63_item51_record_busy());
    }
    /* A missed close: the handle now belongs to another file. */
    fx_z63_item51_file_opened("A:\\X.MOV", 0x101u, 0u, 0u);
    assert(fx_z63_item51_record_busy());
    fx_z63_item51_file_opened("A:\\X.NEF", 0x101u, 0u, 0u);
    assert(!fx_z63_item51_record_busy());
    /* A missed close: the file object is no longer in use. */
    fx_z63_item51_file_opened("B:\\X.MOV", 0x101u, 0u, 0x1001du);
    assert(!fx_z63_item51_record_busy());
    /* Handles that are not handles, and more files than there are slots. */
    fx_z63_item51_file_opened("B:\\X.MOV", 0x101u, 0u, 0x20000u);
    fx_z63_item51_file_opened("B:\\X.MOV", 0x101u, 0u, 30u);
    assert(!fx_z63_item51_record_busy());
    for (uint32_t i = 0u; i < 12u; ++i) fx_z63_item51_file_opened("A:\\X.MOV", 1u, 0u, i);
    for (uint32_t i = 0u; i < 12u; ++i) fx_z63_item51_file_closed(i);
    assert(!fx_z63_item51_record_busy());
}

static void test_thermal_observations_do_not_enforce_policy(void) {
    reset_all();
    FxZ63MovieTraceSet set = base_set();
    assert(call(FX_Z63_MOVIE_TRACE_SET, &set, sizeof(set), &(FxServiceReply){0}) == FX_OK);
    int16_t temp[4] = {0};
    reset_all();
    set = base_set();
    FxServiceReply reply;
    assert(call(FX_Z63_MOVIE_TRACE_SET, &set, sizeof(set), &reply) == FX_OK);
    assert(fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)temp, 0, 0, 0, 0, 0, 0, 0) == 1u);
    assert(stock_sample_calls == 1u);
    uint32_t seq = status_now().temp_sequence;
    assert(seq == 1u);
    FxZ63MovieTraceStatus status = status_now();
    assert(status.temp[0] == 58 && status.temp[1] == 55 &&
           status.temp[2] == 60 && status.temp[3] == 70);
    assert(status.flush_requested == 0u && status.stop_pending == 0u);
    assert(fx_z63_thermal_event_gate(0, 1, 0, 0, 0, 0, 0, 0) == 0x10u);
    assert(stock_event_calls == 1u);
    status = status_now();
    assert(status.thermal_event_sequence == 1u && status.stop_pending == 0u);
    (void)seq;
}

static void test_watchdog_force_and_record_edges(void) {
    reset_all();
    FxZ63MovieTraceSet set = base_set();
    FxServiceReply reply;
    assert(call(FX_Z63_MOVIE_TRACE_SET, &set, sizeof(set), &reply) == FX_OK);
    uint64_t path = (uint64_t)(uintptr_t)"A:\\DCIM\\100NV\\DSC_0003.MOV";
    (void)fx_z63_movie_open_gate(path, 0, 0, 1u);
    FxZ63MovieTraceCommand cmd = {1u, 0u, 0u, 0u};
    assert(call(FX_Z63_MOVIE_TRACE_COMMAND, &cmd, sizeof(cmd), &reply) == FX_OK);
    cmd.flush_request = 0u;
    cmd.stop_request = 2u;
    assert(call(FX_Z63_MOVIE_TRACE_COMMAND, &cmd, sizeof(cmd), &reply) == FX_OK);
    fx_z63_movie_trace_tick(&host_port);
    FxZ63MovieTraceStatus status = status_now();
    assert(status.stop_started == 1u && status.flush_done == 0u);

    reset_all();
    set = base_set();
    assert(call(FX_Z63_MOVIE_TRACE_SET, &set, sizeof(set), &reply) == FX_OK);
    (void)fx_z63_movie_open_gate(path, 0, 0, 1u);
    cmd.flush_request = 1u;
    cmd.stop_request = 0u;
    assert(call(FX_Z63_MOVIE_TRACE_COMMAND, &cmd, sizeof(cmd), &reply) == FX_OK);
    assert(fx_z63_movie_close_gate(1u) == 0u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 0u);
    assert(stock_flush_calls == 1u && last_flush_handle == 1u && stock_close_calls == 1u);

    fx_test_z63_movie_state = 0u;
    fx_z63_movie_record_stopped(&host_port);
    status = status_now();
    assert(status.recording == 0u && status.handle_count == 0u &&
           status.thermal_armed == 0u && status.watermark_limit == 0u);

    media_removed = 1;
    /* Our card is out, the camera records on the other one. */
    const uint32_t opens = stock_open_calls, closes = stock_close_calls;
    assert(fx_z63_movie_write_gate(0, 0, 1, 0, 0, 0, 0, 0) == 0u && stock_write_calls == 1u);
    assert(fx_z63_movie_close_gate(3u) == 0u && stock_close_calls == closes + 1u);
    assert(gyro_closed == 3u);
    assert(!((uint32_t)fx_z63_movie_open_gate((uint64_t)(uintptr_t)"B:\\DCIM\\X.MOV", 0, 0, 0) >> 31));
    assert(stock_open_calls == opens + 1u && rejected_calls == 0u);
    assert(fx_z63_media_suspend_gate(0, 0, 0, 0, 0, 0, 0, 0) == 0u);
    assert(fx_z63_media_remount_gate(0, 0, 0, 0, 0, 0, 0, 0) == 0u);
    /* Files on our own card, by the camera or by us, still stop here. */
    assert(fx_z63_movie_open_gate((uint64_t)(uintptr_t)"a:\\DCIM\\X.MOV", 0, 0, 0) == UINT32_C(0x80000001));
    assert(stock_open_calls == opens + 1u && rejected_calls == 1u);
    assert(fx_z63_journal_native_open("A:\\X", 0x302u, 0u) == -1 && rejected_calls == 2u);
    media_removed = 0;
    assert(fx_z63_journal_native_open("A:\\X", 0x302u, 0u) == 7);
    *(&status) = status_now();
    (void)status;
}

static void test_boot_drive(void) {
    const char *file = "A:\\FENESTRA\\GATE.CFG";
    int32_t dir = -1;
    char longest[400], out[Z63_PATH_SIZE];
    assert(z63_boot_slot('A', 0u) && !z63_boot_slot('A', 1u));
    assert(z63_boot_slot('B', 1u) && !z63_boot_slot('B', 0u) && !z63_boot_slot('B', UINT32_MAX));
    assert(fx_z63_journal_native_open(file, 0u, 0u) == 7 && saw(0u, file));
    boot_drive = 0; /* an old Loader says nothing */
    assert(fx_z63_journal_native_open(file, 0u, 0u) == 7 && saw(0u, file));
    boot_drive = 'B';
    assert(fx_z63_journal_native_open(file, 0u, 0u) == 7 && saw(0u, "B:\\FENESTRA\\GATE.CFG"));
    assert(!fx_z63_journal_native_remove("A:\\fenestra\\X") && saw(0u, "B:\\fenestra\\X"));
    assert(!fx_z63_directory_open("A:\\FENESTRA", &dir) && dir == 3 && saw(0u, "B:\\FENESTRA"));
    assert(!fx_z63_card_mkdir("A:\\FENESTRA\\LUTS") && saw(0u, "B:\\FENESTRA\\LUTS"));
    assert(!fx_z63_pixel_card_rename("A:\\FENESTRA\\G.TMP", file) &&
           saw(0u, "B:\\FENESTRA\\G.TMP") && saw(1u, "B:\\FENESTRA\\GATE.CFG"));
    /* Stock media paths and look-alikes stay on the card they name. */
    assert(!fx_z63_directory_open("A:\\DCIM", &dir) && saw(0u, "A:\\DCIM"));
    assert(!fx_z63_directory_open("A:\\FENESTRA2", &dir) && saw(0u, "A:\\FENESTRA2"));
    for (uint32_t i = 0u; i < sizeof(longest); ++i) longest[i] = 'a';
    for (uint32_t i = 0u; i < 12u; ++i) longest[i] = file[i];
    longest[sizeof(longest) - 1u] = 0;
    assert(!z63_route_path('B', longest, out));
    boot_drive = 'A';
}

int main(void) {
    test_boot_drive();
    test_service_and_mechanical_hooks();
    test_open_movie_file_is_a_recording();
    test_thermal_observations_do_not_enforce_policy();
    test_watchdog_force_and_record_edges();
    return 0;
}
