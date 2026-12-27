"""Host regression for the guide sharing a display buffer with the native menu."""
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
#include "display_scene.h"
#include "core/display_scene.h"
#include "core/stabilizer_guide_internal.h"
#include "ms_addrs.h"

static uint32_t screen, pipe_state, regs[0x4000 / 4];
static uint8_t evf, lcd_grid, evf_grid, mapped = 1;
static uint16_t window[4] = {0, 0, 1024, 682}, empty[4];
static uint8_t colour[2048 * 682], alpha[1024 * 682], next_colour[sizeof colour], next_alpha[sizeof alpha];
uint64_t fx_test_ticks(void) { return 24000000; }
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *p, uint32_t n, uint32_t w) {
    (void)o;
    assert(!w);
    memcpy(p, (const void *)(uintptr_t)a, n);
    return FX_OK;
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t n) {
    if (at == Z63_DS_SHOOTING_SCREEN) return (uint8_t *)&screen;
    if (at == Z63_DS_PIPE_STATE) return (uint8_t *)&pipe_state;
    if (at == Z63_DS_EVF_SELECTED) return mapped ? &evf : 0;
    if (at == Z63_DS_LCD_GRID) return &lcd_grid;
    if (at == Z63_DS_EVF_GRID) return &evf_grid;
    if (at >= Z63_DS_REAR && at + n <= Z63_DS_REAR + sizeof regs)
        return (uint8_t *)regs + (at - Z63_DS_REAR);
    if (at >= Z63_DS_LV_WINDOW && at + n <= Z63_DS_LV_WINDOW + sizeof window)
        return (uint8_t *)window + (at - Z63_DS_LV_WINDOW);
    if (at >= Z63_DS_WINDOWS && at < Z63_DS_WINDOWS + 120) return (uint8_t *)empty;
    if (at == Z63_DS_DRAM_MIN && n <= sizeof colour) return colour;
    if (at == Z63_DS_DRAM_MIN + sizeof colour && n <= sizeof alpha) return alpha;
    if (at == Z63_DS_DRAM_MIN + sizeof colour + sizeof alpha && n <= sizeof colour) return next_colour;
    if (at == Z63_DS_DRAM_MIN + 2 * sizeof colour + sizeof alpha && n <= sizeof alpha) return next_alpha;
    return 0;
}
static void switch_buffer(unsigned offset) {
    regs[0x2440/4] = offset;
    regs[0x2500/4] = offset + sizeof colour;
    ds_layer_switch(Z63_DS_REAR);
}
static void check_scene_ownership(void) {
    FxPlatformOwner owner = {.owner = 1, .generation = 1};
    uint64_t cookie = 0;
    FxSceneCommand lines[] = {{FX_SCENE_CLEAR, 0, 0, 0, FX_SCENE_CLEAR_TRANSPARENT, 0},
                              fx_scene_rectangle(0, 125, 1024, 2, 0xffffff)};
    FxSceneSubmission sub = {FX_SCENE_ABI, sizeof sub, FX_SCENE_GLOBAL_PAGE, 1024, 682, 2, (uintptr_t)lines};
    FxServiceReply a;
    const unsigned y = 125 * 1024;
    regs[0x1200/4] = regs[0x2100/4] = regs[0x3100/4] = 3;
    assert(ds_resource(FX_RESOURCE_ATTACH, &owner, 1, &cookie, 0, 0) == FX_OK);
    /* The stock display switch works without either grid_unlock or compose installed. */
    FxServiceRequest view = {0};
    view.arg[2] = FX_SCENE_VIEW;
    for (unsigned i = 0; i < 5; ++i) {
        evf = i & 1; lcd_grid = i < 2; evf_grid = !lcd_grid; mapped = i < 4;
        a.value[0] = 0;
        assert(fx_z63_display_scene_resource(FX_RESOURCE_CALL, &owner, 1, &cookie, &view, &a) == FX_OK);
        FxSceneView v;
        assert(a.bytes == sizeof v);
        memcpy(&v, a.data, sizeof v);
        assert(v.flags == FX_SCENE_VIEW_LIVE && a.value[0] == (i == 0 || i == 3));
    }
    for (unsigned i = 0; i < 3; ++i) {
        FxServiceRequest q = {.bytes = sizeof sub};
        q.arg[2] = FX_SCENE_SUBMIT;
        memcpy(q.data, &sub, sizeof sub);
        assert(ds_resource(FX_RESOURCE_CALL, &owner, 1, &cookie, &q, &a) == FX_OK);
        switch_buffer(sizeof colour + sizeof alpha);
        assert(alpha[y] == DS_ALPHA && next_alpha[y] == DS_ALPHA);
        if (i == 0) screen = 0;           /* same buffer now belongs to the menu */
        if (i == 1) pipe_state = 0;       /* playback */
        if (i == 2) regs[0x3100/4] = 0;   /* DISP hides marks, still live view */
        switch_buffer(0);
        q.bytes = 0; q.arg[2] = FX_SCENE_HIDE;
        assert(ds_resource(FX_RESOURCE_CALL, &owner, 1, &cookie, &q, &a) == FX_OK);
        switch_buffer(sizeof colour + sizeof alpha);
        if (i < 2) assert(alpha[y] == DS_ALPHA && next_alpha[y] == DS_ALPHA && colour[2*y] == 255);
        else assert(!alpha[y] && !next_alpha[y]);
        screen = 1; pipe_state = 2; regs[0x3100/4] = 3;
        switch_buffer(sizeof colour + sizeof alpha);
        switch_buffer(0);
        assert(!alpha[y] && !next_alpha[y] && !ds_active());
    }
    assert(ds_resource(FX_RESOURCE_DETACH, &owner, 1, &cookie, 0, 0) == FX_OK);
}
int main(void) {
    regs[0x2200/4] = 6; regs[0x2204/4] = regs[0x2400/4] = 1024 | (682 << 16);
    regs[0x2640/4] = 1; regs[0x2580/4] = 2048; regs[0x25c0/4] = 1024;
    regs[0x2444/4] = regs[0x2504/4] = Z63_DS_BUS_MIN >> 32;
    regs[0x2500/4] = sizeof colour;
    SgOverlay o = {.count = SG_BOXES_MAX, .width = 256, .height = 1};
    for (unsigned i = 0; i < o.count; ++i)
        o.box[i] = (SgBox){254, 0, 2, 1, 80, 90, 100, 255};
    o.box[o.count-1] = (SgBox){255, 0, 1, 1, 145, 54, 34, 255};
    FxServiceRequest q = {.bytes = sizeof o};
    memcpy(q.data, &o, sizeof o);
    assert(sg_ov_set(&q) == FX_OK);
    pipe_state = 2;
    sg_ov_refresh(SG_SAME_BUFFER);
    sg_ov_refresh(SG_NEW_BUFFER);
    assert(!sg_ov_draws && !alpha[255]);
    screen = 1; pipe_state = 0;
    sg_ov_refresh(SG_NEW_BUFFER);
    assert(!sg_ov_draws && !alpha[255]);
    pipe_state = 2;
    sg_ov_refresh(SG_NEW_BUFFER);
    assert(sg_ov_draws == 1 && alpha[254] == 255 && alpha[255] == 255 && !alpha[256]);
    assert(colour[508] == 80 && colour[509] == 145 && colour[510] == 54 && colour[511] == 34);
    screen = 0; alpha[255] = 31;
    sg_ov_clear();
    sg_ov_refresh(SG_SAME_BUFFER);
    assert(alpha[255] == 31);
    o.width = 258;
    memcpy(q.data, &o, sizeof o);
    assert(sg_ov_set(&q) == FX_BOUNDS);
    screen = 1;
    check_scene_ownership();
    return 0;
}
'''


class StabilizerGuide(unittest.TestCase):
    def test_menu_ownership_and_overlapping_boxes(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('host C compiler unavailable')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'guide.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = src.with_suffix('.exe' if os.name == 'nt' else '')
            sources = ['stabilizer_guide.c', 'core/stabilizer_guide.c', 'core/stabilizer_guide_draw.c',
                       'display_scene.c', 'core/display_scene.c']
            subprocess.run([cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                            *(f'-I{d}' for d in (ROOT / 'include', MS, MS / 'port_abi', MS / 'core')),
                            src, ROOT / 'src/memory.c', *(MS / s for s in sources), '-o', exe], check=True)
            subprocess.run([exe], check=True)
