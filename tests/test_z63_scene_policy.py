"""Exercise C2.01 scene selection with real recorder transitions and simulated camera RAM."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

if __package__:
    from .test_z63_milestone2_host import ROOT, STUB_PROFILE
else:
    from test_z63_milestone2_host import ROOT, STUB_PROFILE

PORT = ROOT / 'src/platform/z63_c201'
HARNESS = r'''
#include <assert.h>
#include "z63_scene_policy.h"

#define BIT(n) (UINT64_C(1) << (n))
static FxPortState port;
static FxZ63FeatureState fs;
static uint8_t ready, movie, screen = 1;
static uint32_t pipeline = 2, reads;
#ifndef OMIT_RECORDER
static uint32_t begin_on_read;
#endif
static uint64_t missing;

int fx_z63_app_ready(void) { return ready; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    assert(ready);
    ++reads;
#ifndef OMIT_RECORDER
    if (reads == begin_on_read) fx_z63_recording_begin();
#endif
    if (at == missing) return 0;
    if (at == Z63_GRID_MODE_ADDR && bytes == 1) return &movie;
    if (at == Z63_DS_SHOOTING_SCREEN && bytes == 1) return &screen;
    if (at == Z63_DS_PIPE_STATE && bytes == 4) return (const uint8_t *)&pipeline;
    assert(0);
    return 0;
}

int main(void)
{
    const uint64_t photo = BIT(22) | BIT(38);
    const uint64_t video = BIT(4) | BIT(7) | BIT(11) | BIT(26) | BIT(39) | BIT(42) | BIT(50) | BIT(52) | BIT(53);
    const uint64_t shared = BIT(2) | BIT(13) | BIT(24) | BIT(29) | BIT(49) | BIT(46) | BIT(16) | BIT(43) | BIT(6);
    const uint64_t all = shared | video | photo;
    port.feature_state = &fs;
#ifdef OMIT_RECORDER
    ready = 1;
    assert(!fx_z63_recording_phase && fx_z63_scene_mask(&port) == all && !reads);
#else
    assert(fx_z63_scene_mask(&port) == all && !reads);
    ready = 1;
    assert(fx_z63_scene_mask(&port) == (shared | photo));
    movie = 1;
    assert(fx_z63_scene_mask(&port) == (shared | video));  /* before PREPARE */
    movie = 2;
    assert(fx_z63_scene_mask(&port) == all);
    movie = 0;
    screen = 0;
    assert(fx_z63_scene_mask(&port) == all);
    screen = 1;
    pipeline = 0;
    assert(fx_z63_scene_mask(&port) == all);
    pipeline = 2;
    missing = Z63_GRID_MODE_ADDR;
    assert(fx_z63_scene_mask(&port) == all);
    missing = Z63_DS_SHOOTING_SCREEN;
    assert(fx_z63_scene_mask(&port) == all);
    missing = Z63_DS_PIPE_STATE;
    assert(fx_z63_scene_mask(&port) == all);
    missing = 0;

    /* Sparse worker slots, a non-scene owner and a parked worker from the previous boot. */
    static _Atomic(FxPortModuleWorker *) workers[5];
    port.capacity = fs.menu2.catalog_count = 5;
    port.workers = workers;
    port.deferred_slots = BIT(4);
    fs.menu2.boot_bits[0] = 53;
    fs.menu2.boot_bits[1] = 4;
    fs.menu2.boot_bits[2] = 22;
    fs.menu2.boot_bits[3] = 41;
    fs.menu2.boot_bits[4] = 52;
    workers[0] = workers[2] = workers[3] = workers[4] = (FxPortModuleWorker *)&port;
    fx_z63_recording_begin();
    assert(fx_z63_scene_mask(&port) == 0);  /* no cold start during a take */
    fx_z63_recording_stopped();
    port.boot_settled = 1;
    assert(fx_z63_scene_mask(&port) == (shared | photo | BIT(53)));
    movie = 1;
    assert(fx_z63_scene_mask(&port) == (shared | video | BIT(22)));

    const uint64_t held = BIT(53) | BIT(22);
    begin_on_read = reads + 1;  /* recording starts while sampling mode */
    assert(fx_z63_scene_mask(&port) == held);
    uint32_t session = fx_z63_recording_session();
    assert(session && fx_z63_recording_phase() == FX_Z63_RECORDING_PREPARE);
    fx_z63_recording_opened(session, 1);
    fx_z63_recording_resolve(session, 1, 1, 1);
    assert(fx_z63_recording_phase() == FX_Z63_RECORDING_ACTIVE);
    missing = Z63_GRID_MODE_ADDR;
    assert(fx_z63_scene_mask(&port) == held);
    assert(fx_z63_recording_stopping() == session);
    assert(fx_z63_scene_mask(&port) == held);
    fx_z63_recording_finish(session);
    missing = 0;
    assert(fx_z63_scene_mask(&port) == (shared | video | BIT(22)));
#endif
    return 0;
}
'''


class ScenePolicyTests(unittest.TestCase):
    def test_preload_and_hold(self):
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang required')
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            (out / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            flags = [cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DFX_CARD_PORT_INPUTS=1',
                     f'-I{out}', f'-I{ROOT / "include"}', f'-I{PORT}', f'-I{PORT.parent / "common"}']
            exe = out / ('scene.exe' if os.name == 'nt' else 'scene')
            for source in ('-DOMIT_RECORDER', PORT / 'module_services/recording_state.c'):
                with self.subTest(recorder=source):
                    subprocess.run([*flags, '-x', 'c', '-', source, '-o', exe],
                                   input=HARNESS, text=True, check=True)
                    subprocess.run([exe], check=True, timeout=10)


if __name__ == '__main__':
    unittest.main()
