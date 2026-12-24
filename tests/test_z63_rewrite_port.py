"""The recording state and the places kept for the rewritten video features."""
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import build_z63_card_port as port  # noqa: E402


class RewritePortTests(unittest.TestCase):
    def test_recording_state_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-recording-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/recording_state.c", "src/platform/z63_c201/rewrite_port.c",
                "tests/z63_recording_state_fixture.c", "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_every_feature_source_is_built(self):
        found = {path.relative_to(ROOT).as_posix() for path in (ROOT / port.REWRITE_DIR).rglob("*")
                 if path.suffix in (".c", ".S")}
        self.assertEqual(found, set(port.REWRITE_SOURCES))

    def services_fixture(self, *flags):
        """The two services and the tick with the real features behind them."""
        compiler = shutil.which("clang") or shutil.which("gcc")
        rewrite = ROOT / port.REWRITE_DIR
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-rates-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            sources = [name for name in port.REWRITE_SOURCES if name.endswith(".c")]
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-sign-conversion", "-DRW_HOST", *flags,
                "-DRWPR_TEMPLATE_CRC32=fx_test_template_crc", "-Dfx_z63_rewrite_entry=fx_test_entry",
                "-include", str(rewrite / "facts.h"), "-include", "tests/z63_video_rates_host.h",
                "-I", "include", "-I", "src", "-I", "src/platform/z63_c201", *sources,
                "src/platform/z63_c201/module_services/video_rates.c", "src/memory.c",
                "tests/z63_video_rates_fixture.c", "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=180)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_services_fixture(self):
        self.services_fixture("-DFX_Z63_REWRITE_CAMERA_TEST=1")

    def test_services_are_locked_by_default(self):
        self.services_fixture()

    def test_sites_do_not_meet_other_routes(self):
        ours = [*port.REWRITE_ROUTES, *port.RECORDING_STATE_ROUTES]
        sites = [row[0] for row in ours]
        self.assertEqual(len(set(sites)), len(sites))
        others = {row[0] for name, rows in vars(port).items()
                  if name.endswith("_ROUTES") and name not in ("RECORDING_STATE_ROUTES", "REWRITE_ROUTES") and isinstance(rows, tuple)
                  for row in rows if isinstance(row[0], int)}
        others |= {site for _name, site, *_rest in port.ITEM51_SITES} | set(port.R3D_NE_SITES)
        self.assertFalse(others & set(sites))
        self.assertIn(0x402D9078, others)  # shared with the user LUT, so not a route of its own

    def test_call_sites_reach_the_named_stock_functions(self):
        for site, word, target in ((0x407565AC, 0x94155533, 0x40CABA78), (0x40756924, 0x94000F01, 0x4075A528),
                                   (0x402FBFCC, 0x144CFD7D, 0x4163B5C0), (0x40D1B770, 0x97FF514B, 0x40CEFC9C)):
            self.assertEqual(port.bl_word_target(word, site), target)


if __name__ == "__main__":
    unittest.main()
