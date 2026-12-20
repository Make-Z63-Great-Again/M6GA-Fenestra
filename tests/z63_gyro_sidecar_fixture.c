#include "../src/platform/z63_c201/gyro_sidecar.h"
#include "../src/platform/z63_c201/port.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
static uint32_t fx_test_route_word_value;

static char opened_path[128];
static char removed_path[128];
static char renamed_from[128];
static char renamed_to[128];
static uint32_t open_flags, open_calls, write_calls, close_calls, remove_calls, rename_calls;
static uint32_t diag_dump_calls;
static int32_t open_result = 7;
static uint32_t write_result, close_result, rename_result;
static char file_bytes[16384];
static uint32_t file_length;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
uint32_t fx_test_z63_gyro_route_word(void) { return fx_test_route_word_value; }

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
    (void)fd;
    (void)arg;
    ++write_calls;
    if (write_result)
        return write_result;
    assert(file_length + bytes <= sizeof(file_bytes));
    memcpy(file_bytes + file_length, data, bytes);
    file_length += bytes;
    *done = bytes;
    return 0u;
}

uint32_t fx_card_boot_close(void *context, int32_t fd)
{
    (void)context;
    (void)fd;
    ++close_calls;
    return close_result;
}

uint32_t fx_z63_journal_native_remove(const char *path)
{
    ++remove_calls;
    snprintf(removed_path, sizeof(removed_path), "%s", path);
    return 0u;
}

uint32_t fx_z63_pixel_card_rename(const char *from, const char *to)
{
    ++rename_calls;
    snprintf(renamed_from, sizeof(renamed_from), "%s", from);
    snprintf(renamed_to, sizeof(renamed_to), "%s", to);
    return rename_result;
}

static uint8_t evr_obj[0x1300];

static void sample(int16_t x, int16_t y, int16_t z)
{
    memcpy(evr_obj + 0x1210u,
           (uint16_t[6]){ (uint16_t)x, (uint16_t)y, (uint16_t)z, 1, 2, 3 }, 12u);
    assert(fx_z63_gyro_evr_hook((uint64_t)(uintptr_t)evr_obj) == UINT64_C(0x41025488));
}

static void reset(void)
{
    memset(&host_port, 0, sizeof(host_port));
    memset(evr_obj, 0, sizeof(evr_obj));
    opened_path[0] = 0;
    removed_path[0] = 0;
    renamed_from[0] = 0;
    renamed_to[0] = 0;
    open_calls = write_calls = close_calls = remove_calls = rename_calls = 0u;
    diag_dump_calls = 0u;
    open_result = 7;
    write_result = close_result = rename_result = 0u;
    file_length = 0u;
    fx_test_z63_movie_state = 0u;
    fx_test_route_word_value = UINT32_C(0x17c5eae7);
    fx_z63_gyro_init(&host_port);
}

static void arm(void)
{
    fx_z63_gyro_mark_app_ready(&host_port);
    fx_z63_gyro_set_enabled(&host_port, 1);
    assert(fx_z63_gyro_route_set(&host_port, 1) == 0);
    assert(atomic_load(&host_port.gyro.route_installed) == 1u);
    assert(atomic_load(&fx_z63_gyro_hook_armed) == 1u);
}

static void start_clip(const char *path)
{
    fx_test_z63_movie_state = 2u;
    sample(-100, 200, -300);
    sample(4, -5, 6);
    fx_z63_gyro_note_video_open(path, 1);
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 0u);
    assert(atomic_load(&host_port.gyro.capturing) == 2u);
}

int main(void)
{
    reset();
    fx_test_z63_movie_state = 2u;
    sample(1, 2, 3);
    assert(atomic_load(&host_port.gyro.capturing) == 0u);
    assert(fx_z63_gyro_route_set(&host_port, 1) < 0);
    assert(atomic_load(&fx_z63_gyro_hook_armed) == 0u);

    reset();
    arm();
    start_clip("A:\\DCIM\\153_JXCZ\\DSC_3110.~OV");
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 1u && open_flags == 0x302u);
    assert(strcmp(opened_path, "A:\\DCIM\\153_JXCZ\\DSC_3110.tmp") == 0);
    assert(close_calls == 1u && remove_calls == 2u && rename_calls == 1u);
    assert(strcmp(renamed_from, opened_path) == 0);
    assert(strcmp(renamed_to, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);
    assert(strcmp(removed_path, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);
    assert(atomic_load(&host_port.gyro.recording) == 0u);
    assert(atomic_load(&host_port.gyro.clips_done) == 1u);
    assert(atomic_load(&host_port.gyro.rows) == 2u);
    assert(atomic_load(&host_port.gyro.video_start_events) == 1u);
    assert(atomic_load(&host_port.gyro.video_end_events) == 1u);
    assert(atomic_load(&host_port.gyro.commit_rc) == 0u);
    assert(diag_dump_calls == 1u);
    file_bytes[file_length] = 0;
    assert(strncmp(file_bytes, "GYROFLOW IMU LOG\nversion,1.3\n", 28u) == 0);
    assert(strstr(file_bytes, "0,-100,200,-300\n") != 0);
    assert(strstr(file_bytes, ",4,-5,6\n") != 0);

    reset();
    arm();
    start_clip("A:\\DCIM\\153_JXCZ\\DSC_3111.~OV");
    open_result = -5;
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(open_calls == 1u && close_calls == 0u && remove_calls == 1u && rename_calls == 0u);
    assert(atomic_load(&host_port.gyro.open_rc) == (uint32_t)-5);
    assert(atomic_load(&host_port.gyro.clips_done) == 0u);

    reset();
    arm();
    start_clip("A:\\DCIM\\153_JXCZ\\DSC_3112.~OV");
    write_result = UINT32_C(0x80000023);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(close_calls == 1u && remove_calls == 2u && rename_calls == 0u);
    assert(atomic_load(&host_port.gyro.write_rc) == UINT32_C(0x80000023));
    assert(atomic_load(&host_port.gyro.clips_done) == 0u);

    reset();
    arm();
    start_clip("A:\\DCIM\\153_JXCZ\\DSC_3113.~OV");
    close_result = UINT32_C(0x80000024);
    fx_test_z63_movie_state = 0u;
    fx_z63_gyro_tick(&host_port);
    assert(close_calls == 1u && remove_calls == 2u && rename_calls == 0u);
    assert(atomic_load(&host_port.gyro.close_rc) == UINT32_C(0x80000024));
    assert(atomic_load(&host_port.gyro.clips_done) == 0u);

    reset();
    arm();
    fx_test_route_word_value = UINT32_C(0x14000009);
    fx_z63_gyro_set_enabled(&host_port, 0);
    assert(fx_z63_gyro_route_set(&host_port, 1) < 0);
    assert(atomic_load(&fx_z63_gyro_hook_armed) == 0u);

    puts("gyro sidecar fixture ok");
    return 0;
}
