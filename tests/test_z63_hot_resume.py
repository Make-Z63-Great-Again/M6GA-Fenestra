"""Exercise the retained loader with host memory and a scripted system clock."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CASE = r'''
#include <assert.h>
#include <stdatomic.h>
#include <string.h>
#include <stdint.h>
static uint32_t sysc[16], veneers[12], drive;
static _Atomic uint32_t control[32];
#define FX_BOOT_CONTROL_ADDRESS ((uintptr_t)control)
#include "card_boot_native.h"
#undef FX_BOOT_DRIVE_ADDRESS
#define FX_BOOT_DRIVE_ADDRESS ((uintptr_t)&drive)
#define Z63_C201_SYSC_STATE ((uintptr_t)sysc)
#define FX_TRANSLATE_EL1_READ 0
#define ROUTE_COUNT 2u
#define PHASE_R control
#define GATE_W(alias) (control+1)
static struct { uintptr_t ctrl_alias; int armed; } k_undo;
static uintptr_t s_veneer_base;
static int mode, polls, installs, undo, reset;
static uint64_t z63_probe(uintptr_t p, unsigned f) { return mode==8; }
static int fx_z63_loader_exited(void) { return 1; }
static int fx_port_media_removed(void) { return mode==2 && polls>=2; }
static int fx_z63_app_ready(void) { return mode!=5; }
static int fx_card_port_card_mounted(void) { return mode!=4; }
int fx_card_boot_alias_live(uintptr_t p, uintptr_t a) { return p==a; }
uint64_t fx_card_boot_clock_ms(void *c) { return polls*(mode==3?4000u:50u); }
FxResult fx_card_boot_wait_ms(void *c, uint32_t ms) {
    assert(ms==50); ++polls;
    sysc[0]=(mode==1 && polls==3)?3:1;
    if(mode==6 && polls==2) control[0]=4;
    return FX_OK;
}
static void fx_card_port_uninstall(int idle) { assert(idle); ++undo; control[0]=3; }
#include "z63_hot_resume.h"
int fx_z63_resume(void) { ++reset; return 1; }
FxResult fx_card_port_install(const FxCardPayloadBoot *b) {
    uint32_t expected[12]={0};
    assert(control[0]==3 && b->boot_drive=='B' && reset==1 && !control[16]);
    if(b->copy(0,expected,sizeof(expected))) return FX_STALE;
    ++installs;
    if(mode==7) sysc[0]=2;
    return FX_OK;
}
int main(void) {
    k_undo.ctrl_alias=(uintptr_t)control; s_veneer_base=(uintptr_t)veneers; drive='B';
    for(mode=0;mode<=10;++mode) {
        control[0]=3; control[1]=mode==10?FX_BOOT_GATE_ROLLBACK_FAILED:0; control[16]=1;
        veneers[0]=mode==9;
        polls=installs=undo=reset=0;
        int ok=fx_z63_wait_resume();
        assert(ok==(mode<2));
        if(ok) assert(control[0]==4 && installs==1 && polls==(mode?6:3));
        else if(mode==7) assert(undo==1 && installs==1 && control[0]==3);
        else assert(!undo && !installs && (mode==9 || !reset));
    }
}
'''


class HotResumeTests(unittest.TestCase):
    def test_rearm_only_after_stable_power_and_mount(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('C compiler required')
        with tempfile.TemporaryDirectory() as temp:
            src = Path(temp) / 'case.c'
            exe = src.with_suffix('.exe')
            src.write_text(CASE, encoding='ascii')
            subprocess.run([cc, '-std=c11', '-Iinclude', '-Isrc', '-Isrc/platform/z63_c201',
                            str(src), '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=10)
