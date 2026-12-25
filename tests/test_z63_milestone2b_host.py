"""Host unit tests for Milestone 2B Z6III module_services dispatcher & 8 services."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "port_language.h"
#include "port_grid.h"
#include "port_wav_shutter.h"
#include "port_orientation.h"
#include "port_power_status.h"
#include "port_highlight_metering.h"
#include "port_subjects.h"
#include "port_subject_prefer.h"
#include "ms_addrs.h"

static int g_master_on = 1;
static uint8_t g_fake_mem[16384];
static uint32_t g_lang_prop = 0u, g_lang_locale = 0u;
static uint8_t g_grid_mode = 0u;
static uint32_t g_power_rec[35];

int fx_z63_port_master_on(void) { return g_master_on; }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t a, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)b; (void)w; return FX_OK;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *d, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)d; (void)b; (void)w; return FX_OK;
}
uint64_t fx_test_ticks(void) { return 24000000u; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == Z63_LANG_PROP_ADDR) return (const volatile uint8_t *)&g_lang_prop;
    if (at == Z63_LANG_LOCALE_ADDR) return (const volatile uint8_t *)&g_lang_locale;
    if (at == Z63_GRID_MODE_ADDR) return (const volatile uint8_t *)&g_grid_mode;
    if (at == Z63_POWER_RECORD_ADDR) return (const volatile uint8_t *)g_power_rec;
    /* Route check bytes: return non-stock branch word (b -> 0x14000000) */
    g_fake_mem[0] = 0x00; g_fake_mem[1] = 0x00; g_fake_mem[2] = 0x00; g_fake_mem[3] = 0x14;
    return g_fake_mem;
}

extern uint32_t fx_shutter_split_single;
extern uint32_t fx_lang_unlock_active;
extern uint32_t fx_z63_grid_property(uint32_t id);

static FxNamedBinding make_b(uint32_t id) {
    FxNamedBinding b;
    memset(&b, 0, sizeof(b));
    b.bytes = id;
    return b;
}

int main(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q; FxServiceReply a;
    uint64_t cookie = 0u, cookie2 = 0u;

    /* 1. Master switch gating */
    FxNamedBinding b_lang = make_b(FX_Z63_MS_LANGUAGE);
    g_master_on = 0;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 1u, &cookie, 0, 0) == FX_INTERRUPTED);
    g_master_on = 1;

    /* 2. Single-user lease + language unlock + stop rollback */
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 1u, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 2u, &cookie2, 0, 0) == FX_BUSY);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    LanguageSet ls = {LANG_PRESET_ZHCN, 0u};
    q.arg[2] = LANG_SET; q.bytes = sizeof(ls); memcpy(q.data, &ls, sizeof(ls));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_lang, &own, 1u, &cookie, &q, &a) == FX_OK);
    assert(fx_lang_unlock_active == 1u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b_lang, &own, 1u, &cookie, 0, 0) == FX_OK);
    assert(fx_lang_unlock_active == 0u);
    /* Second user can attach cleanly after detach; verify LANG_SET_CUSTOM validation & rollback */
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 2u, &cookie2, 0, 0) == FX_OK);
    uint32_t orig_prop = g_lang_prop, orig_loc = g_lang_locale;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    LanguageCustom bad_c = {0x40u, 0u};
    q.arg[2] = LANG_SET_CUSTOM; q.bytes = sizeof(bad_c); memcpy(q.data, &bad_c, sizeof(bad_c));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_lang, &own, 2u, &cookie2, &q, &a) == FX_ARGUMENT);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    LanguageCustom good_c = {0x08u, 3u};
    q.arg[2] = LANG_SET_CUSTOM; q.bytes = sizeof(good_c); memcpy(q.data, &good_c, sizeof(good_c));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_lang, &own, 2u, &cookie2, &q, &a) == FX_OK);
    LanguageStatus st;
    assert(a.bytes == sizeof(st));
    memcpy(&st, a.data, sizeof(st));
    assert(st.preset == LANG_PRESET_CUSTOM && st.unlocked == 1u && st.prop == 0x08u && st.locale == 3u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_PANIC, &b_lang, &own, 2u, &cookie2, 0, 0) == FX_OK);
    assert(fx_lang_unlock_active == 0u && g_lang_prop == orig_prop && g_lang_locale == orig_loc);

    /* 3. Grid override + stop rollback */
    FxNamedBinding b_grid = make_b(FX_Z63_MS_GRID);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_grid, &own, 3u, &cookie, 0, 0) == FX_OK);
    memset(&q, 0, sizeof(q));
    GridSet gs = {5u, 3u};
    q.arg[2] = GRID_SET; q.bytes = sizeof(gs); memcpy(q.data, &gs, sizeof(gs));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_grid, &own, 3u, &cookie, &q, &a) == FX_OK);
    assert(fx_z63_grid_property(0x2001801u) == 5u);
    g_grid_mode = 1u;
    assert(fx_z63_grid_property(0x2001869u) == 3u);
    g_grid_mode = 0u;
    fx_z63_module_services_stop_all();
    assert(fx_z63_grid_property(0x2001801u) == 0u);

    /* 4. Power status shared service */
    FxNamedBinding b_pwr = make_b(FX_Z63_MS_POWER_STATUS);
    memset(g_power_rec, 0, sizeof(g_power_rec));
    g_power_rec[0] = 1u; g_power_rec[1] = 1u; g_power_rec[0x34 / 4] = 88u; g_power_rec[0x20 / 4] = 1u;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_pwr, &own, 4u, &cookie, 0, 0) == FX_OK);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = PORT_POWER_READ;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_pwr, &own, 4u, &cookie, &q, &a) == FX_OK);
    assert(a.bytes >= sizeof(PortPowerInfo));
    PortPowerInfo ps; memcpy(&ps, a.data, sizeof(ps));
    assert(ps.source == PORT_POWER_BATTERY && ps.percent == 88u && (ps.flags & PORT_POWER_EXHAUSTED) == 0u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b_pwr, &own, 4u, &cookie, 0, 0) == FX_OK);

    /* 5. Shutter sound, orientation, highlight, af_subjects, af_prefer attach/detach sanity */
    uint32_t rest[] = {FX_Z63_MS_SHUTTER_SOUND, FX_Z63_MS_ORIENTATION, FX_Z63_MS_HIGHLIGHT, FX_Z63_MS_AF_SUBJECTS, FX_Z63_MS_AF_PREFER};
    for (uint32_t i = 0u; i < 5u; ++i) {
        FxNamedBinding b = make_b(rest[i]);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b, &own, 10u + i, &cookie, 0, 0) == FX_OK);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b, &own, 10u + i, &cookie, 0, 0) == FX_OK);
    }

    printf("Z63 MILESTONE 2B HOST TESTS PASS\n");
    return 0;
}
'''


class Z63Milestone2BHostTests(unittest.TestCase):
    def test_module_services_dispatch_and_rollback(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
            from tests.test_z63_milestone3a_host import ALL_MS_SOURCES, MS_INCLUDES
            sources = [str(src), str(ROOT / 'src/memory.c'), *(str(MS / s) for s in ALL_MS_SOURCES)]
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                *(f'-I{p}' for p in MS_INCLUDES),
                *sources, '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)


if __name__ == '__main__':
    unittest.main()
