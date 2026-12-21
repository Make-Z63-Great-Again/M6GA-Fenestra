"""Host regressions for the plugin-driven C2.01 black-level hook bridge."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class BlackLevelTests(unittest.TestCase):
    def test_blacklevel_bridge_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-blacklevel-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", "-I", "include",
                "-I", "src/platform/z63_c201",
                "-DFX_Z63_BLACKLEVEL_HOST=1",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/blacklevel_bridge.c",
                "tests/z63_blacklevel_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_blacklevel_preimage_entries(self):
        windows = {row[0]: row for row in preimages.WINDOWS}
        for name in (
            "bl.settings.page", "bl.settings.descriptor", "bl.settings.rows",
            "bl.settings.events", "bl.settings.row29_events", "bl.registry",
            "bl.sensor.dispatch", "bl.sensor.pass", "bl.sensor.exposure",
        ):
            self.assertIn(name, windows)
        self.assertEqual(preimages.window_flags(0xA0290C270, 0x60), 0)
        self.assertEqual(preimages.window_flags(0xA0284AADE, 0x47E), 3)
        self.assertEqual(preimages.window_flags(0x42BC0E78, 0x38), 0)
        self.assertEqual(preimages.window_flags(0x45501514, 0x24), 3)
        sites = {row[0]: row for row in preimages.SITES}
        self.assertEqual(sites["bl.gain"][4], False)
        self.assertEqual(sites["bl.publish"][3], 0x41169AC0)
        self.assertEqual(sites["bl.capture"][3], 0x4116D0B8)
        self.assertEqual(sites["bl.menu.row_show"][3], 0x403C2F78)
        self.assertEqual(sites["bl.menu.addable.a"][3], 0x405A81D8)

    def test_blacklevel_c201_contract(self):
        expected_windows = {
            "bl.settings.page": (0xA0290C270, 0x60),
            "bl.settings.descriptor": (0xA028C1F40, 0x40),
            "bl.settings.header": (0x43B48558, 0x110),
            "bl.settings.rows": (0x43B486F0, 0x10AC),
            "bl.settings.events": (0x43B497A0, 0x308),
            "bl.settings.row29_events": (0x43B827E8, 0x2E0),
            "bl.settings.callbacks": (0xA028F6CB0, 0x28),
            "bl.settings.groups": (0x42BC0E78, 0x38),
            "bl.registry": (0xA0284AADE, 0x47E),
            "bl.menu.entry": (0x4053B07C, 0x100),
            "bl.menu.leave": (0x4053B39C, 0x88),
            "bl.menu.refresh": (0x4053D5D0, 0xF0),
            "bl.menu.addable_a": (0x405A7C5C, 0x110),
            "bl.menu.addable_b": (0x405A8B6C, 0xA0),
            "bl.menu.addable_fn": (0x405A81D8, 0x50),
            "bl.menu.row_state": (0x403C2F78, 0x100),
            "bl.menu.row_value": (0x4052C900, 0x40),
            "bl.menu.offset_impl": (0x4052E988, 0x18),
            "bl.sensor.gain_site": (0x4116D288, 0x60),
            "bl.sensor.gain_fn": (0x4116D4DC, 0x94),
            "bl.sensor.send_fn": (0x4116D570, 0x58),
            "bl.sensor.dispatch": (0x4116D0B8, 0x424),
            "bl.sensor.publish": (0x41169AC0, 0x2BC),
            "bl.sensor.exposure": (0x41169D7C, 0x388),
            "bl.sensor.pass_site": (0x40F3F840, 0x30),
            "bl.sensor.pass": (0x4116A4E0, 0x27C),
            "bl.sensor.start_a": (0x41167B90, 0x60),
            "bl.sensor.start_b": (0x41168740, 0x70),
            "bl.sensor.capture": (0x4116B1E0, 0x100),
            "bl.sensor.modes": (0xA02BD5848, 0x4C),
            "bl.sensor.typerows": (0xA02BC9010, 0x100),
        }
        windows = {row[0]: (row[1], row[2]) for row in preimages.WINDOWS}
        self.assertEqual(
            {name: windows[name] for name in expected_windows}, expected_windows
        )
        expected_sites = {
            "bl.gain": (0x4116D294, 0x14000092, 0x4116D4DC, False),
            "bl.publish": (0x4116A0D4, 0x97FFFE7B, 0x41169AC0, True),
            "bl.pass": (0x40F3F858, 0x9408AB22, 0x4116A4E0, True),
            "bl.start.a": (0x41167BCC, 0x9400153B, 0x4116D0B8, True),
            "bl.start.b": (0x41168780, 0x9400124E, 0x4116D0B8, True),
            "bl.capture": (0x4116B2AC, 0x94000783, 0x4116D0B8, True),
            "bl.menu.row_show": (0x4053B150, 0x97FA1F8A, 0x403C2F78, True),
            "bl.menu.row_value": (0x4053D68C, 0x97FFBC9D, 0x4052C900, True),
            "bl.menu.offset": (0x4053B420, 0x97FFCD5A, 0x4052E988, True),
            "bl.menu.addable.a": (0x405A7D2C, 0x9400012B, 0x405A81D8, True),
            "bl.menu.addable.b": (0x405A8BAC, 0x97FFFD8B, 0x405A81D8, True),
        }
        sites = {row[0]: tuple(row[1:]) for row in preimages.SITES}
        self.assertEqual(
            {name: sites[name] for name in expected_sites}, expected_sites
        )
        source = (
            ROOT / "src" / "platform" / "z63_c201" / "blacklevel_bridge.c"
        ).read_text(encoding="utf-8")
        for needle in (
            "UINT64_C(0xa02b03f90)",
            "UINT64_C(0xa04ce57b8)",
            "UINT64_C(0xa04ce5651)",
            "ctx + UINT64_C(0x188)",
            "ctx + UINT64_C(0x74)",
            "FX_Z63_BLACKLEVEL_SET",
            "offsetof(FxZ63BlacklevelSet, fast_packet)",
            "offsetof(FxZ63BlacklevelSet, mode_first)",
            'fx_z63_fenestra_feature_allowed(port, "black_level")',
        ):
            self.assertIn(needle, source)
        self.assertNotIn("0x08302881", source)
        self.assertNotIn("0x01302881", source)
        self.assertFalse((ROOT / "src/platform/z63_c201/blacklevel.c").exists())
        self.assertFalse((ROOT / "src/platform/z63_c201/blacklevel.h").exists())


if __name__ == "__main__":
    unittest.main()
