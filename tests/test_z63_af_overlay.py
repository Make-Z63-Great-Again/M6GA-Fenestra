"""Host regressions for Item 51 C5 single-point AF subject overlay."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class AfOverlayTests(unittest.TestCase):
    def test_core_adapter_menu_and_preimage_contract(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-af-overlay-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", "-I", "include",
                "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/af_codec_gate_core.c",
                "src/platform/z63_c201/af_overlay.c",
                "src/platform/z63_c201/af_overlay_menu.c",
                "src/platform/z63_c201/item51.c",
                "src/native_menu.c",
                "tests/z63_af_overlay_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

        windows = {row[0]: row for row in preimages.WINDOWS}
        for name in (
            "af.subject.page", "af.subject.descriptor", "af.subject.rows",
            "af.subject.events", "af.subject.callbacks", "af.area.page",
            "af.area.descriptor", "af.area.rows", "af.area.commit",
            "af.gate.photo", "af.gate.video", "af.gate.context",
        ):
            self.assertIn(name, windows)
        for name, address, size, _digest in preimages.WINDOWS:
            if name.startswith("af."):
                expected = 0 if preimages.in_stage6_mapped(address, size) else 3
                self.assertEqual(preimages.window_flags(address, size), expected, name)
        self.assertEqual(preimages.window_flags(0x45501514, 0x24), 3)
        sites = {row[0]: row for row in preimages.SITES}
        self.assertEqual(sites["af.gate.photo"][3], 0x40509BDC)
        self.assertEqual(sites["af.gate.video"][3], 0x40509BDC)
        self.assertTrue(sites["af.gate.photo"][4])
        self.assertTrue(sites["af.gate.video"][4])


if __name__ == "__main__":
    unittest.main()
