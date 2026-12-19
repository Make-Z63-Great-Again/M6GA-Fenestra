"""Host regression for the C2.01 gyro .gcsv sidecar recorder."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class GyroSidecarTests(unittest.TestCase):
    def test_sidecar_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-gyro-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                       "src/platform/z63_c201/gyro_sidecar.c",
                       "src/memory.c",
                       "tests/z63_gyro_sidecar_fixture.c", "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_hook_site_pinned(self):
        import sys
        sys.path.insert(0, str(ROOT / "host"))
        import z63_item51_preimages as preimages
        sites = {name: (site, word, target, link) for name, site, word, target, link in preimages.SITES}
        self.assertEqual(sites["gyro.evr_msg10_ok"], (0x41025464, 0x14000009, 0x41025488, False))
        windows = {name: (address, size) for name, address, size, _digest in preimages.WINDOWS}
        self.assertEqual(windows["gyro.evr_msg10"], (0x4102533C, 0x160))


if __name__ == "__main__":
    unittest.main()
