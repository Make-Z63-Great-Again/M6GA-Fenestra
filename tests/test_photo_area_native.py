"""Replay native Choose image area with the photo override installed."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tests.test_z63_menu3 import CORE_INC, INC_DIR, ROOT
from tests.test_z63_menu_paging import GUI_STUBS
from tests.test_z63_milestone2_host import STUB_PROFILE, host_weak_flags


class PhotoAreaNativeTests(unittest.TestCase):
    def test_wide_and_stock_radio_events(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('no host C compiler')
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'platform_port_profile.h').write_text(STUB_PROFILE + GUI_STUBS, encoding='utf-8')
            exe = Path(tmp) / 'photo_area.exe'
            subprocess.run([
                cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function',
                *host_weak_flags(cc),
                f'-I{tmp}', f'-I{ROOT}', f'-I{CORE_INC}', f'-I{ROOT / "src/platform/common"}', f'-I{INC_DIR}',
                ROOT / 'src/memory.c', ROOT / 'src/native_menu.c',
                *(INC_DIR / (name + '.c') for name in (
                    'menu3_registry', 'menu3_ops', 'menu3_query', 'menu3_projection', 'menu3_stock_ui',
                    'native_page_override', 'menu2_projection', 'photo_native_pages', 'photo_native_pages_layout')),
                *(INC_DIR.parent / (name + '.c') for name in (
                    'z63_menu_ui', 'z63_plugin_catalog', 'z63_menu_text', 'z63_menu_svc', 'z63_ext_gate')),
                ROOT / 'tests/photo_area_native_fixture.c', '-o', exe,
            ], check=True)
            subprocess.run([exe], check=True)
