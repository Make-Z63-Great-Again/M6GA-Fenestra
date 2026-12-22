"""Host regression for runtime plugin replacement (src/platform/z63_c201/hot_load.c)."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class HotLoadTests(unittest.TestCase):
    def test_replace_rollback_and_refusal(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        self.assertIsNotNone(cc)
        (ROOT/'build').mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(dir=ROOT/'build', prefix='z63-hot-load-') as tmp:
            exe = Path(tmp)/('fixture.exe' if os.name == 'nt' else 'fixture')
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DFX_Z63_EMBEDDED=1',
                '-DFX_HOT_RESUME=1', '-I', 'include', '-I', 'src', '-I', 'src/platform/z63_c201',
                '-I', 'core/extension_gate', '-I', 'adapters/fenestra',
                'src/platform/z63_c201/hot_load.c', 'src/memory.c', 'tests/z63_hot_load_fixture.c', '-o', str(exe)],
                cwd=ROOT, check=True, timeout=60)
            ran = subprocess.run([str(exe)], capture_output=True, text=True, timeout=20)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == '__main__':
    unittest.main()
