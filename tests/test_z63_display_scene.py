"""camera.display.scene on the Z6III (rectangles over live view), run on the PC with stand-in screen memory."""
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ('src/platform/z63_c201/module_services/display_scene.c', 'src/services/display_scene.c', 'src/memory.c')


class DisplaySceneTests(unittest.TestCase):
    def test_scene(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-display-scene-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wconversion', '-Wshadow',
                            '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201', *SOURCES,
                            'tests/z63_display_scene_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=30)

    def test_common_part_knows_no_camera(self):
        for name in ('display_scene.c', 'display_scene.h'):
            text = (ROOT/'src/services'/name).read_text(encoding='utf-8')
            self.assertEqual(re.findall(r'0x[0-9a-fA-F]{5,}', text), [] if name.endswith('h') else ['0xffffff'], name)
            self.assertNotRegex(text, r'fx_z63_|fw_[a-z]+\(|FW_AT|platform/', name)


if __name__ == '__main__':
    unittest.main()
