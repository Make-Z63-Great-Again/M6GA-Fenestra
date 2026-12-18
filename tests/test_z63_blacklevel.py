"""Host regressions for the C2.01 black-level flicker fix and stills switch."""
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
    def test_blacklevel_sequence_and_stills_fixture(self):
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
                "src/platform/z63_c201/blacklevel.c",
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


if __name__ == "__main__":
    unittest.main()
