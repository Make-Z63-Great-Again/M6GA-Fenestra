"""The wlm-src menu helper must continue its module's own request numbering."""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class Menu2ToggleSequence(unittest.TestCase):
    def test_shared_sequence(self):
        cc = os.environ.get("CC") or shutil.which("clang") or shutil.which("cc")
        if not cc:
            self.skipTest("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("t.exe" if os.name == "nt" else "t")
            subprocess.run(
                [cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-DUSE_B",
                 "-I", str(ROOT / "include"), "-I", str(ROOT / "wlm-src"),
                 str(ROOT / "tests" / "menu2_toggle_sequence_fixture.c"),
                 "-o", str(exe)], check=True, timeout=60)
            out = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
            self.assertEqual(out.returncode, 0, out.stdout)


if __name__ == "__main__":
    unittest.main()
