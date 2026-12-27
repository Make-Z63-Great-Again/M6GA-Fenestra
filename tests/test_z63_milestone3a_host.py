"""Host unit tests for Milestone 3A Z6III module_services (all 17 portable services)."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'

ALL_MS_SOURCES = [
    'services.c',
    'language.c', 'core/language.c',
    'grid.c', 'core/grid.c',
    'shutter_sound.c', 'core/shutter_sound.c',
    'orientation.c', 'core/video_orientation.c',
    'power_status.c', 'core/power_status.c',
    'highlight_metering.c', 'core/highlight_metering.c',
    'af_subjects.c', 'core/af_subjects.c',
    'subject_prefer.c', 'core/subject_prefer.c',
    'ui_theme.c', 'core/ui_theme.c', 'core/ui_theme_assets.c',
    'record_sound.c', 'core/record_sound.c', 'core/record_sound_dsp.c',
    'photo_finish.c', 'core/photo_finish.c',
    'display_scene.c', 'core/display_scene.c',
    'stabilizer_guide.c', 'core/stabilizer_guide.c', 'core/stabilizer_guide_draw.c',
    'recording_state.c', 'rewrite_port.c', 'video_rates.c',
    'module_memory.c', 'core/module_memory.c',
    'rewrite/h265_quality/src/h265_quality_port.c',
    'rewrite/h265_quality/src/h265_quality_rule.c',
    'rewrite/h265_quality/src/h265_quality_state.c',
    'rewrite/prores_grades/src/prores_grades_writer.c',
    'rewrite/prores_grades/src/prores_grades_description.c',
    'rewrite/prores_grades/src/prores_grades_rate.c',
]

MS_INCLUDES = [
    ROOT / 'include',
    MS,
    MS / 'port_abi',
    MS / 'core',
    MS / 'rewrite/common',
    MS / 'rewrite/h265_quality',
    MS / 'rewrite/h265_quality/src',
    MS / 'rewrite/prores_grades',
    MS / 'rewrite/prores_grades/src',
]

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "services.h"
#include "ms_addrs.h"
#include "recording_state.h"
#include "port_record_sound.h"
#include "core/record_sound_dsp.h"
#include "port_module_memory.h"
#include "port_video_rates.h"
#include "port_ui_theme.h"
#include "port_stabilizer_guide.h"

static int g_master_on = 1;
static uint8_t g_fake_mem[16384];
static uint64_t g_pool[4] = {1u, 11u << 20, Z63_MM_GENERAL_BEGIN, 0u};

int fx_z63_port_master_on(void) { return g_master_on; }
int fx_z63_app_ready(void) { return 1; }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t a, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)b; (void)w; return FX_OK;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *d, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)d; (void)b; (void)w; return FX_OK;
}
uint64_t fx_test_ticks(void) { return 24000000u; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == Z63_MM_POOLS) return (const volatile uint8_t *)g_pool;
    /* Return non-stock branch word (b -> 0x14000000) for route checks */
    g_fake_mem[0] = 0x00; g_fake_mem[1] = 0x00; g_fake_mem[2] = 0x00; g_fake_mem[3] = 0x14;
    return g_fake_mem;
}

static FxNamedBinding make_b(uint32_t id) {
    FxNamedBinding b;
    memset(&b, 0, sizeof(b));
    b.bytes = id;
    return b;
}

int main(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q; FxServiceReply a;
    uint64_t cookie = 0u;

    /* 1. Master switch gating for new 3A services */
    uint32_t m3a[] = {
        FX_Z63_MS_UI_THEME, FX_Z63_MS_RECORD_SOUND, FX_Z63_MS_PHOTO_FINISH,
        FX_Z63_MS_PHOTO_LOG, FX_Z63_MS_STABILIZER, FX_Z63_MS_H265_RATE,
        FX_Z63_MS_PRORES_GRADE, FX_Z63_MS_MODULE_MEMORY, FX_Z63_MS_DISPLAY_SCENE,
    };
    g_master_on = 0;
    for (uint32_t i = 0u; i < 9u; ++i) {
        FxNamedBinding b = make_b(m3a[i]);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b, &own, 100u + i, &cookie, 0, 0) == FX_INTERRUPTED);
    }
    g_master_on = 1;

    /* 2. module.memory QUERY returns pool stats; BORROW cleanly returns FX_CAPABILITY */
    FxNamedBinding b_mm = make_b(FX_Z63_MS_MODULE_MEMORY);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_mm, &own, 1u, &cookie, 0, 0) == FX_OK);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = PORT_MEMORY_QUERY;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_mm, &own, 1u, &cookie, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(PortMemoryInfo));
    PortMemoryInfo mi; memcpy(&mi, a.data, sizeof(mi));
    assert(mi.abi == PORT_MEMORY_VERSION && mi.lendable > 0u && mi.largest > 0u);
    PortMemoryRequest mr = {4096u, 0u};
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = PORT_MEMORY_BORROW; q.bytes = sizeof(mr); memcpy(q.data, &mr, sizeof(mr));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_mm, &own, 1u, &cookie, &q, &a) == FX_CAPABILITY);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b_mm, &own, 1u, &cookie, 0, 0) == FX_OK);

    /* 3. record_sound DSP sanity */
    RfxState st; rfx_reset(&st);
    RfxSet set = {.channel = 0u, .cut = 1u, .gain = 1u};
    int16_t pcm[64];
    for (int i = 0; i < 64; ++i) pcm[i] = (i & 1) ? 1000 : -1000;
    rfx_run16(&st, &set, pcm, 32u);

    /* 4. recording_state transitions */
    assert(fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE);
    assert(fx_z63_recording_session() == 0u);
    fx_z63_recording_begin();
    uint32_t sid = fx_z63_recording_session();
    assert(sid != 0u && fx_z63_recording_phase() == FX_Z63_RECORDING_PREPARE);
    fx_z63_recording_stopping();
    assert(fx_z63_recording_phase() == FX_Z63_RECORDING_FINISHING);
    fx_z63_recording_stopped();
    assert(fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE && fx_z63_recording_session() == 0u);

    /* 5. Attach/detach sanity for all remaining 3A services + tick + stop_all */
    uint64_t cookies[9] = {0};
    for (uint32_t i = 0u; i < 9u; ++i) {
        FxNamedBinding b = make_b(m3a[i]);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b, &own, 200u + i, &cookies[i], 0, 0) == FX_OK);
    }
    fx_z63_module_services_tick();
    fx_z63_module_services_stop_all();
    for (uint32_t i = 0u; i < 9u; ++i) {
        FxNamedBinding b = make_b(m3a[i]);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b, &own, 200u + i, &cookies[i], 0, 0) == FX_OK);
    }

    printf("Z63 MILESTONE 3A HOST TESTS PASS\n");
    return 0;
}
'''


class Z63Milestone3AHostTests(unittest.TestCase):
    def test_all_3a_services_dispatch_dsp_and_rollback(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            stubs = (ROOT / 'tests/z63_extra_service_stubs.h').read_text(encoding='utf-8')
            src.write_text(HARNESS + stubs, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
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
