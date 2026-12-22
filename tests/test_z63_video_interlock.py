"""Host regression for the C2.01 ProRes / Log / R3D NE interlock matrix."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class VideoInterlockTests(unittest.TestCase):
    def test_catalog_gate_and_native_video_interlock_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-video-interlock-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "-I", "core/extension_gate",
                "core/extension_gate/z63_feature_catalog.c",
                "core/extension_gate/z63_extension_gate.c",
                "tests/z63_video_interlock_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("fixture: video catalog visibility and default-off gate rules", ran.stdout)
            self.assertIn("fixture: video page visibility, stock fallback and admission matrix",
                          ran.stdout)
            self.assertIn("fixture: 0x116/0x117 copied rows keep codec interlock and guarded R3D row",
                          ran.stdout)

    def test_port_menu_consumes_interlock_helpers(self):
        source = (ROOT / "src" / "platform" / "z63_c201" / "menu.c").read_text(encoding="utf-8")
        for needle in (
            "video_custom_page(page",
            "video_stock_fallback(parent, row)",
            "video_row_tone(parent, row)",
            "video_row_log(row)",
            "FILE_SINGLE_ID",
            "video_single_row(owner)",
        ):
            self.assertIn(needle, source)


if __name__ == "__main__":
    unittest.main()
