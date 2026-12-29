"""A projected monitor row must not become a stock group or a stale cursor."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tests.test_z63_menu_paging import GUI_STUBS, ROOT, STUB_PROFILE, host_weak_flags

DRIVER = r'''
#define main paging_main
#include "tests/z63_menu_paging_fixture.c"
#undef main
#include "src/platform/z63_c201/native_menus/monitor_native_pages.h"

/* Observe the key passed to the firmware, without calling camera code. */
static int32_t observe(const void *table, uint32_t count, uint32_t stride,
                       uint32_t field, uint32_t width, const uint32_t *key, int32_t fallback) {
    assert(count == 97 && stride == 20 && field == 4 && width == 4 && fallback == -1);
    return (int32_t)*key;
}
#undef Z63_MNP_GROUP_LOOKUP
#undef Z63_MNP_MONITOR_ROWS_ADDR
#define Z63_MNP_GROUP_LOOKUP observe
#define Z63_MNP_MONITOR_ROWS_ADDR g_stock_native_rows[find_mock_native(FX_Z63_MONITOR_PAGE_ID)]
#include "src/platform/z63_c201/native_menus/monitor_native_pages.c"

int main(void) {
    setup_common();
    uint32_t id = FX_Z63_MONITOR_PAGE_ID;
    init_mock_native_page(id, 97u);
    reg_mock_slot(0, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST, 25, FX_Z63_MENU2_CONTROL_SUBPAGE, "neighbor");
    reg_mock_slot(1, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST, 30, FX_Z63_MENU2_CONTROL_CHOICE, "desq.mode");
    int h = 0;
    FxNativePage *p = fx_z63_lookup_page(&g_port, 2, id, &h);
    assert(p && h);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    assert(d->count == 99 && rows[98].word[6] == Z63_ROW_M2_BASE + 1);
    for (unsigned i = 0; i < d->count; ++i) {
        uint32_t key = rows[i].word[6];
        int32_t result = fx_z63_monitor_group_lookup(0, 97, 20, 4, 4, &key, -1);
        assert((uint32_t)result == rows[i < 97 ? i : 96].word[6] && key == rows[i].word[6]);
    }
    p->tail = 90; p->selected = 8;
    g_fs.menu2.slots[0].visible = 0;
    assert(fx_z63_lookup_page(&g_port, 2, id, &h) == p);
    assert(d->count == 98 && fx_native_page_row_index(p) == 97);
    g_fs.menu2.slots[0].visible = 1;
    g_fs.menu2.slots[1].visible = 0;
    assert(fx_z63_lookup_page(&g_port, 2, id, &h) == p);
    assert(fx_native_page_row_index(p) == 96);
    return 0;
}
'''


class MonitorCursorTest(unittest.TestCase):
    @unittest.skipUnless(shutil.which('clang'), 'clang required')
    def test_stock_group_and_reopen(self):
        z = ROOT / 'src/platform/z63_c201'
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp)
            (t / 'platform_port_profile.h').write_text(STUB_PROFILE + GUI_STUBS, encoding='utf-8')
            (t / 'cursor.c').write_text(DRIVER, encoding='utf-8')
            exe = t / 'cursor.exe'
            subprocess.run(['clang', '-std=c11', '-O1', *host_weak_flags('clang'),
                            *[f'-I{i}' for i in (t, ROOT, ROOT / 'include', z.parent / 'common')],
                            t / 'cursor.c', ROOT / 'src/memory.c', ROOT / 'src/native_menu.c',
                            z / 'native_menus/native_page_override.c', z / 'native_menus/menu2_projection.c',
                            z / 'native_menus/monitor_native_pages_layout.c', z / 'z63_menu_ui.c',
                            z / 'z63_menu_svc.c', z / 'z63_plugin_catalog.c', z / 'z63_ext_gate.c', '-o', exe], check=True)
            subprocess.run([exe], check=True)
