import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SERVICES = 'src/platform/z63_c201/module_services/'


class StabilizerGuideTests(unittest.TestCase):
    def test_service_against_a_simulated_camera(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-stabilizer-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow', '-Wno-sign-conversion',
                '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', 'src/services/stabilizer_guide.c', SERVICES+'stabilizer_guide.c',
                'src/services/display_scene.c', SERVICES+'display_scene.c', 'src/memory.c', 'tests/z63_stabilizer_guide_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            done = subprocess.run([str(exe)], capture_output=True, text=True, timeout=60)
            self.assertEqual(done.returncode, 0, done.stdout+done.stderr)

    def test_the_common_part_names_no_address(self):
        text = (ROOT/'src/services/stabilizer_guide.c').read_text(encoding='utf-8')
        self.assertEqual(re.findall(r'0x[0-9a-fA-F]{7,}', text.replace('0x4b474753u', '')), [])

    def test_only_two_chip_requests_exist(self):
        text = (ROOT/SERVICES/'stabilizer_guide.c').read_text(encoding='utf-8')
        self.assertEqual(sorted(set(re.findall(r'0xf0[0-9a-f]{2}u', text))), ['0xf040u', '0xf041u'])


if __name__ == '__main__':
    unittest.main()
