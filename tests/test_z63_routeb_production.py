"""Host regression for the Route B production adapters (card-package build).

The card package compiles photo_tools.c with FX_Z63_ROUTE_B_PRODUCTION=1.
This is the only host test that does the same, so the JPEG crop adapter,
its fail-closed fallbacks and the LiveView/AF routes are executed rather
than merely compiled out."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class RouteBProductionTests(unittest.TestCase):
    def test_jpeg_crop_fail_closed_liveview_af(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-routeb-production-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-DFENESTRA_PHOTO_TOOLS_TEST", "-DFX_Z63_ROUTE_B_PRODUCTION=1",
                "-I", "include", "-I", "src", "-I", "src/platform/z63_c201", "-I",
                "core/extension_gate", "-I", "adapters/fenestra",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/photo_tools.c",
                "src/platform/z63_c201/sdk_services/z63_photo_tools.c",
                "src/memory.c",
                "tests/z63_routeb_production_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("PASS routeb production", run.stdout)


if __name__ == "__main__":
    unittest.main()
