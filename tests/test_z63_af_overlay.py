"""Host regressions for Item 51 C5 single-point AF subject overlay."""
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class AfOverlayTests(unittest.TestCase):
    def test_port_service_menu_and_preimage_contract(self):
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
                "src/platform/z63_c201/sdk_services/z63_af_overlay.c",
                "src/platform/z63_c201/sdk_services/z63_plugin_text.c",
                "src/platform/z63_c201/sdk_services/z63_af_overlay_menu_hook.c",
                "src/native_menu.c",
                "tests/z63_af_overlay_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

        windows = {row[0]: row for row in preimages.WINDOWS}
        expected_windows = {
            "af.subject.page": (0xA02906210, 0x60),
            "af.subject.descriptor": (0xA028DA590, 0x40),
            "af.subject.header": (0x43EC97A8, 0x110),
            "af.subject.rows": (0x43EC98B8, 0x134),
            "af.subject.events": (0x43EC99F0, 0x38),
            "af.subject.row0_events": (0x43F60820, 0x1E0),
            "af.subject.callbacks": (0xA028F45A0, 0x30),
            "af.area.page": (0xA029060F0, 0x60),
            "af.area.descriptor": (0xA028DA4A0, 0x40),
            "af.area.rows": (0x43EC9008, 0x210),
            "af.area.events": (0x43EC9218, 0x60),
            "af.area.callbacks": (0xA028F4528, 0x30),
            "af.area.commit": (0x4061D3B8, 0xC0),
            "af.gate.photo": (0x4047C9DC, 0xA0),
            "af.gate.video": (0x404B0A14, 0xA0),
            "af.gate.context": (0x40509BDC, 0x5A0),
        }
        for name, (address, size) in expected_windows.items():
            self.assertIn(name, windows)
            self.assertEqual(windows[name][1], address, name)
            self.assertEqual(windows[name][2], size, name)
        for name, address, size, _digest in preimages.WINDOWS:
            if name.startswith("af."):
                expected = 0 if preimages.in_stage6_mapped(address, size) else 3
                self.assertEqual(preimages.window_flags(address, size), expected, name)
        self.assertEqual(preimages.window_flags(0x45501514, 0x24), 3)
        sites = {row[0]: row for row in preimages.SITES}
        self.assertEqual(sites["af.gate.photo"][1:5],
                         (0x4047CA6C, 0x9402345C, 0x40509BDC, True))
        self.assertEqual(sites["af.gate.video"][1:5],
                         (0x404B0A9C, 0x94016450, 0x40509BDC, True))

        catalog = (ROOT / "core" / "extension_gate" / "z63_feature_catalog.c").read_text(
            encoding="utf-8")
        self.assertRegex(
            catalog,
            re.compile(r"Z63_FEATURE_AF_SUBJECT_OVERLAY,[\s\S]*?"
                       r"Z63_EXT_FLAG_UI_ROW \| Z63_EXT_FLAG_DEFAULT_OFF,[\s\S]*?"
                       r"Z63_MENU_AREA_AF, 0x92u, 30, 0x7f88u"))
        builder = (ROOT / "host" / "build_z63_card_port.py").read_text(encoding="utf-8")
        for needle in (
            "'af.gate.photo': ('z63_af_gate_hook', True)",
            "'af.gate.video': ('z63_af_gate_hook', True)",
            "'z63_af_gate_hook': ('fx_z63_af_overlay_hooks', 0)",
            "--defsym=fx_z63_af_overlay_stock_context=0x40509bdc",
            "--defsym=fx_z63_af_overlay_stock_setting_get=0x403ffcd0",
        ):
            self.assertIn(needle, builder)


if __name__ == "__main__":
    unittest.main()
