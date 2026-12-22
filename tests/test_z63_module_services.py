import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERVICES = 'src/platform/z63_c201/module_services/'


class ModuleServicesTests(unittest.TestCase):
    def test_interface_theme(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-ui-theme-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', '-I', 'tests/z63_theme', SERVICES+'services.c',
                SERVICES+'ui_theme.c', 'src/services/ui_theme.c', 'src/memory.c', 'tests/z63_ui_theme_fixture.c', '-o', str(exe)],
                cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_highlight_metering(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-highlight-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', SERVICES+'services.c',
                SERVICES+'highlight_metering.c', 'src/services/highlight_metering.c', 'src/memory.c',
                'tests/z63_highlight_metering_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_common_part_knows_no_camera(self):
        for name in ('highlight_metering.c', 'highlight_metering.h'):
            text = (ROOT/'src/services'/name).read_text(encoding='utf-8')
            self.assertEqual(re.findall(r'0x[0-9a-fA-F]{7,}', text), [], name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/', name)
        for name in ('ui_theme.c', 'ui_theme.h', 'theme_png.h'):
            # marks and CRC-32 only
            text = (ROOT/'src/services'/name).read_text(encoding='utf-8')
            found = {n.lower() for n in re.findall(r'0x[0-9a-fA-F]{7,}', text)}
            self.assertLessEqual(found, {'0x4b474753', '0x100000000', '0xedb88320', '0xffffffff'}, name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/|z63_theme_profile', name)


if __name__ == '__main__':
    unittest.main()
