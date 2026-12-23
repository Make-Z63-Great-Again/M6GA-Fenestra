"""Host regression for the C40 burst divider, its counts and its idle rule."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class BurstC40Tests(unittest.TestCase):
    def test_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-burst-c40-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", "include",
                       "-I", "src/platform/z63_c201", "-I", "core/extension_gate",
                       "src/platform/z63_c201/burst_c40.c", "src/platform/z63_c201/burst_c40_port.c",
                       "core/extension_gate/z63_feature_catalog.c",
                       "tests/z63_burst_c40_fixture.c", "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertEqual(result.stdout.count("PASS"), 4)

    def test_stock_preimages(self):
        firmware = os.environ.get("Z63_STOCK_EG_201", "")
        if not Path(firmware).is_file():
            self.skipTest("stock C2.01 EG input is not present")
        result = subprocess.run([sys.executable, "-B", "host/z63_burst_c40_preimages.py", firmware],
                                cwd=ROOT, capture_output=True, text=True, timeout=60)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
