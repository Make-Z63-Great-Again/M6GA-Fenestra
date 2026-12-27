"""Exercise the read-only file service against an in-memory card."""
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / 'src/platform/z63_c201'

HARNESS = r"""
#include <assert.h>
#include <string.h>
#include "z63_features.h"
#include "fenestra_resources.h"
int power_status_refuses(uint32_t kind) { (void)kind; assert(0); return 1; }
static FxPortState port;
static FxZ63FeatureState fs;
static int ready, opens, closes, items, fail_close, eject_on_open;
_Atomic uint32_t fx_port_media_lost;
int fx_z63_app_ready(void) { return ready; }
uint32_t fx_z63_gate_lookup_code(struct FxZ63FeatureState *state, const char *id) {
    (void)state; (void)id; return 0u;
}
int fx_z63_gate_get_feature(FxZ63FeatureState *state, uint32_t id) {
    (void)state; (void)id; return 0;
}
FxPortState *fx_port_state(void) { return &port; }
uint32_t test_card_dir_open(const char *path, int32_t *fd) {
    assert(ready && !fx_port_media_lost && !strcmp(path, "B:\\FENESTRA\\LUTS\\SLOG3"));
    if (eject_on_open) { fx_port_media_lost = 1; return 0x80000010u; }
    *fd = 10 + ++opens; return 0;
}
uint32_t dir_next(int32_t fd, void *data) {
    assert(ready && !fx_port_media_lost && fd == 11);
    uint8_t *raw = data;
    switch (++items) {
    case 1: memcpy(raw + 14, u"Look.cube", sizeof(u"Look.cube"));
            raw[0x20e] = 0x20; raw[0x218] = 7; raw[0x21c] = 1; return 0;
    case 2: memcpy(raw, "DIR", 4); raw[0x20e] = 0x10; return 0;
    case 3: return 0x80000030u;
    default: return 1;
    }
}
uint32_t test_card_dir_close(int32_t fd) {
    assert(ready && !fx_port_media_lost && fd == 11 + closes);
    ++closes; return fail_close;
}
int32_t test_card_open(const char *path, uint32_t flags, uint32_t attr) {
    if (strstr(path, "LUT.CFG")) return -1;
    assert(ready && !flags && !attr && !strcmp(path, "B:\\FENESTRA\\LUTS\\SLOG3\\look.cube"));
    return 4;
}
uint32_t test_card_read(int32_t fd, void *b, uint32_t n, uint32_t *done) {
    assert(ready && fd == 4 && n >= 3); memcpy(b, "lut", 3); *done = 3; return 0;
}
uint32_t test_card_close(int32_t fd) { assert(fd == 4); return 0; }
uint32_t test_card_write(int32_t fd, const void *b, uint32_t n, uint32_t *done, void *x) {
    (void)fd; (void)b; (void)n; (void)done; (void)x; assert(0); return 1;
}
static uint64_t cookie, token = 3;
static FxServiceReply a;
static FxResult resource(uint32_t op, FxServiceRequest *q) {
    memset(&a, 0, sizeof(a));
    return fx_z63_file_resource(0, op, 0, 0, token, &cookie, q, &a);
}
static FxResult call(uint32_t command, uint64_t handle, const void *data, uint32_t bytes) {
    FxServiceRequest q = {.bytes = bytes, .arg = {0, 0, command, handle}};
    if (bytes) memcpy(q.data, data, bytes);
    return resource(FX_RESOURCE_CALL, &q);
}
int main(void) {
    port.feature_state = &fs;
    fx_z63_core_svcs_init(&fs);
    const char dir[] = "LUTS/SLOG3";
    assert(resource(FX_RESOURCE_ATTACH, 0) != FX_OK && !cookie);
    ready = 1;
    assert(resource(FX_RESOURCE_ATTACH, 0) == FX_OK);
    ready = 0;
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir) != FX_OK && !opens);
    ready = 1;
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, "../x", 5) == FX_ARGUMENT);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, "A:/x", 5) == FX_ARGUMENT);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, "x\0y", 4) == FX_ARGUMENT);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir - 1) == FX_ARGUMENT);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir) == FX_OK);
    uint64_t h = a.value[0]; assert(h);
    ++token;
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_STALE);
    --token;
    FxFileRequest r = {.handle = h, .bytes = 32, .name = "LUTS/SLOG3/look.cube"};
    assert(call(FX_FILE_CLOSE, 0, &r, sizeof r) == FX_STALE);
    assert(call(FX_FILE_READ, 0, &r, sizeof r) == FX_STALE);
    FxFileDirectoryEntry e;
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_OK && a.bytes == sizeof e);
    memcpy(&e, a.data, sizeof e);
    assert(e.bytes == (UINT64_C(1) << 32) + 7 && e.attributes == 0x20);
    assert(!memcmp(e.name, u"Look.cube", sizeof(u"Look.cube")));
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_OK);
    memcpy(&e, a.data, sizeof e);
    assert(e.attributes == 0x10 && !memcmp(e.name, u"DIR", sizeof(u"DIR")));
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_EMPTY);
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_IO);
    assert(call(FX_FILE_DIRECTORY_CLOSE, h, 0, 0) == FX_OK && closes == 1);
    FxFileRequest cfg = {.name = "LUT.CFG"};
    assert(call(FX_FILE_OPEN, 0, &cfg, sizeof cfg) == FX_IO);
    r.handle = 0;
    assert(call(FX_FILE_OPEN, 0, &r, sizeof r) == FX_OK);
    r.handle = a.value[0];
    assert(call(FX_FILE_DIRECTORY_CLOSE, r.handle, 0, 0) == FX_STALE);
    assert(call(FX_FILE_READ, 0, &r, sizeof r) == FX_OK && a.bytes == 3 && !memcmp(a.data, "lut", 3));
    assert(call(FX_FILE_CLOSE, 0, &r, sizeof r) == FX_OK);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir) == FX_OK);
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_STALE);
    assert(resource(FX_RESOURCE_DETACH, 0) == FX_OK && closes == 2);
    assert(resource(FX_RESOURCE_ATTACH, 0) == FX_OK);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir) == FX_OK);
    h = a.value[0]; fail_close = 1;
    assert(call(FX_FILE_DIRECTORY_CLOSE, h, 0, 0) == FX_CLOSE);
    assert(resource(FX_RESOURCE_DETACH, 0) == FX_OK && closes == 3);
    assert(resource(FX_RESOURCE_ATTACH, 0) == FX_OK);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir) == FX_OK);
    h = a.value[0]; fx_port_media_lost = 1;
    assert(call(FX_FILE_DIRECTORY_NEXT, h, 0, 0) == FX_INTERRUPTED);
    assert(resource(FX_RESOURCE_PANIC, 0) == FX_OK && closes == 3);
    fx_port_media_lost = 0; eject_on_open = 1;
    assert(resource(FX_RESOURCE_ATTACH, 0) == FX_OK);
    assert(call(FX_FILE_DIRECTORY_OPEN, 0, dir, sizeof dir) == FX_INTERRUPTED);
    assert(resource(FX_RESOURCE_DETACH, 0) == FX_OK && closes == 3);
    return 0;
}
"""


class FileDirectoryTest(unittest.TestCase):
    def test_read_only_directory(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        self.assertIsNotNone(cc)
        profile = runpy.run_path(str(ROOT / 'tests/test_z63_milestone2_host.py'))['STUB_PROFILE']
        profile = profile.replace('#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)0)',
                                  'uint32_t dir_next(int32_t, void *);\n'
                                  '#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)dir_next)')
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'platform_port_profile.h').write_text(profile, encoding='utf-8')
            exe = Path(tmp) / 'file.exe'
            subprocess.run([cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-DFX_Z63_SHUTDOWN_CLEANUP',
                            f'-I{tmp}', f'-I{ROOT / "include"}', f'-I{PORT}', f'-I{PORT.parent / "common"}',
                            PORT / 'z63_core_svcs.c', ROOT / 'src/memory.c', '-x', 'c', '-', '-o', exe],
                           input=HARNESS, text=True, check=True, timeout=30)
            subprocess.run([exe], check=True, timeout=10)
