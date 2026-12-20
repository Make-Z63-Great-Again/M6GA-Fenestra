/* No device access. The test profile supplies an in-memory ABI 3 control page. */
#include "port_drive.h"
#include "movie_trace.h"
#include <assert.h>
#include <string.h>

_Atomic uint32_t control[16];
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
