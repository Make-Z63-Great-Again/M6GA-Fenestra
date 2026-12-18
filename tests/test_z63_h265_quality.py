"""Host regressions for the C2.01 H.265 five-tier candidate."""
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class H265QualityTests(unittest.TestCase):
    def build_and_run(self, prefix, sources, defines=()):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=prefix, dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                       *defines, *sources, "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_row_table_and_menu_mapping(self):
        self.build_and_run("z63-h265-row-", [
            "src/platform/z63_c201/h265_quality.c",
            "tests/z63_h265_quality_fixture.c",
        ])

    def test_binding_and_rate_rule(self):
        self.build_and_run("z63-h265-service-", [
            "src/platform/z63_c201/h265_quality.c",
            "src/platform/z63_c201/h265_quality_service.c",
            "src/platform/z63_c201/item51.c",
            "src/memory.c",
            "tests/z63_h265_quality_service_fixture.c",
        ], ["-DFX_Z63_H265_QUALITY=1"])

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL"),
                         "set FENESTRA_Z63_ORIGINAL to an unmodified C2.01 EG image")
    def test_original_image(self):
        with tempfile.TemporaryDirectory(prefix="z63-h265-image-", dir=ROOT / "build") as temporary:
            report = Path(temporary) / "report.json"
            command = [sys.executable, "tests/verify_z63_h265_quality.py",
                       "--original", os.environ["FENESTRA_Z63_ORIGINAL"], "--json", str(report)]
            result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn('"passed": true', report.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
