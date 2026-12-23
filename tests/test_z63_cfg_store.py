"""The config save path of the camera build: temp file, verify, remove old, rename."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

FIXTURE = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define __aarch64__ 1
#include "fenestra_memory.h"
#undef memcpy
#undef memcmp
#undef memset
#undef strcmp
#include "save_diag.h"

/* Two-file card: the config and its temp copy. Removing or renaming a file
 * that is not there fails, like the camera's file service. */
#define LIVE "A:\\FENESTRA\\LUT.CFG"
#define TEMP "A:\\FENESTRA\\LUT.NEW"
static struct { int exists; uint8_t data[300]; uint32_t bytes; } files[2];
static uint32_t position;
static int locked;

static int slot(const char *path) {
    if (!strcmp(path, LIVE)) return 0;
    assert(!strcmp(path, TEMP));
    return 1;
}
int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attr) {
    (void)attr;
    assert(flags == 0x302u);
    int i = slot(path);
    if (files[i].exists) return -1;
    files[i].exists = 1;
    files[i].bytes = 0u;
    return i;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *written, void *ctx) {
    (void)ctx;
    memcpy(files[fd].data, data, bytes);
    files[fd].bytes = *written = bytes;
    return 0u;
}
uint32_t fx_z63_journal_native_remove(const char *path) {
    int i = slot(path);
    if (!files[i].exists || (i == 0 && locked)) return 5u;
    files[i].exists = 0;
    return 0u;
}
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to) {
    int a = slot(from), b = slot(to);
    if (!files[a].exists || files[b].exists) return 5u;
    files[b] = files[a];
    files[a].exists = 0;
    return 0u;
}
int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx; (void)mode;
    position = 0u;
    return files[slot(path)].exists ? slot(path) : -1;
}
uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *out, uint32_t bytes,
                                  uint32_t *got) {
    (void)ctx;
    uint32_t left = files[fd].bytes - position;
    *got = bytes < left ? bytes : left;
    memcpy(out, files[fd].data + position, *got);
    position += *got;
    return 0u;
}
uint32_t fx_card_boot_close(void *ctx, int32_t fd) { (void)ctx; (void)fd; return 0u; }
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return 77u; }
FxResult fx_card_boot_wait_ms(void *ctx, uint32_t ms) { (void)ctx; (void)ms; return FX_OK; }
_Atomic uint32_t fx_z63_cfg_busy;

int main(void) {
    FxZ63SaveDiag diag;
    memset(&diag, 0, sizeof(diag));
    /* First save: nothing to replace. */
    assert(fx_z63_cfg_store(LIVE, "first", 5u, &diag) == 0);
    assert(diag.step == 0u && diag.rc == 0u);
    assert(files[0].exists && files[0].bytes == 5u && !files[1].exists);
    /* Later save, also with a temp file left behind by a power cut. */
    files[1].exists = 1;
    assert(fx_z63_cfg_store(LIVE, "second", 6u, &diag) == 0);
    assert(!memcmp(files[0].data, "second", 6u) && !files[1].exists);
    /* An old file that cannot be removed stays, and the save fails. */
    locked = 1;
    assert(fx_z63_cfg_store(LIVE, "third", 5u, &diag) != 0);
    assert(diag.step == 9u && diag.rc == 5u);
    assert(!memcmp(files[0].data, "second", 6u) && !files[1].exists);
    return 0;
}
'''


class ConfigStoreTest(unittest.TestCase):
    def test_first_save_replace_and_locked_file(self):
        compiler = os.environ.get("CC") or shutil.which("gcc") or shutil.which("clang")
        if not compiler:
            self.skipTest("no host C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / "fixture.c"
            source.write_text(FIXTURE, encoding="utf-8")
            exe = Path(tmp) / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(ROOT / "include"), "-I", str(ROOT / "src"),
                "-I", str(ROOT / "src/platform/z63_c201"),
                str(source), "-o", str(exe)], capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stderr)
            ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    unittest.main()
