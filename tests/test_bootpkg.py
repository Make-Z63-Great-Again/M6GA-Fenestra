"""Exercise the packed loader with short reads, interruption and bad payloads."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

DRIVER = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "fenestra_module.h"
#include "fenestra_sha256.h"
#include "port_bootpkg.h"

static unsigned char pkg[256 + 98304];
static unsigned reads, pos, closes, cancel_at, polls, allocs, close_error, hashed;
static int fx_card_port_boot_aborted(void) { return ++polls >= cancel_at; }
static int32_t mock_open(const char *p, unsigned f, unsigned a) { pos = 0; return 1; }
static unsigned mock_close(int32_t fd) { ++closes; return close_error; }
static unsigned mock_read(int32_t fd, void *dst, unsigned n, unsigned *got) {
    ++reads;
    assert(n <= 32768 && pos <= sizeof(pkg));
    if (n > sizeof(pkg) - pos) n = sizeof(pkg) - pos;
    memcpy(dst, pkg + pos, n); pos += n; *got = n;
    return 0;
}
static void *fx_port_allocate(unsigned bytes) { ++allocs; return malloc(bytes); }
static void fx_port_release(void *p) { --allocs; free(p); }
static void fx_port_module_file_path(char *p, unsigned n, const char *file) { *p = 0; }
static void fx_port_module_dir_path(char *p, unsigned n) { *p = 0; }
static unsigned fx_port_card_dir_open(const char *p, int32_t *fd) { abort(); }
static unsigned fx_port_card_dir_next(int32_t fd, void *p) { abort(); }
static void fx_port_decode_module_dirent_name(void *p, char *d, unsigned n) { abort(); }
int fx_service_name(const char *p, unsigned n, int file) { return *p != 0; }
FxResult fx_module_preflight_metadata(const uint8_t *h, uint32_t n, uint64_t size,
        const uint8_t id[32], uint64_t caps, FxModule *m, int *foreign) {
    *m = (FxModule){.entry_abi = FX_MODULE_ENTRY_SERVICES}; return FX_OK;
}
static FxResult counted(FxSha256 *s, const void *data, size_t n) {
    hashed += n; return fx_sha256_update(s, data, n);
}
#define fx_sha256_update counted
#define FENESTRA_PORT_STATE_H
#define FX_CARD_PORT_INPUTS 1
#define FX_PORT_FN(a,t) (a)
#define FX_PORT_CARD_READ mock_read
#define FX_PORT_CARD_CLOSE mock_close
#define FX_PORT_CARD_DIR_CLOSE mock_close
#define fx_port_card_open mock_open
#include "port_bootpkg.c"

int main(void) {
    uint32_t hdr[] = {1, 128, 1, 128, 128, sizeof(pkg)}, entry[] = {256, sizeof(pkg)-256};
    memcpy(pkg, "FXBPKG01", 8); memcpy(pkg+8, hdr, sizeof(hdr));
    memcpy(pkg+128, "test", 4); memcpy(pkg+160, entry, sizeof(entry));
    fx_sha256(pkg+256, sizeof(pkg)-256, pkg+192);
    fx_sha256(pkg+128, sizeof(pkg)-128, pkg+72);
    FxBootPkg out; FxFileObserver obs = {0}; FxDiscoveredModule m;
    cancel_at = 3;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_INTERRUPTED);
    assert(!out.raw && !allocs && closes == 1 && reads < 4);
    cancel_at = UINT32_MAX; polls = 0; hashed = 0;
    uint8_t module_id[32] = {1};
    assert(fx_port_bootpkg_load(&out, module_id, obs) == FX_INTEGRITY);
    assert(!out.raw && !allocs && closes == 2 && !hashed);
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_OK);
    assert(hashed == sizeof(pkg)-128 && out.count == 1);
    assert(fx_port_bootpkg_preflight(&out, 0, module_id, 0, &m) == FX_OK);
    assert(!m.preflight_only && !memcmp(m.digest, pkg+192, 32));
    fx_port_bootpkg_release(&out);
    cancel_at = 2; polls = 0;
    assert(fx_port_bootpkg_parse(pkg, sizeof(pkg), pkg+40, &out) == FX_INTERRUPTED);
    cancel_at = UINT32_MAX; pkg[300] ^= 1;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_INTEGRITY);
    close_error = 1; cancel_at = 3; polls = 0;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_CLOSE);
    assert(!out.raw && !allocs && closes == 5);
}
'''


class BootPackageTests(unittest.TestCase):
    def test_container_and_wlm_target_different_identities(self):
        loader = (ROOT / 'src/platform/common/port_loader.c').read_text(encoding='utf8')
        self.assertIn('fx_port_bootpkg_load(&bootpkg, platform->identity,', loader)
        self.assertIn('fx_port_bootpkg_preflight(pkg, i, platform->module_identity,', loader)

    def test_cancel_and_verify(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'test.c'
            src.write_text(DRIVER, encoding='ascii')
            exe = src.with_suffix('.exe')
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc/platform/common', str(src),
                            'src/sha256.c', 'src/memory.c', '-o', str(exe)], cwd=ROOT, check=True)
            subprocess.run([str(exe)], check=True, timeout=10)
