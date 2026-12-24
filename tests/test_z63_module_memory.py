import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
P = 'src/platform/z63_c201/'


class ModuleMemoryTests(unittest.TestCase):
    def test_service(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-lend-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                '-I', 'include', '-I', 'src', '-I', P, 'src/services/module_memory.c', 'src/memory.c',
                'tests/z63_module_memory_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)

    def test_common_part_knows_no_camera(self):
        for name in ('src/services/module_memory.c', 'src/services/module_memory.h', 'include/port_module_memory.h'):
            text = (ROOT/name).read_text(encoding='utf-8')
            self.assertEqual(re.findall(r'0x[0-9a-fA-F]{7,}', text), [], name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/', name)


if __name__ == '__main__':
    unittest.main()
