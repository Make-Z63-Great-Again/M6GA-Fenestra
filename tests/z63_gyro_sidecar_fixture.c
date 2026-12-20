#include "../src/platform/z63_c201/gyro_sidecar.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;

static char opened_path[128];
static uint32_t open_flags, open_calls, write_calls, close_calls, diag_dump_calls;
static int32_t open_result = 7;
static uint32_t write_result, write_short, close_result, fail_write_after;
static char file_bytes[8192];
static uint32_t file_length;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }

uint32_t fx_z63_diag_dump_now(void *context)
{
    (void)context;
    ++diag_dump_calls;
    return 0u;
}

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{
    (void)attributes;
    ++open_calls;
    snprintf(opened_path, sizeof(opened_path), "%s", path);
    open_flags = flags;
    return open_result;
}

uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *done, void *arg)
{
    (void)fd; (void)arg;
    ++write_calls;
    if (write_result)
        return write_result;
    if (fail_write_after && write_calls >= fail_write_after)
        return UINT32_C(0x80000023);
    uint32_t count = write_short && write_short < bytes ? write_short : bytes;
    memcpy(file_bytes + file_length, data, count);
    file_length += count;
    *done = count;
    return 0u;
}

uint32_t fx_card_boot_close(void *context, int32_t fd)
{
    (void)context; (void)fd;
    ++close_calls;
    return close_result;
}

/* Stock 0x41025464 runs with x19 = evr_obj+0? The hook takes evr_obj itself. */
static uint8_t evr_obj[0x1300];

static void sample(int16_t x, int16_t y, int16_t z)
{
    memcpy(evr_obj + 0x1210u, (uint16_t[6]){ (uint16_t)x, (uint16_t)y, (uint16_t)z, 1, 2, 3 },
           12u);
    assert(fx_z63_gyro_evr_hook((uint64_t)(uintptr_t)evr_obj) == UINT64_C(0x41025488));
}

static void reset(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(evr_obj, 0, sizeof(evr_obj));
    opened_path[0] = 0;
    open_calls = write_calls = close_calls = diag_dump_calls = 0u;
    open_result = 7; write_result = write_short = close_result = 0u;
    fail_write_after = 0u;
    file_length = 0u;
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_init(&host_port);
}

int main(void)
{
    /* Feature off: the hook is transparent. */
    reset();
    fx_test_z63_movie_state = 2u;
    sample(1, 2, 3);
    assert(atomic_load(&host_port.gyro.capturing) == 0u);
    assert(fx_z63_gyro_route_set(&host_port, 1) < 0);
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 0u && write_calls == 0u && close_calls == 0u);
    assert(diag_dump_calls == 0u);

    /* Feature on, recording: samples enter the ring and the tick opens the
     * sidecar beside the stock temp video name. */
    reset();
    fx_test_z63_movie_state = 2u;
    fx_z63_gyro_set_enabled(&host_port, 1);
    sample(8, 8, 8);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3109.~OV", 1);
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 0u && write_calls == 0u && close_calls == 0u);
    assert(atomic_load(&host_port.gyro.enabled) == 0u);
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    /* State 1 (starting) is not live yet: nothing may enter the ring. */
    fx_test_z63_movie_state = 1u;
    sample(9, 9, 9);
    assert(atomic_load(&host_port.gyro.capturing) == 0u);
    fx_test_z63_movie_state = 2u;
    sample(-100, 200, -300);
    sample(4, -5, 6);
    assert(atomic_load(&host_port.gyro.capturing) == 2u);
    /* No stock path yet: the tick must not open anything. */
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 0u);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", 1);
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 1u && open_flags == 0x301u);
    assert(strcmp(opened_path, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);
    assert(atomic_load(&host_port.gyro.recording) == 1u);
    assert(atomic_load(&host_port.gyro.rows) == 2u);
    assert(atomic_load(&host_port.gyro.samples) == 2u);
    assert(write_calls == 0u); /* buffered until the 2 KiB buffer fills or the clip closes */
    assert(diag_dump_calls == 0u); /* no DIAG card write while the movie is live */

    /* Stop: final flush, close, clip counted. */
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(close_calls == 1u && open_calls == 1u);
    assert(atomic_load(&host_port.gyro.recording) == 0u);
    assert(atomic_load(&host_port.gyro.clips_done) == 1u);
    assert(atomic_load(&host_port.gyro.last_result) == 0u);
    assert(atomic_load(&host_port.gyro.video_start_events) == 1u);
    assert(atomic_load(&host_port.gyro.video_end_events) == 1u);
    assert(atomic_load(&host_port.gyro.open_rc) == 0u);
    assert(atomic_load(&host_port.gyro.write_rc) == 0u);
    assert(atomic_load(&host_port.gyro.close_rc) == 0u);
    assert(atomic_load(&host_port.gyro.path_captured) == 1u);
    assert(diag_dump_calls == 1u);
    assert(atomic_load(&host_port.gyro.start_ticks) == UINT64_MAX);
    file_bytes[file_length] = 0;
    assert(strncmp(file_bytes, "GYROFLOW IMU LOG\nversion,1.3\n", 28u) == 0);
    assert(strstr(file_bytes, "\ntscale,0.000000041666667\nt,gx,gy,gz\n") != 0);
    assert(strstr(file_bytes, "0,-100,200,-300\n") != 0);
    assert(strstr(file_bytes, ",4,-5,6\n") != 0);
    assert(file_length > 120u);
    uint32_t status[4];
    fx_z63_gyro_status(&host_port, status);
    assert(status[0] == 1u && status[1] == 2u && status[2] == 0u && status[3] == 0u);

    /* State 3 (stopping) ends the clip too, and its samples never enter the
     * ring, so the next clip cannot inherit stale rows or an old origin. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    sample(1, 1, 1);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3113.~OV", 1);
    fx_z63_gyro_tick(&host_port);
    assert(atomic_load(&host_port.gyro.recording) == 1u);
    fx_test_z63_movie_state = 3u;
    sample(5, 5, 5);
    assert(atomic_load(&host_port.gyro.capturing) == 1u);
    fx_z63_gyro_tick(&host_port);
    assert(atomic_load(&host_port.gyro.recording) == 0u);
    assert(atomic_load(&host_port.gyro.clips_done) == 1u);
    assert(atomic_load(&host_port.gyro.rows) == 1u);
    assert(atomic_load(&host_port.gyro.samples) == 1u);
    assert(atomic_load(&host_port.gyro.video_start_events) == 1u);
    assert(atomic_load(&host_port.gyro.video_end_events) == 1u);
    assert(diag_dump_calls == 1u);

    /* Open failure is reported, nothing is left open. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    sample(1, 1, 1);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3111.~OV", 1);
    open_result = -5;
    fx_z63_gyro_tick(&host_port);
    assert(atomic_load(&host_port.gyro.recording) == 0u);
    fx_z63_gyro_status(&host_port, status);
    assert(status[3] == (uint32_t)-5);
    assert(atomic_load(&host_port.gyro.open_rc) == (uint32_t)-5);
    assert(atomic_load(&host_port.gyro.write_rc) == FX_Z63_GYRO_RESULT_NONE);
    assert(atomic_load(&host_port.gyro.close_rc) == FX_Z63_GYRO_RESULT_NONE);
    assert(diag_dump_calls == 0u);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(atomic_load(&host_port.gyro.video_end_events) == 1u);
    assert(atomic_load(&host_port.gyro.open_rc) == (uint32_t)-5);
    assert(diag_dump_calls == 1u);

    /* A second open for a non-video file must not replace the path. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3112.~OV", 1);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3112.THM", 1);
    sample(7, 8, 9);
    fx_z63_gyro_tick(&host_port);
    assert(strcmp(opened_path, "A:\\DCIM\\153_JXCZ\\DSC_3112.gcsv") == 0);

    /* ~EV and ~P4 are also stock recording temporaries; non-video temporary
     * names must not be latched. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3116.~EV", 1);
    sample(1, 2, 3);
    fx_z63_gyro_tick(&host_port);
    assert(strcmp(opened_path, "A:\\DCIM\\153_JXCZ\\DSC_3116.gcsv") == 0);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);

    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3117.TMP", 1);
    sample(1, 2, 3);
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 0u);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3117.~P4", 1);
    fx_z63_gyro_tick(&host_port);
    assert(strcmp(opened_path, "A:\\DCIM\\153_JXCZ\\DSC_3117.gcsv") == 0);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);

    /* Disabling the feature closes the open sidecar. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    sample(1, 2, 3);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3118.~OV", 1);
    fx_z63_gyro_tick(&host_port);
    assert(atomic_load(&host_port.gyro.recording) == 1u);
    fx_z63_gyro_set_enabled(&host_port, 0);
    assert(close_calls == 1u);
    assert(atomic_load(&host_port.gyro.enabled) == 0u);
    sample(1, 1, 1);
    assert(atomic_load(&host_port.gyro.capturing) == 0u);

    /* A failed header flush is reported and never left recording. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    sample(1, 2, 3);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3114.~OV", 1);
    fx_z63_gyro_tick(&host_port);
    write_result = UINT32_C(0x80000023);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 1u && write_calls == 1u && close_calls == 1u);
    assert(atomic_load(&host_port.gyro.recording) == 0u);
    assert(atomic_load(&host_port.gyro.open_rc) == 0u);
    assert(atomic_load(&host_port.gyro.write_rc) == UINT32_C(0x80000023));
    assert(atomic_load(&host_port.gyro.close_rc) == 0u);
    assert(atomic_load(&host_port.gyro.last_result) == UINT32_C(0x80000023));
    assert(atomic_load(&host_port.gyro.clips_done) == 0u);
    assert(atomic_load(&host_port.gyro.capturing) == 0u);
    assert(diag_dump_calls == 1u);

    /* A close failure is separate from a successful write. */
    reset();
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    fx_test_z63_movie_state = 2u;
    sample(4, 5, 6);
    fx_z63_gyro_note_video_open("A:\\DCIM\\153_JXCZ\\DSC_3115.~OV", 1);
    fx_z63_gyro_tick(&host_port);
    close_result = UINT32_C(0x80000024);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(atomic_load(&host_port.gyro.write_rc) == 0u);
    assert(atomic_load(&host_port.gyro.close_rc) == UINT32_C(0x80000024));
    assert(atomic_load(&host_port.gyro.last_result) == UINT32_C(0x80000024));
    assert(atomic_load(&host_port.gyro.clips_done) == 0u);
    assert(diag_dump_calls == 1u);

    printf("gyro sidecar fixture ok\n");
    return 0;
}
