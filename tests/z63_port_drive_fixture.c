/* No device access. The test profile supplies an in-memory ABI 3 control page. */
#include "port_drive.h"
#include "movie_trace.h"
#include <assert.h>
#include <string.h>

_Atomic uint32_t control[16];

/* MinGW's PE linker resolves undefined references in --gc-sections-discarded
 * code. These inert definitions keep this contract test linker-portable; the
 * exercised wrappers below still run against the asserted mock callbacks. */
struct FxZ63PortState;
struct FxZ63Item51;
#define STUB8(name) \
    uint64_t name(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, \
                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) { \
        (void)a0; (void)a1; (void)a2; (void)a3; \
        (void)a4; (void)a5; (void)a6; (void)a7; return 0u; \
    }
uint32_t fx_test_z63_media_error, fx_test_z63_movie_state;
uint32_t fx_test_z63_rec_file_type, fx_test_z63_rec_size;
struct FxZ63PortState *fx_z63_port_state(void) { return 0; }
void fx_z63_port_media_latch(struct FxZ63PortState *state, uint32_t code) {
    (void)state; (void)code;
}
int fx_z63_item51_master(const struct FxZ63Item51 *item) { (void)item; return 0; }
uint32_t fx_z63_item51_thermal_policy(const struct FxZ63PortState *state) {
    (void)state; return 0u;
}
void fx_z63_gyro_note_video_open(const char *path, int created) {
    (void)path; (void)created;
}
void *fx_z63_record_session_state(void) { return 0; }
STUB8(fx_z63_thermal_stock_sample)
STUB8(fx_z63_thermal_stock_event)
STUB8(fx_z63_movie_stock_open)
STUB8(fx_z63_movie_stock_write)
STUB8(fx_z63_movie_stock_stop)
STUB8(fx_z63_media_stock_xlate)
uint32_t fx_z63_movie_stock_flush(uint32_t handle) { (void)handle; return 0u; }
uint64_t fx_z63_movie_stock_close(uint64_t handle) { (void)handle; return 0u; }
uint32_t fx_z63_media_stock_remount(const void *arg) { (void)arg; return 0u; }
uint32_t fx_z63_stock_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                           uint32_t *done, void *arg) {
    (void)fd; (void)data; (void)bytes; (void)done; (void)arg; return 0u;
}
uint32_t fx_z63_stock_directory_next(int32_t fd, void *raw) { (void)fd; (void)raw; return 0u; }
uint32_t fx_z63_stock_directory_close(int32_t fd) { (void)fd; return 0u; }
uint32_t fx_z63_stock_card_seek64(int32_t fd, int64_t offset, uint32_t mode, uint64_t *pos) {
    (void)fd; (void)offset; (void)mode; (void)pos; return 0u;
}
void fx_z63_write_watermark_sample(FxZ63WriteWatermark *wm, uint32_t tick,
                                   uint32_t bytes, bool failed) {
    (void)wm; (void)tick; (void)bytes; (void)failed;
}
void fx_z63_write_watermark_poll(FxZ63WriteWatermark *wm, uint32_t tick) {
    (void)wm; (void)tick;
}
void fx_z63_write_watermark_reset(FxZ63WriteWatermark *wm, uint32_t tick) {
    (void)wm; (void)tick;
}
void fx_z63_write_watermark_clear_alarm(FxZ63WriteWatermark *wm) { (void)wm; }
void fx_z63_thermal_guard_arm(FxZ63ThermalGuard *guard, uint32_t profile) {
    (void)guard; (void)profile;
}
void fx_z63_thermal_guard_disarm(FxZ63ThermalGuard *guard) { (void)guard; }
uint32_t fx_z63_thermal_guard_sample(FxZ63ThermalGuard *guard, FxZ63ThermalSample sample) {
    (void)guard; (void)sample; return 0u;
}

static int removed;
static const char *expected;
static unsigned calls;
int fx_z63_port_media_removed(void) { return removed; }
void fx_z63_port_card_io_rejected(void) {}
static void check(const char *p) { assert(p && !strcmp(p, expected)); ++calls; }
int32_t fx_z63_stock_journal_native_open(const char *p, uint32_t flags, uint32_t attr) {
    (void)flags; (void)attr; check(p); return 7;
}
uint32_t fx_z63_stock_directory_open(const char *p, int32_t *dir) {
    check(p); *dir = 3; return 0;
}
uint32_t fx_z63_stock_journal_native_remove(const char *p) { check(p); return 0; }
uint32_t fx_z63_stock_card_mkdir(const char *p) { check(p); return 0; }
uint32_t fx_z63_stock_pixel_card_rename(const char *from, const char *to) {
    check(from); assert(!strcmp(to, "B:\\FENESTRA\\GATE.CFG")); return 0;
}
int32_t __wrap_fx_card_boot_open(void *, const char *, uint32_t);
int main(void) {
    int32_t dir = -1;
    const char *file = "A:\\FENESTRA\\FONTS\\ZH_CN.HIF";
    assert(!z63_port_drive());
    assert(__wrap_fx_card_boot_open(0, file, FX_TEXT_READ) < 0 && !calls);
    control[4] = FX_BOOT_DRIVE_MAGIC | 'A';
    expected = file;
    assert(z63_boot_slot(z63_port_drive(), 0) && !z63_boot_slot(z63_port_drive(), 1));
    assert(__wrap_fx_card_boot_open(0, file, FX_TEXT_READ) == 7);
    control[4] = FX_BOOT_DRIVE_MAGIC | 'B';
    assert(z63_boot_slot(z63_port_drive(), 1) && !z63_boot_slot(z63_port_drive(), 0));
    expected = "B:\\FENESTRA\\FONTS\\ZH_CN.HIF";
    assert(__wrap_fx_card_boot_open(0, file, FX_TEXT_READ) == 7);
    expected = "B:\\FENESTRA\\PLUGINS";
    assert(!fx_z63_directory_open("A:\\FENESTRA\\PLUGINS", &dir) && dir == 3);
    assert(!fx_z63_card_mkdir("A:\\FENESTRA\\PLUGINS"));
    expected = "B:\\FENESTRA\\GATE.TMP";
    assert(fx_z63_journal_native_open("A:\\FENESTRA\\GATE.TMP", 0x302, 0) == 7);
    assert(!fx_z63_pixel_card_rename("A:\\FENESTRA\\GATE.TMP", "A:\\FENESTRA\\GATE.CFG"));
    assert(!fx_z63_journal_native_remove("A:\\FENESTRA\\GATE.TMP"));
    expected = "A:\\DCIM\\TEST.MOV";
    assert(fx_z63_journal_native_open(expected, 0, 0) == 7);
    expected = "A:\\FENESTRA2";
    assert(!fx_z63_directory_open(expected, &dir));
    char long_path[400];
    memset(long_path, 'a', sizeof(long_path));
    memcpy(long_path, file, strlen(file));
    long_path[399] = 0;
    assert(__wrap_fx_card_boot_open(0, long_path, FX_TEXT_READ) < 0);
    removed = 1;
    assert(__wrap_fx_card_boot_open(0, file, FX_TEXT_READ) < 0);
    assert(fx_z63_journal_native_remove("A:\\FENESTRA\\GATE.TMP") != 0);
    assert(calls == 9);
}
