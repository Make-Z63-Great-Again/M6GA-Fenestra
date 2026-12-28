from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'


class AfSubjectsRingTest(unittest.TestCase):
    def test_newest_and_frame_walk(self) -> None:
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('no host C compiler')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'af_subjects_ring_test.exe'
            subprocess.run([
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                '-I', str(ROOT / 'include'),
                '-I', str(MS),
                '-I', str(MS / 'port_abi'),
                '-I', str(MS / 'core'),
                str(MS / 'af_subjects.c'),
                str(MS / 'core/af_subjects.c'),
                str(ROOT / 'tests/af_subjects_ring_test.c'),
                '-o', str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True)


if __name__ == '__main__':
    unittest.main()
