"""Host unit tests and AArch64 freestanding PIE compile check for native_page_override."""
from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
NM_DIR = ROOT / 'src/platform/z63_c201/native_menus'
MS_DIR = ROOT / 'src/platform/z63_c201/module_services'
CLANG = os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'clang.exe')
FALLBACK_CLANG = Path(os.environ['FENESTRA_LLVM_BIN']) / 'clang' if os.environ.get('FENESTRA_LLVM_BIN') else None

RAW_ADDR_RE = re.compile(
    r'\b0x(?:4[01][0-9a-fA-F]{6}|a0[0-9a-fA-F]{7}|84[0-9a-fA-F]{7})(?:[uUlL]*)\b',
    re.I,
)

INCLUDES = [
    ROOT / 'include',
    ROOT / 'src',
    ROOT / 'src/platform/common',
    ROOT / 'src/platform/z63_c201',
    NM_DIR,
    MS_DIR,
    MS_DIR / 'port_abi',
]

# Minimal stub platform_port_profile.h for host & freestanding compile of port_state.h.
STUB_PROFILE = r'''
#ifndef FENESTRA_STUB_PLATFORM_PORT_PROFILE_H
#define FENESTRA_STUB_PLATFORM_PORT_PROFILE_H
#define FX_PORT_SETUP_PAGE_ID 1u
#define FX_PORT_STOCK_TEXT_COUNT 1u
#define FX_PORT_STOCK_LANGUAGE_COUNT 1u
#define FX_PORT_SETUP_STOCK_ROW_COUNT 1u
#define FX_PORT_PTP_VERSION_CODE 1u
#define FX_TARGET_MODEL "stub"
#define FX_TARGET_VERSION "0.0"
#endif
'''

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "native_page_override.h"

static FxNativePage g_stock_page;
static FxNativePage g_page_a;
static FxNativePage g_page_b;
static void *g_last_owner = NULL;
static uint32_t g_last_id = 0u;
static uint32_t g_stock_group = 99u;
static uint32_t g_stock_id = 0u;

FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id)
{
    g_stock_group = group;
    g_stock_id = id;
    return &g_stock_page;
}

static FxNativePage *override_a(void *owner, uint32_t page_id)
{
    g_last_owner = owner;
    g_last_id = page_id;
    return &g_page_a;
}

static FxNativePage *override_b(void *owner, uint32_t page_id)
{
    g_last_owner = owner;
    g_last_id = page_id;
    return &g_page_b;
}

static FxNativePage *override_null(void *owner, uint32_t page_id)
{
    g_last_owner = owner;
    g_last_id = page_id;
    return NULL;
}

/* Callback that queries fx_z63_page_original() while invoked (verifies lock released). */
static FxNativePage *override_calls_original(void *owner, uint32_t page_id)
{
    (void)owner;
    return fx_z63_page_original(2u, page_id);
}

/* Callback that re-entrantly registers another override (verifies no deadlock). */
static FxNativePage *override_reentrant(void *owner, uint32_t page_id)
{
    (void)owner;
    (void)page_id;
    int rc = fx_z63_menu_register_page_override(0x700u, override_a);
    assert(rc == 0);
    return &g_page_b;
}

#include "release_mode.h"
static void test_release_menu(void) {
    static const uint32_t ids[] = {0x2e11,0x2e12,0x2e13,0x2e14,0x2ece,0x2e15,0x2ea7,0x2ea8,0x2e16};
    static const uint32_t nav[] = {0x2ab,0x2ac,0x2b0,0x2b1,0x2b2,0x2b3,0x2b8,0x2ca,
                                   0x2cb,0x2cc,0x2cd,0x2db,0x2ae,0x338,0x3f2};
    FxNativeRow rows[9] = {0};
    FxNativeEvent actions[9][15] = {0};
    uintptr_t ev[9];
    for (unsigned i=0; i<9; ++i) {
        rows[i].word[6] = ids[i];
        ev[i] = (uintptr_t)actions[i];
        for (unsigned j=0; j<15; ++j) {
            actions[i][j].event = nav[j];
            actions[i][j].callback = j==5 || j==6 || j==11 ? 100+i : j;
        }
    }
    FxNativeDescriptor d = {.flags=0x80001008u, .rows=(uintptr_t)rows,
        .events=(uintptr_t)ev, .count=9, .header=1};
    FxNativePage stock = {.identity=0x008d0002u, .descriptor=(uintptr_t)&d, .selected=6};
    FxZ63ReleaseMenu projected = {0};
    FxNativePage *p = fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014);
    assert(p && p!=&stock && p->descriptor==(uintptr_t)&projected.desc);
    assert(d.count==9 && projected.desc.count==10 && stock.selected==6 && p->selected==7);
    assert(projected.desc.rows==(uintptr_t)projected.rows && projected.desc.events==(uintptr_t)projected.events);
    for (unsigned i=0; i<9; ++i) {
        unsigned j = i + (i>=6);
        assert(!memcmp(&projected.rows[j], &rows[i], sizeof(*rows)));
        assert(projected.events[j]==ev[i] && rows[i].word[6]==ids[i]);
    }
    assert(projected.rows[6].word[0]==3400 && projected.rows[6].word[1]==3401);
    assert(projected.rows[6].word[6]==0x7e45 && projected.events[6]==(uintptr_t)projected.actions);
    for (unsigned j=0; j<15; ++j) {
        if (j==5 || j==6 || j==9 || j==11) {
            assert(projected.actions[j].callback==42 && projected.actions[j].next==0x7014);
        } else assert(!memcmp(&projected.actions[j], &actions[5][j], sizeof(FxNativeEvent)));
    }
    assert(!fx_z63_release_project(&projected, p, 3400, 0x7e45, 42, 0x7014));
    stock.tail = 6; stock.selected = 0; stock.count = 9;
    assert(fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014));
    assert(p->tail == 7 && p->selected == 0 && p->count == 10 && stock.count == 9);
    stock.selected = 3;
    assert(!fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014));
    stock.tail = 0;
    rows[6].word[6] = 0;
    assert(!fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014));
    rows[6].word[6] = ids[6];
    actions[5][14].event = 0;
    assert(!fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014));
    actions[5][14].event = 0x3f2;
    actions[5][0].event = actions[6][0].event = 0x2b3;
    assert(!fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014));
    actions[5][0].event = actions[6][0].event = nav[0];
    actions[5][0].callback = actions[6][0].callback = 105;
    assert(!fx_z63_release_project(&projected, &stock, 3400, 0x7e45, 42, 0x7014));
}

int main(void)
{
    test_release_menu();
    int sentinel = 0x1234;
    void *owner = &sentinel;

    /* Invalid page IDs fail closed */
    assert(fx_z63_menu_register_page_override(0u, override_a) < 0);
    assert(fx_z63_menu_register_page_override(0x10000u, override_a) < 0);
    assert(fx_z63_menu_register_page_override(0u, NULL) < 0);
    assert(fx_z63_menu_register_page_override(0x10000u, NULL) < 0);

    /* Idempotent unregister on empty table succeeds */
    assert(fx_z63_menu_register_page_override(0x123u, NULL) == 0);

    /* Register and lookup */
    assert(fx_z63_menu_register_page_override(0x123u, override_a) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x123u) == &g_page_a);
    assert(g_last_owner == owner && g_last_id == 0x123u);

    /* Upper bits of page_id masked to 16-bit */
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0xabcd0123u) == &g_page_a);
    assert(g_last_id == 0x123u);

    /* group != 2 ignored */
    g_last_owner = NULL;
    assert(fx_z63_menu_lookup_page_override(owner, 0u, 0x123u) == NULL);
    assert(fx_z63_menu_lookup_page_override(owner, 1u, 0x123u) == NULL);
    assert(fx_z63_menu_lookup_page_override(owner, 3u, 0x123u) == NULL);
    assert(g_last_owner == NULL);

    /* page_id == 0 (after masking) ignored */
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0u) == NULL);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x12340000u) == NULL);

    /* Update/replace existing page_id */
    assert(fx_z63_menu_register_page_override(0x123u, override_b) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x123u) == &g_page_b);

    /* NULL return falls back cleanly */
    assert(fx_z63_menu_register_page_override(0x123u, override_null) == 0);
    g_last_owner = NULL;
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x123u) == NULL);
    assert(g_last_owner == owner && g_last_id == 0x123u);

    /* Callback calling fx_z63_page_original() works and passes args through */
    assert(fx_z63_menu_register_page_override(0x456u, override_calls_original) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x456u) == &g_stock_page);
    assert(g_stock_group == 2u && g_stock_id == 0x456u);

    /* Direct fx_z63_page_original forwarding */
    assert(fx_z63_page_original(5u, 0x99u) == &g_stock_page);
    assert(g_stock_group == 5u && g_stock_id == 0x99u);

    /* Unregister removes entry */
    assert(fx_z63_menu_register_page_override(0x123u, NULL) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x123u) == NULL);
    assert(fx_z63_menu_register_page_override(0x456u, NULL) == 0);

    /* Table-full fail-closed (fill all 24 slots, 25th fails, replace still ok) */
    for (uint32_t i = 0u; i < FX_Z63_PAGE_OVERRIDE_SLOTS; ++i)
        assert(fx_z63_menu_register_page_override(0x100u + i, override_a) == 0);
    assert(fx_z63_menu_register_page_override(0x200u, override_a) < 0);
    assert(fx_z63_menu_register_page_override(0x100u, override_b) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x100u) == &g_page_b);

    /* Unregister frees a slot so a new page can register */
    assert(fx_z63_menu_register_page_override(0x105u, NULL) == 0);
    assert(fx_z63_menu_register_page_override(0x200u, override_b) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x200u) == &g_page_b);

    /* Clear removes all entries */
    fx_z63_menu_clear_page_overrides();
    for (uint32_t i = 0u; i < FX_Z63_PAGE_OVERRIDE_SLOTS; ++i)
        assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x100u + i) == NULL);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x200u) == NULL);

    /* Re-entrant registration from inside callback does not deadlock */
    assert(fx_z63_menu_register_page_override(0x600u, override_reentrant) == 0);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x600u) == &g_page_b);
    assert(fx_z63_menu_lookup_page_override(owner, 2u, 0x700u) == &g_page_a);

    fx_z63_menu_clear_page_overrides();
    printf("PASS native_page_override\n");
    return 0;
}
'''


def find_clang() -> str | None:
    if Path(CLANG).is_file():
        return CLANG
    if FALLBACK_CLANG.is_file():
        return str(FALLBACK_CLANG)
    return shutil.which('clang')


class NativePageOverrideTests(unittest.TestCase):
    def test_r_arch_11_no_raw_firmware_addrs(self) -> None:
        for name in ('native_page_override.h', 'native_page_override.c'):
            text = (NM_DIR / name).read_text(encoding='utf-8')
            hits = RAW_ADDR_RE.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {name}: {hits}')

    def test_weak_extern_signatures_match_af_overlay(self) -> None:
        af = (MS_DIR / 'af_overlay.c').read_text(encoding='utf-8')
        hdr = (NM_DIR / 'native_page_override.h').read_text(encoding='utf-8')
        self.assertIn('typedef FxNativePage *(*FxAfPageOverrideFn)(void *owner, uint32_t page_id);', af)
        self.assertIn('typedef FxNativePage *(*FxZ63PageOverrideFn)(void *owner, uint32_t page_id);', hdr)
        self.assertIn('fx_z63_menu_register_page_override(uint32_t page_id,', af)
        self.assertIn('int fx_z63_menu_register_page_override(uint32_t page_id, FxZ63PageOverrideFn fn);', hdr)
        self.assertIn('FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);', af)
        self.assertIn('FxNativePage *fx_z63_page_original(uint32_t group, uint32_t id);', hdr)

    def test_aarch64_freestanding_pie_compile_with_af_overlay(self) -> None:
        clang = find_clang()
        self.assertIsNotNone(clang, 'clang not found')
        with tempfile.TemporaryDirectory(prefix='npo-a64-') as tmp:
            stub_dir = Path(tmp) / 'stub'
            stub_dir.mkdir()
            (stub_dir / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            inc_flags = [f'-I{stub_dir}', *[f'-I{p}' for p in INCLUDES]]
            for src in (NM_DIR / 'native_page_override.c', MS_DIR / 'af_overlay.c'):
                obj = Path(tmp) / (src.name + '.o')
                cmd = [
                    clang, '--target=aarch64-none-elf',
                    '-fpie', '-ffreestanding', '-DFX_FREESTANDING',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                    '-mgeneral-regs-only',
                    *inc_flags, '-c', str(src), '-o', str(obj),
                ]
                res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
                self.assertEqual(res.returncode, 0, f'{src.name} failed:\n{res.stdout}{res.stderr}')

            # Type-check both TUs together via a single clang check header inclusion
            combo = Path(tmp) / 'combo_check.c'
            combo.write_text(
                '#include "native_page_override.h"\n'
                '#include "' + str((MS_DIR / 'af_overlay.c').resolve()).replace('\\', '/') + '"\n',
                encoding='utf-8',
            )
            cmd = [
                clang, '--target=aarch64-none-elf',
                '-fpie', '-ffreestanding', '-DFX_FREESTANDING',
                '-O2', '-Wall', '-Wextra', '-Werror',
                '-mgeneral-regs-only',
                *inc_flags, '-fsyntax-only', str(combo),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'af_overlay signature mismatch:\n{res.stdout}{res.stderr}')

    def test_host_behavior(self) -> None:
        clang = find_clang()
        self.assertIsNotNone(clang, 'clang not found')
        with tempfile.TemporaryDirectory(prefix='npo-host-') as tmp:
            stub_dir = Path(tmp) / 'stub'
            stub_dir.mkdir()
            (stub_dir / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            inc_flags = [f'-I{stub_dir}', *[f'-I{p}' for p in INCLUDES]]
            harness = Path(tmp) / 'harness.c'
            exe = Path(tmp) / 'harness.exe'
            harness.write_text(HARNESS, encoding='utf-8')
            cmd = [
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                *inc_flags,
                str(NM_DIR / 'native_page_override.c'), str(ROOT / 'src/native_menu.c'), str(ROOT / 'src/memory.c'),
                str(harness),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'host build failed:\n{res.stdout}{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
            self.assertEqual(run.returncode, 0, f'host run failed:\n{run.stdout}{run.stderr}')
            self.assertIn('PASS native_page_override', run.stdout)


if __name__ == '__main__':
    unittest.main()
