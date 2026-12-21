"""Host regressions for the Item 51 pixel-shift merge foundation."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PixelShiftTests(unittest.TestCase):
    def test_business_sources_live_outside_port(self):
        for name in (
            "nefx_merge_core.c", "nefx_merge_core.h",
            "pixel_shift.c", "pixel_shift.h",
            "pixel_shift_file.c", "pixel_shift_file.h",
            "pixel_shift_menu.c", "pixel_shift_menu.h",
        ):
            self.assertFalse((ROOT / "src/platform/z63_c201" / name).exists(), name)
        service = (ROOT / "src/platform/z63_c201/sdk_services/z63_pixel_shift.c").read_text(
            encoding="utf-8")
        self.assertLess(len(service.encode("utf-8")), 26000)
        self.assertNotIn("FX_Z63_PIXEL_TEXT_", service)
        self.assertNotIn("fx_native_menu_build", service)
        menu = (ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8")
        self.assertNotIn("FX_Z63_PIXEL_", menu)
        build = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        self.assertNotIn("z63_c201/pixel_shift.c", build)

    def test_v2_service_scan_select_step_and_completion(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-pixel-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            sources = [
                "src/platform/z63_c201/sdk_services/z63_pixel_shift.c",
                "src/memory.c",
                "tests/z63_pixel_shift_fixture.c",
            ]
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", "-I", "include", "-I", "src",
                "-I", "src/platform/z63_c201", *sources, "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("PASS", ran.stdout)


if __name__ == "__main__":
    unittest.main()
