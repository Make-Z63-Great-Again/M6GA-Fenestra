"""Moving a live stock code page must never leave it without a translation.

Other cores execute in these pages while the Port installs. A fetch from an
unmapped page is a translation fault and the stock kernel powers the camera off.
"""
import pathlib
import shutil
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "fenestra_memory.h"
#define PAGES 3u
static _Alignas(4096) uint8_t g_code[PAGES * 4096u], g_ctrl[4096];
static uint64_t g_pa[PAGES];
static uint32_t g_attr[PAGES], g_maps, g_unmaps, g_holes, g_map_fail_on, g_live;
static uintptr_t g_lo, g_hi;

static int index_of(uintptr_t va) {
    if (va < (uintptr_t)g_code || va >= (uintptr_t)g_code + sizeof(g_code)) return -1;
    return (int)((va - (uintptr_t)g_code) / 4096u);
}
static uint64_t probe(uintptr_t va, uint64_t access) {
    int i = index_of(va);
    if (i >= 0) return !g_pa[i] || (access && (g_attr[i] & 1u)) ? 1u : g_pa[i];
    if (va == (uintptr_t)g_ctrl) return UINT64_C(0xa10000000);
    if (g_lo && va >= g_lo && va < g_hi) return UINT64_C(0xa40000000) + (va - g_lo);
    return 1u;
}
static int32_t attributes(uintptr_t va, uint32_t *out) {
    int i = index_of(va);
    *out = i >= 0 ? g_attr[i] : 0x24u;
    return 0;
}
/* Like the stock call: a valid leaf is overwritten in place; an error comes
 * before the leaf store. */
static int32_t map(uintptr_t va, uint64_t len, uint64_t pa, uint32_t attr) {
    int i = index_of(va);
    assert(i >= 0 && len == 4096u);
    if (++g_maps == g_map_fail_on) return -35;
    /* The new page must already hold the code: other cores run it at once. */
    if (g_live && pa >= UINT64_C(0xa40000000))
        assert(!memcmp((void *)(g_lo + (uintptr_t)(pa - UINT64_C(0xa40000000))),
                       (void *)va, 4096u));
    g_pa[i] = pa; g_attr[i] = attr;
    return 0;
}
static int32_t unmap(uintptr_t va, uint64_t len) {
    int i = index_of(va);
    assert(i >= 0 && len == 4096u);
    ++g_unmaps; if (g_live) ++g_holes;
    g_pa[i] = 0u;
    return 0;
}
static void invalidate(void) {}
static int32_t delay(uint32_t t) { (void)t; return 0; }
static void *allocate(uint32_t n, uint32_t f) {
    (void)f; void *p = malloc(n);
    g_lo = ((uintptr_t)p + 4095u) & ~(uintptr_t)4095u; g_hi = (uintptr_t)p + n;
    return p;
}
static void release(void *p) { free(p); }

#define FX_BOOT_Z63 1
#define FX_BOOT_DRIVE 'A'
#define FX_BOOT_DELAY ((uintptr_t)delay)
#define FX_BOOT_ALLOCATE ((uintptr_t)allocate)
#define FX_BOOT_FREE ((uintptr_t)release)
#define FX_BOOT_OPEN 0u
#define FX_BOOT_READ 0u
#define FX_BOOT_CLOSE 0u
#define FX_BOOT_INVALIDATE_ALL ((uintptr_t)invalidate)
#define FX_BOOT_MAP ((uintptr_t)map)
#define FX_BOOT_UNMAP ((uintptr_t)unmap)
#define FX_BOOT_ATTRIBUTES ((uintptr_t)attributes)
#define FX_BOOT_CONTROL_ADDRESS ((uintptr_t)g_ctrl)
#define FX_BOOT_ALIAS_ADDRESS UINT64_C(0x70000000)
#define FX_NATIVE_TRANSLATION_IMPL_H
#define FX_TRANSLATE_EL1_READ 0u
#define FX_TRANSLATE_EL1_WRITE 1u
static inline uint64_t fx_translation_probe(uintptr_t va, uint64_t access) { return probe(va, access); }
#include "card_boot_native.h"
uint32_t z63_boot_read(void *c, int32_t fd, void *b, uint32_t n, uint32_t *a) {
    (void)c; (void)fd; (void)b; (void)n; *a = 0u; return 0u;
}
void fx_card_boot_clean(uintptr_t a, uint32_t b) { (void)a; (void)b; }
void fx_card_boot_sync_instructions(void) {}
uint64_t fx_card_boot_clock_ms(void *u) { (void)u; return 0u; }
#include "card_boot_native_host.c"

int main(void) {
    uint64_t origin[PAGES];
    memset(g_code, 0x5a, sizeof(g_code));
    for (uint32_t i = 0u; i < PAGES; ++i) {
        origin[i] = g_pa[i] = UINT64_C(0xa20000000) + i * 4096u; g_attr[i] = 0x27u;
    }
    const uintptr_t a = (uintptr_t)g_code, b = a + 4096u, c = b + 4096u;
    g_live = 1u;

    /* Claim: the copy goes live with no unmap, and the neighbour is untouched. */
    assert(fx_card_boot_ensure_ddr_copy(a, 4096u, 1u) == FX_OK);
    assert(g_unmaps == 0u && g_maps == 1u);
    assert(g_pa[0] != origin[0] && g_pa[1] == origin[1] && (g_attr[0] & 3u) == 3u);
    assert(fx_card_boot_ensure_ddr_copy(a, 4096u, 1u) == FX_OK && g_maps == 1u);

    /* A refused map leaves the stock page in place and the claim can be retried. */
    g_map_fail_on = g_maps + 1u;
    assert(fx_card_boot_ensure_ddr_copy(b, 4096u, 1u) == FX_IO);
    assert(g_pa[1] == origin[1] && g_attr[1] == 0x27u && g_unmaps == 0u);
    assert(fx_card_boot_ensure_ddr_copy(b, 4096u, 1u) == FX_OK && g_pa[1] != origin[1]);

    /* Per-page restore (hook removal) has no hole either. */
    assert(fx_card_boot_restore_page_origin(c, origin[2] + 0x100000u, 0x27u) == FX_OK);
    assert(g_pa[2] == origin[2] + 0x100000u);
    assert(fx_card_boot_restore_page_origin(c, origin[2], 0x27u) == FX_OK);

    /* Shutdown restore: a refused page keeps its running copy and is retried. */
    uint64_t copy = g_pa[0];
    g_map_fail_on = g_maps + 1u;
    assert(fx_card_boot_restore_code_pages() == FX_IO);
    assert(g_pa[0] == copy && g_pa[1] == origin[1]);
    assert(fx_card_boot_restore_code_pages() == FX_OK);
    for (uint32_t i = 0u; i < PAGES; ++i) assert(g_pa[i] == origin[i] && g_attr[i] == 0x27u);
    assert(g_unmaps == 0u && g_holes == 0u);
    return 0;
}
'''


class LivePageSwapTests(unittest.TestCase):
    def test_live_code_page_is_never_unmapped(self):
        cc = shutil.which('gcc') or shutil.which('clang') or shutil.which('cc')
        if not cc:
            self.skipTest('no host C compiler')
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='live-page-', dir=build) as tmp:
            folder = pathlib.Path(tmp)
            for name in ('card_boot_profile.h', 'native_translation_impl.h'):
                (folder / name).write_text('/* host test stub */\n', encoding='ascii')
            raw = (ROOT / 'src/card_boot_native.c').read_text(encoding='utf-8')
            clock = raw.index('uint64_t fx_card_boot_clock_ms(')
            after = raw.index('FxResult fx_card_boot_wait_ms(')
            clean = raw.index('void fx_card_boot_clean(')
            (folder / 'card_boot_native_host.c').write_text(
                raw[:clock] + raw[after:clean], encoding='utf-8')
            (folder / 'harness.c').write_text(HARNESS, encoding='ascii')
            binary = folder / 'harness.exe'
            built = subprocess.run(
                [cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                 '-I', str(folder), '-I', 'include', '-I', 'src', 'src/memory.c',
                 str(folder / 'harness.c'), '-o', str(binary)],
                cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == '__main__':
    unittest.main()
