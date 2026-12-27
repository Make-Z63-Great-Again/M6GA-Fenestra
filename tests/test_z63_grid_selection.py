"""Exercise the two live-view property reads independently of the OEM backing value."""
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
#include <string.h>
#include "grid.h"
#include "ms_addrs.h"

static uint8_t video;
static int master = 1;
int fx_z63_port_master_on(void) { return master; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    static const uint32_t branch = 0x14000000u;
    if (at == Z63_GRID_MODE_ADDR) return &video;
    assert(bytes == sizeof branch);
    return (const uint8_t *)&branch;
}
extern uint32_t fx_z63_grid_property(uint32_t id);

int main(void) {
    FxServiceRequest q = {0};
    FxServiceReply a;
    GridUnlock u = {1, 2, 2, 0};
    q.bytes = sizeof u;
    memcpy(q.data, &u, sizeof u);
    assert(fx_grid_call(0, GRID_SET_UNLOCK, &q, &a) == FX_OK);
    const uint32_t prop[] = {Z63_GRID_PROP_PHOTO, Z63_GRID_PROP_VIDEO};
    for (unsigned m = 0; m < 2; ++m) {
        video = m;
        assert(fx_z63_grid_property(prop[m]) == 2);
        for (unsigned i = 0; i < GRID_COUNT; ++i) {
            fx_grid_select_from_menu(m, i);
            assert(fx_z63_grid_property(prop[m]) == i);
            assert(fx_z63_grid_property(prop[1-m]) == 0);
        }
        master = 0;
        assert(fx_z63_grid_property(prop[m]) == 0);
        master = 1;
    }
    u = (GridUnlock){0, GRID_OFF, GRID_OFF, 0};
    memcpy(q.data, &u, sizeof u);
    assert(fx_grid_call(0, GRID_SET_UNLOCK, &q, &a) == FX_OK);
    for (video = 0; video < 2; ++video) assert(fx_z63_grid_property(prop[video]) == 0);
}
'''


class GridSelection(unittest.TestCase):
    def test_both_menus_replace_the_current_grid_and_restore_stock(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('needs a C compiler')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ('grid.exe' if os.name == 'nt' else 'grid')
            subprocess.run([cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                            *(f'-I{p}' for p in (ROOT/'include', MS, MS/'port_abi', MS/'core')),
                            MS/'grid.c', MS/'core/grid.c', ROOT/'src/memory.c', '-x', 'c', '-', '-o', exe],
                           input=HARNESS, text=True, check=True)
            subprocess.run([exe], check=True)
