"""Exercise loader idle, cancellation, STOP timeout and isolation with controlled worker states."""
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
#include "z63_features.h"
#include "z63_debug_control.h"
#include "native_menus/menu2_projection.h"
#include "z63_reclaim.h"

static FxPortState port;
static FxZ63FeatureState fs;
static FxPlatformOwner owners[2];
static _Atomic(FxPortModuleWorker *) workers[2];
static _Atomic(FxPlatformOwner *) owner_slots[2];
static uint32_t phase, requested, released, idle, connected;
static FxResult release_status;
uint64_t fx_z63_debug_session(void) { return connected; }
int fx_z63_debug_ctrl_quiesced(FxPortState *s) { return s == &port && !connected; }
int fx_z63_pixel_idle(FxPortState *s) { return s == &port && idle; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { assert(w); return phase; }
void fx_port_worker_shutdown(FxPortModuleWorker *w) {
    assert(w && phase == FX_PORT_WORKER_ACTIVE);
    phase = FX_PORT_WORKER_STOPPING;
    ++requested;
}
FxResult fx_port_worker_reclaim(FxPortModuleWorker *w, uint32_t *bytes) {
    assert(w && phase == FX_PORT_WORKER_QUIESCED);
    if (release_status != FX_OK) return release_status;
    *bytes = 1000u;
    ++released;
    return FX_OK;
}
static void tick(uint64_t now) { fx_z63_reclaim_tick(&port, &fs, now, 1000); }
int main(void) {
    port.capacity = 2; port.workers = workers; port.owners = owner_slots;
    fs.pixel_slot = 1; fs.debug_slot = 2;
    for (unsigned i = 0; i < 2; ++i) {
        owner_slots[i] = &owners[i]; workers[i] = (FxPortModuleWorker *)&owners[i];
    }
    for (unsigned i = 0; i < 100; ++i) {
        const unsigned k = i % 2;
        port.reclaim_slots = 1u << k;
        port.deferred_slots = 0;
        phase = FX_PORT_WORKER_ACTIVE;
        fs.pixel_ticket = PX_STARTED;
        idle = 1; connected = 0;
        tick(1); tick(5000);
        assert(requested == i);
        idle = 0; connected = 1; tick(5010);
        idle = 1; connected = 0; tick(9000);
        owners[k].native_ui = 1; tick(15000);
        owners[k].native_ui = 0; tick(16000);
        assert(requested == i);
        tick(21000); tick(21001);
        assert(requested == i + 1 && released == i && fs.stopping_slots == port.reclaim_slots);
        assert(!port.deferred_slots);
        phase = FX_PORT_WORKER_QUIESCED;
        release_status = FX_BUSY; tick(21100);
        assert(!port.deferred_slots);
        release_status = FX_OK; tick(21200); tick(21300);
        assert(port.deferred_slots == port.reclaim_slots && !fs.stopping_slots && !fs.isolated_slots);
        assert(fs.reclaim_count == i + 1 && fs.reclaimed_bytes == 1000 * (i + 1));
        if (!k) assert((fs.pixel_ticket & 3u) == PX_IDLE && !fs.pixel_stopping);
    }
    port.reclaim_slots = 1; port.deferred_slots = 0;
    phase = FX_PORT_WORKER_ACTIVE; tick(1); tick(5001); tick(8001);
    assert(fs.isolated_slots == 1 && fs.pixel_timeout && !port.deferred_slots);
    phase = FX_PORT_WORKER_QUIESCED; tick(9000);
    assert(released == 100 && !port.deferred_slots);
    port.reclaim_slots = 2; phase = FX_PORT_WORKER_ACTIVE; tick(1); tick(5001);
    phase = FX_PORT_WORKER_QUIESCED; release_status = FX_TIMEOUT; tick(5002);
    assert(fs.isolated_slots == 3 && released == 100 && !port.deferred_slots);
    return 0;
}
'''


class ReclaimTests(unittest.TestCase):
    def test_reclaim_and_isolation(self):
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang required')
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            (out / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            flags = [cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DFX_CARD_PORT_INPUTS=1',
                     f'-I{out}', f'-I{ROOT / "include"}', f'-I{PORT}', f'-I{PORT.parent / "common"}']
            exe = out / ('reclaim.exe' if os.name == 'nt' else 'reclaim')
            subprocess.run([*flags, '-x', 'c', '-', '-o', exe], input=HARNESS, text=True, check=True)
            subprocess.run([exe], check=True, timeout=10)


if __name__ == '__main__':
    unittest.main()
