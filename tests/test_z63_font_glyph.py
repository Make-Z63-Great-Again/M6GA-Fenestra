import os
import shutil
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
IMAGE = os.environ.get('FENESTRA_Z63_ORIGINAL')
BASE = 0x40160000


class FontGlyphTests(unittest.TestCase):
    def test_missing_characters_are_found(self):
        cc = shutil.which('gcc') or shutil.which('clang')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-font-glyph-') as tmp:
            exe = Path(tmp)/'fixture.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-I', 'include', '-I', 'src', '-I', 'core/extension_gate',
                '-I', 'src/platform/z63_c201', 'src/platform/z63_c201/sdk_services/z63_font.c', 'src/memory.c',
                'tests/z63_font_glyph_fixture.c', '-o', str(exe)], cwd=ROOT, check=True, timeout=60)
            subprocess.run([str(exe)], check=True, timeout=20)
            if not IMAGE:
                self.skipTest('the made-up fonts passed; no stock image for the camera\'s own')
            # the camera's own Simplified Chinese (6) and Western (2) menu fonts, read from the user's image
            data = Path(IMAGE).read_bytes()
            for index, chars, expect in ((2, '设置语言界', '11110'), (4, 'A×设', '110')):
                at = struct.unpack_from('<Q', data, 0x42E99C88-BASE+8*index)[0]-BASE
                size = struct.unpack_from('<I', data, 0x42E99D48-BASE+4*index)[0]
                font = Path(tmp)/'font.bin'
                font.write_bytes(data[at:at+size])
                out = subprocess.run([str(exe), str(font), *(f'{ord(c):x}' for c in chars)], check=True, timeout=20,
                                     capture_output=True, text=True).stdout
                self.assertEqual(out, expect, chars)


if __name__ == '__main__':
    unittest.main()
