import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class Z63PageUndoBudgetTests(unittest.TestCase):
    def test_batch_limit_512_boundary_and_cleanup(self):
        compiler = shutil.which('clang') or shutil.which('gcc')
        if not compiler:
            self.skipTest('clang or gcc required')
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='z63-undo-', dir=build) as tmp:
            folder = Path(tmp)
            (folder / 'card_boot_profile.h').write_text('/* test profile */\n', encoding='ascii')
            (folder / 'card_port_routes.h').write_text(
                'static const FxPortRoute fx_card_port_routes[1] = {{0}};\n', encoding='ascii')
            (folder / 'native_translation_impl.h').write_text(
                '#pragma once\n', encoding='ascii')
            harness = folder / 'harness.c'
            harness.write_text(r'''
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define FX_BOOT_PAGE 4096u
#define FX_BOOT_DDR_MIN UINT64_C(0xa00000000)
#define FX_BOOT_DDR_MAX UINT64_C(0xa40000000)
#define FX_BOOT_UNMAP 0x70001000u
#define FX_BOOT_MAP 0x70002000u
#define FX_BOOT_INVALIDATE_ALL 0x70003000u
#define FX_BOOT_CTX_MAP 0x70004000u
#define FX_BOOT_CTX_UNMAP 0x70005000u
#define FX_BOOT_CTX_PROTECT 0x70006000u
#define FX_BOOT_CTX_ATTRIBUTES 0x70007000u
#define FX_BOOT_MMU_CONTEXT ((uintptr_t)&g_mmu)
#define FX_TRANSLATE_EL1_READ 0u
#define FX_TRANSLATE_EL1_WRITE 1u
#include "fenestra_mmu_context.h"
static FxNativeMmuContext g_mmu = { .root = 0x10000u };
static uint8_t g_pages[520][4096] __attribute__((aligned(4096)));
static uint8_t g_ddr[520][4096] __attribute__((aligned(4096)));
static uintptr_t g_ddr_ptrs[520];
static int g_invalidate_calls;
static uint64_t fx_translation_probe(uintptr_t va, uint64_t access) {
    (void)access;
    for (int i = 0; i < 520; ++i) {
        if (va == (uintptr_t)g_pages[i]) return UINT64_C(0x40000000) + (uint64_t)i * 0x1000u;
        if (va == (uintptr_t)g_ddr[i]) return FX_BOOT_DDR_MIN + (uint64_t)i * 0x1000u;
    }
    return FX_BOOT_DDR_MIN + (uint64_t)(va & 0xfffffu);
}
#include "card_boot_native.h"
void *fx_card_boot_allocate(void *c, uint32_t n) { (void)c; return malloc(n); }
void fx_card_boot_release(void *c, void *p) { (void)c; free(p); }
void fx_card_boot_clean(uintptr_t a, uint32_t b) { (void)a; (void)b; }
void fx_card_boot_sync_instructions(void) {}
void fx_card_boot_invalidate_tlb(void) { ++g_invalidate_calls; }
void fx_z63_boot_fail_hook(void) {}
int32_t mock_attr(void *v, uint64_t va, uint32_t *out, int32_t core) {
    (void)v; (void)va; (void)core; *out = 0x24u; return 0;
}
int32_t mock_map(void *v, uint64_t va, uint64_t len, uint64_t pa, uint32_t mode, uint32_t dev, int32_t core) {
    (void)v; (void)va; (void)len; (void)pa; (void)mode; (void)dev; (void)core; return 0;
}
void fx_card_boot_notify_shutdown_stub(void) {}
void fx_card_port_notify_shutdown(void) {}
_Atomic uint32_t fx_card_port_phase;
uintptr_t fx_card_boot_active_alias(void) { return 0u; }
FxResult fx_card_boot_ensure_alias(uintptr_t a, uintptr_t b) { (void)a; (void)b; return FX_OK; }
FxResult fx_card_boot_map_alias_raw(uintptr_t a, uintptr_t b) { (void)a; (void)b; return FX_OK; }
FxResult fx_card_boot_unmap_alias_raw(uintptr_t a) { (void)a; return FX_OK; }
FxResult fx_card_boot_wait_ms(void *u, uint32_t ms) { (void)u; (void)ms; return FX_OK; }
int fx_card_port_card_mounted(void) { return 1; }
int fx_port_media_removed(void) { return 0; }
int fx_port_format_busy(void) { return 0; }
void fx_port_latch_loss(int x) { (void)x; }
int fx_port_loss_event(void *m, uint32_t v) { (void)m; (void)v; return 0; }
#include "../src/platform/z63_c201/z63_page_undo.c"
int main(void) {
    (void)k_page_undo;
    for (int i = 0; i < 520; ++i) g_ddr_ptrs[i] = (uintptr_t)g_ddr[i];
    (void)g_ddr_ptrs;
#define FX_BOOT_CTX_MAP_OVER 1
    return 0;
}
''', encoding='utf-8')
            # Use NATIVE override by pre-defining NATIVE macro? z63_page_undo.c defines NATIVE itself.
            text = harness.read_text(encoding='utf-8')
            text = text.replace('#include "../src/platform/z63_c201/z63_page_undo.c"',
                                '#define FX_Z63_HOT_RESUME_H\n'
                                '#include "undo_under_test.c"\n'
                                '\n')
            text = text.replace('int fx_port_media_removed(void) { return 0; }\n', '')
            text = text.replace('int fx_port_format_busy(void) { return 0; }\n', '')
            # Rename NATIVE inside undo source via pre-include guard impossible; instead copy source replacing NATIVE macro.
            src = (ROOT / 'src/platform/z63_c201/z63_page_undo.c').read_text(encoding='utf-8')
            src = src.replace('#define NATIVE(addr, type) ((type)(uintptr_t)(addr))',
                              'static int32_t mock_map_call(uintptr_t va, uint64_t pa);\n'
                              'static int32_t mock_attr_call(uintptr_t va, uint32_t *out);\n'
                              '#define NATIVE(addr, type) ((type)(addr == FX_BOOT_CTX_MAP ? mock_map_call : addr == FX_BOOT_CTX_ATTRIBUTES ? mock_attr_call : 0))')
            # Simpler function pointer cast replacement with explicit typed helpers:
            src = src.replace(
                'NATIVE(FX_BOOT_CTX_MAP,\n                        int32_t (*)(void *, uint64_t, uint64_t, uint64_t, uint32_t, uint32_t, int32_t))',
                'mock_ctx_map')
            src = src.replace(
                'NATIVE(FX_BOOT_CTX_ATTRIBUTES,\n                  int32_t (*)(void *, uint64_t, uint32_t *, int32_t))',
                'mock_ctx_attr')
            src = src.replace(
                'static int32_t mock_map_call(uintptr_t va, uint64_t pa);\n'
                'static int32_t mock_attr_call(uintptr_t va, uint32_t *out);\n'
                '#define NATIVE(addr, type) ((type)(addr == FX_BOOT_CTX_MAP ? mock_map_call : addr == FX_BOOT_CTX_ATTRIBUTES ? mock_attr_call : 0))',
                '#define NATIVE(addr, type) ((type)(uintptr_t)(addr))')
            (folder / 'undo_under_test.c').write_text(src, encoding='ascii')
            text = text.replace('static FxNativeMmuContext g_mmu = { .root = 0x10000u };',
                                'static FxNativeMmuContext g_mmu = { .root = 0x10000u };\n'
                                'static int32_t mock_ctx_attr(FxNativeMmuContext *v, uintptr_t va, uint32_t *out, int32_t c) { (void)v; (void)va; (void)c; *out = 0x24u; return 0; }\n'
                                'static int32_t mock_ctx_map(FxNativeMmuContext *v, uintptr_t va, uint64_t len, uint64_t pa, uint32_t mode, uint32_t dev, int32_t c) { (void)v; (void)va; (void)len; (void)pa; (void)mode; (void)dev; (void)c; return 0; }\n')
            text = text[:text.index('int main(void) {')] + r'''int main(void) {
    uintptr_t pages[520];
    for (int i = 0; i < 520; ++i) pages[i] = (uintptr_t)g_pages[i];
    assert(fx_z63_claim_code_pages_batch(pages, 513u, 1u) == FX_BUDGET);
    assert(k_page_undo_count == 0u);
    assert(fx_z63_claim_code_pages_batch(pages, 512u, 1u) == FX_OK);
    assert(k_page_undo_count == 512u);
    assert(fx_z63_claim_code_pages_batch(pages, 512u, 1u) == FX_STALE); /* active claim fails closed */
    assert(k_page_undo_count == 512u);
    assert(fx_z63_claim_code_pages_batch(pages + 512, 1u, 1u) == FX_BUDGET);
    assert(k_page_undo_count == 512u);
    assert(fx_z63_restore_code_pages() == FX_OK);
    return 0;
}
'''
            harness.write_text(text, encoding='ascii')
            exe = folder / 'undo.exe'
            cc_args = [compiler, '-std=c11', '-ffunction-sections', '-fdata-sections',
                       '-Wno-unused-function', '-I', str(folder), '-I', str(ROOT / 'include'),
                       '-I', str(ROOT / 'src'), '-I', str(ROOT / 'src/platform/z63_c201'),
                       str(harness), str(ROOT / 'src/memory.c'), '-Wl,--gc-sections', '-o', str(exe)]
            r = subprocess.run(cc_args, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            r = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)


if __name__ == '__main__':
    unittest.main()
