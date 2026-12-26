"""A missing or unreadable entry must never be mistaken for an empty directory."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class ShadowDir(unittest.TestCase):
    def test_empty_only_after_clean_end(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / 'dir.exe'
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc/platform/common', '-x', 'c', '-', '-o', exe],
                           cwd=ROOT, input=DRIVER, text=True, check=True)
            subprocess.run([exe], check=True)


DRIVER = r'''
#include <assert.h>
#include <string.h>
#include <stdint.h>
static uint32_t close_dir(int32_t fd);
#define FX_PORT_SHIM_TEST 1
#define FX_PORT_CARD_DIR_CLOSE close_dir
#include "port_nvm_dir.h"
static int mode, reads, closes;
int fx_card_port_boot_aborted(void) { return mode == 6 && reads; }
uint32_t fx_port_shim_test_dir_open(const char *path, int32_t *fd) {
    assert(!strcmp(path, "B:\\FENESTRA\\NVM\\236BBD"));
    *fd = 7;
    return mode == 3;
}
uint32_t fx_port_shim_test_dir_next(int32_t fd, void *data) {
    assert(fd == 7); ++reads;
    if (mode == 4) return 1;
    if (mode == 0 || reads > 2) return 0x80000030u;
    if (mode == 7) return 0;
    strcpy(data, mode == 2 ? "B_0D.0" : reads == 1 ? "." : "..");
    return 0;
}
static uint32_t close_dir(int32_t fd) { assert(fd == 7); ++closes; return mode == 5; }
int main(void) {
    const FxResult expected[] = {FX_EMPTY, FX_EMPTY, FX_OK, FX_IO, FX_IO, FX_CLOSE, FX_INTERRUPTED, FX_OK};
    for (mode = 0; mode < 8; ++mode) {
        reads = closes = 0;
        assert(fx_port_shadow_dir('B', "236BBD") == expected[mode]);
        assert(closes == (mode != 3));
    }
}
'''
