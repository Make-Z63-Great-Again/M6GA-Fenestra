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

static unsigned char pkg[512 * 1024];
static unsigned file_bytes = 49152;
static unsigned reads, pos, closes, cancel_at, polls, allocs, close_error, hashed;
static unsigned alloc_limit = UINT32_MAX, short_read, open_count, peak_request;
static int fx_card_port_boot_aborted(void) { return ++polls >= cancel_at; }
static int legacy;
static char fx_port_active_drive(void) { return 'B'; }
static int32_t mock_open(const char *p, unsigned f, unsigned a) {
    if (legacy && !strcmp(p, "B:\\FENESTRA\\BOOTPKG.BIN")) return (int32_t)0x80000010;
    assert(!strcmp(p, legacy ? "B:\\FENESTRA\\PLUGINS\\BOOTPKG.BIN" : "B:\\FENESTRA\\BOOTPKG.BIN"));
    ++open_count; pos = 0; return 1;
}
static unsigned mock_close(int32_t fd) { ++closes; return close_error; }
static unsigned mock_read(int32_t fd, void *dst, unsigned n, unsigned *got) {
    ++reads;
    unsigned limit = 512u * 1024u;
    while (limit > 32768 && limit+511 > alloc_limit) limit /= 2;
    assert(n <= ((pkg[32]&8) && pos ? limit : 32768) && pos <= file_bytes);
    assert(!((uintptr_t)dst & 511u));
    if (short_read && n > short_read) n = short_read;
    if (n > file_bytes - pos) n = file_bytes - pos;
    memcpy(dst, pkg + pos, n); pos += n; *got = n;
    return 0;
}
static void *fx_port_allocate(unsigned bytes) {
    if (bytes > alloc_limit) return NULL;
    if (bytes > peak_request) peak_request = bytes;
    ++allocs; return malloc(bytes);
}
static void fx_port_release(void *p) { --allocs; free(p); }
static void fx_port_module_file_path(char *p, unsigned n, const char *file) {
    assert(legacy); strcpy(p, "B:\\FENESTRA\\PLUGINS\\BOOTPKG.BIN");
}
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
#define FX_BOOTPKG_SESSION_TEST 1
#define FX_CARD_PORT_INPUTS 1
#define FX_PORT_FN(a,t) (a)
#define FX_PORT_CARD_READ mock_read
#define FX_PORT_CARD_CLOSE mock_close
#define FX_PORT_CARD_DIR_CLOSE mock_close
#define fx_port_card_open mock_open
#include "port_bootpkg.c"

int main(void) {
    uint32_t hdr[] = {1, 128, 1, 128, 128, file_bytes}, entry[] = {256, file_bytes-256};
    memcpy(pkg, "FXBPKG01", 8); memcpy(pkg+8, hdr, sizeof(hdr));
    uint8_t saved[FX_BOOTPKG_HEADER_BYTES] = {0};
    assert(!package_changed(saved, NULL) && !package_changed(saved, pkg));
    assert(!package_changed(saved, pkg) && package_changed(saved, NULL));
    pkg[72]++;
    assert(package_changed(saved, pkg) && !hashed && !reads);
    pkg[72]--;
    memcpy(pkg+128, "test", 4); memcpy(pkg+160, entry, sizeof(entry));
    memset(pkg+192, 7, 32); /* Untrusted in-band digests are not package pins. */
    FxBootPkg out; FxFileObserver obs = {0}; FxDiscoveredModule m;
    cancel_at = 1;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_INTERRUPTED && !open_count && !closes);
    polls = 0;
    cancel_at = 3;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_INTERRUPTED);
    assert(!out.raw && !allocs && closes == 1 && reads < 4);
    cancel_at = UINT32_MAX; polls = 0; hashed = 0;
    uint8_t module_id[32] = {1};
    assert(fx_port_bootpkg_load(&out, module_id, obs) == FX_INTEGRITY);
    assert(!out.raw && !allocs && closes == 2 && !hashed);
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_OK);
    assert(!hashed && out.count == 1 && pos == file_bytes);
    assert(fx_port_bootpkg_preflight(&out, 0, module_id, 0, &m) == FX_OK);
    assert(m.preflight_only && !m.digest[0]);
    assert(!strcmp(m.id, "test") && !memcmp(m.id, out.entries[0].stem, sizeof(m.id)));
    fx_port_bootpkg_release(&out);
    cancel_at = 1; polls = 0;
    assert(fx_port_bootpkg_parse(pkg, file_bytes, pkg+40, &out) == FX_INTERRUPTED);
    cancel_at = UINT32_MAX; pkg[160] = 1;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_BOUNDS);
    close_error = 1; cancel_at = 3; polls = 0;
    assert(fx_port_bootpkg_load(&out, pkg+40, obs) == FX_CLOSE);
    assert(!out.raw && !allocs && closes == 5);
    /* Force bounded reads with a file larger than the largest free block. */
    close_error = 0; cancel_at = UINT32_MAX; short_read = 8191; peak_request = 0;
    alloc_limit = 40000; hashed = 0; file_bytes = sizeof(pkg);
    memset(pkg+128, 0, sizeof(pkg)-128);
    uint32_t hdr4[] = {1,128,4,128,512,sizeof(pkg),4};
    memcpy(pkg+8,hdr4,sizeof(hdr4));
    uint32_t menu = sizeof(pkg)-24, menu_size = 24;
    memcpy(pkg+116,&menu,4); memcpy(pkg+120,&menu_size,4);
    memcpy(pkg+menu,"FXMC01",6);
    for (uint32_t i = 0; i < 4; ++i) {
        unsigned char *p = pkg+128*(i+1);
        p[0] = 'a'+i;
        uint32_t span[] = {640+24004*i,24001};
        memcpy(p+32,span,sizeof(span));
        memset(pkg+span[0],10+i,span[1]);
        fx_sha256(pkg+span[0],span[1],p+64);
    }
    fx_sha256(pkg+128,sizeof(pkg)-128,pkg+72);
    unsigned before = open_count;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    assert(!hashed && out.count==4 && peak_request <= alloc_limit && out.position == 640 && pos == short_read);
    for (uint32_t i = 0; i < 4; ++i) {
        assert(fx_port_bootpkg_advance(&out,i)==FX_OK);
        assert(fx_port_bootpkg_preflight(&out,i,module_id,0,&m)==FX_OK);
        const uint8_t *data=fx_port_bootpkg_entry_data(&out,i,NULL);
        assert(m.bytes==24001 && data && data[0]==10+i && data[24000]==10+i);
        assert(m.preflight_only && !m.digest[0]);
        if(i) assert(!fx_port_bootpkg_entry_data(&out,i-1,NULL));
    }
    assert(open_count == before + 1 && out.position == 640+24004*3+24001 && !hashed);
    assert(fx_port_bootpkg_finish(&out)==FX_OK);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    /* The trailing asset is not a module and never overwrites a live worker window. */
    uint32_t size = 1024, at = sizeof(pkg)-size-32;
    pkg[32] = 4|8; memcpy(pkg+124,&size,4);
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_BOUNDS); /* overlaps menu */
    menu = at-24; memcpy(pkg+116,&menu,4); memcpy(pkg+menu,"FXMC01",6);
    memset(pkg+at,42,size); fx_sha256(pkg+at,size,pkg+at+size);
    unsigned char font[1024]; before=open_count;
    assert(fx_port_bootpkg_parse(pkg,sizeof(pkg),pkg+40,&out)==FX_OK);
    assert(fx_port_bootpkg_read_asset(&out,font,size-1)==FX_ARGUMENT);
    assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_OK && !memcmp(font,pkg+at,size));
    assert(open_count==before);
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK && out.count==4);
    assert(fx_port_bootpkg_advance(&out,3)==FX_OK);
    assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_OK);
    assert(!memcmp(font,pkg+at,size) && fx_port_bootpkg_entry_data(&out,3,NULL)[0]==13);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==before+1 && open_count==closes);
    short_read=0;
    const unsigned caps[]={32768+511,65536+511,131072+511,262144+511,UINT32_MAX};
    const unsigned expected_reads[]={16,9,5,3,2};
    for (unsigned j=0;j<5;j++) {
        alloc_limit=caps[j]; reads=0; before=open_count;
        assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
        for (unsigned i=0;i<4;i++) {
            assert(fx_port_bootpkg_advance(&out,i)==FX_OK);
            assert(!memcmp(fx_port_bootpkg_entry_data(&out,i,NULL),pkg+640+24004*i,24001));
        }
        assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_OK && reads==expected_reads[j]);
        assert(open_count==before+1 && !memcmp(font,pkg+at,size));
        assert(fx_port_bootpkg_entry_data(&out,3,NULL)[0]==13);
        fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    }
    short_read=65535; reads=0;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_OK && reads==9);
    fx_port_bootpkg_release(&out);
    short_read=0; file_bytes--;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_BOUNDS);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    file_bytes++;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    cancel_at=polls+1;
    assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_INTERRUPTED);
    cancel_at=UINT32_MAX;
    fx_port_bootpkg_release(&out);
    pkg[at]++;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    assert(fx_port_bootpkg_read_asset(&out,font,size)==FX_INTEGRITY);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    pkg[32]=4; memset(pkg+124,0,4);
    short_read = 0; reads = 0;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK && reads==1);
    for (uint32_t i=0; i<4; ++i) {
        assert(fx_port_bootpkg_advance(&out,i)==FX_OK);
        assert(!memcmp(fx_port_bootpkg_entry_data(&out,i,NULL),pkg+640+24004*i,24001));
    }
    assert(reads==3 && allocs==2);
    assert(fx_port_bootpkg_advance(&out,0)==FX_OK && reads==4);
    assert(!memcmp(fx_port_bootpkg_entry_data(&out,0,NULL),pkg+640,24001));
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
    legacy = 1;
    file_bytes = 800;
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    assert(fx_port_bootpkg_advance(&out,0)==FX_BOUNDS);
    fx_port_bootpkg_release(&out);
    assert(!allocs && open_count==closes); file_bytes = sizeof(pkg);
    assert(fx_port_bootpkg_load(&out,pkg+40,obs)==FX_OK);
    assert(fx_port_bootpkg_advance(&out,0)==FX_OK);
    cancel_at=polls+1;
    assert(fx_port_bootpkg_advance(&out,1)==FX_INTERRUPTED);
    close_error=1; assert(fx_port_bootpkg_finish(&out)==FX_CLOSE);
    fx_port_bootpkg_release(&out); assert(!allocs && open_count==closes);
}
'''


class BootPackageTests(unittest.TestCase):
    def test_font_trailer(self):
        import hashlib, runpy, struct
        build = runpy.run_path(str(ROOT / 'tools/make-boot-package.py'))['build']
        args = ([('test', bytes(800))], bytes(32))
        old, _ = build(*args)
        font = b'hif' + bytes([1]) + bytes(128)
        new, _ = build(*args, font=font)
        self.assertEqual(new[128:len(old)], old[128:])
        self.assertEqual(new[len(old):], font + hashlib.sha256(font).digest())
        self.assertEqual(struct.unpack_from('<I', new, 124)[0], len(font))
        self.assertEqual(new[32], 8)
        with self.assertRaises(ValueError):
            build(*args, font=bytes(80))
        read = runpy.run_path(str(ROOT / 'tools/menu-lint.py'))['package_font']
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / 'BOOTPKG.BIN'
            (path.parent / 'FONTS').mkdir()
            (path.parent / 'FONTS/ZH_CN.HIF').write_bytes(b'legacy')
            path.write_bytes(old)
            self.assertEqual(read(path.parent), b'legacy')
            path.write_bytes(new)
            self.assertEqual(read(path.parent), font)
            path.write_bytes(new[:-1] + bytes([new[-1] ^ 1]))
            with self.assertRaises(ValueError):
                read(path.parent)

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
