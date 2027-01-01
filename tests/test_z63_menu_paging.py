"""Host regression tests for real Z63 menu pagination, refresh, and rebinding."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

from tests.test_z63_milestone2_host import STUB_PROFILE

ROOT = Path(__file__).resolve().parents[1]

GUI_STUBS = r'''
uint64_t test_navigate_group(uint32_t, uint32_t);
#undef FX_PORT_MENU_NAVIGATE_GROUP
#define FX_PORT_MENU_NAVIGATE_GROUP test_navigate_group
#define FX_PORT_MENU_BACK_SELECTOR 0x713u
#undef FX_PORT_MENU_STAY_SELECTOR
#define FX_PORT_MENU_STAY_SELECTOR 0x712u
void test_gui_lock(void *);
void test_gui_unlock(void *);
void *test_gui_find_row(uint32_t, void *);
void test_gui_mark_dirty(void *, uint32_t);
void test_gui_submit(void *, uint32_t, uint32_t);
#undef FX_PORT_GUI_LOCK_FN
#undef FX_PORT_GUI_UNLOCK_FN
#undef FX_PORT_GUI_FIND_ROW
#undef FX_PORT_GUI_MARK_DIRTY
#undef FX_PORT_GUI_COMPOSITOR_SUBMIT
#define FX_PORT_GUI_LOCK_FN test_gui_lock
#define FX_PORT_GUI_UNLOCK_FN test_gui_unlock
#define FX_PORT_GUI_FIND_ROW test_gui_find_row
#define FX_PORT_GUI_MARK_DIRTY test_gui_mark_dirty
#define FX_PORT_GUI_COMPOSITOR_SUBMIT test_gui_submit
'''


class Z63MenuPagingHostTests(unittest.TestCase):
    def _run_variant(self, *, card_inputs: bool) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(STUB_PROFILE + GUI_STUBS, encoding='utf-8')
            exe = tdir / ('menu_paging.exe' if os.name == 'nt' else 'menu_paging')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                *(['-DFX_CARD_PORT_INPUTS'] if card_inputs else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src/platform/common"}',
                str(ROOT / 'tests/z63_menu_paging_fixture.c'),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/native_menu.c'),
                str(ROOT / 'src/platform/z63_c201/native_menus/native_page_override.c'),
                str(ROOT / 'src/platform/z63_c201/native_menus/menu2_projection.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_ui.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_text.c'),
                str(ROOT / 'src/platform/z63_c201/native_menus/photo_native_pages_layout.c'),
                str(ROOT / 'src/platform/z63_c201/z63_plugin_catalog.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_svc.c'),
                str(ROOT / 'src/platform/z63_c201/z63_ext_gate.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('Z63 MENU PAGING HOST PASS', run.stdout)

    def test_menu_paging_host(self) -> None:
        self._run_variant(card_inputs=False)

    def test_menu_paging_with_card_port_builtins(self) -> None:
        self._run_variant(card_inputs=True)


if __name__ == '__main__':
    unittest.main()
