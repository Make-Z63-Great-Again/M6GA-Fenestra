"""Host regressions for the plugin-driven movie trace bridge."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class MovieTraceTests(unittest.TestCase):
    def test_write_gate_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-movie-trace-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-pthread", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                       "src/platform/z63_c201/movie_trace_bridge.c",
                       "src/platform/z63_c201/item51.c",
                       "tests/z63_movie_trace_fixture.c", "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_write_site_pinned(self):
        sys_path = ROOT / "host"
        import sys
        sys.path.insert(0, str(sys_path))
        import z63_item51_preimages as preimages
        sites = {name: (site, word, target, link) for name, site, word, target, link in preimages.SITES}
        self.assertEqual(sites["movie.write_arm"], (0x402E2704, 0x94000F5C, 0x402E6474, True))
        self.assertEqual(sites["movie.exfat_open"], (0x40905B48, 0x2A1F03E3, None, False))
        self.assertEqual(sites["movie.exfat_create"], (0x40905DE0, 0x52800023, None, False))
        self.assertEqual(sites["movie.close"], (0x402E6240, 0xF81E0FFE, None, False))
        self.assertEqual(sites["movie.media_suspend"], (0x402E4168, 0x94000287, 0x402E4B84, True))
        self.assertEqual(sites["movie.thermal_sample"], (0x4042892C, 0x97FFA694, 0x4041237C, True))
        self.assertEqual(sites["thermal.event_call"], (0x40F5C764, 0x94001C58, 0x40F638C4, True))
        windows = {name: (address, size) for name, address, size, _digest in preimages.WINDOWS}
        self.assertEqual(windows["movie.write_arm"], (0x402E26DC, 0x28))
        self.assertEqual(windows["movie.file_write"], (0x402E6474, 0x40))
        self.assertEqual(windows["movie.media_check"], (0x402E40A0, 0xE0))
        self.assertEqual(windows["movie.flush"], (0x402E6318, 0x48))
        self.assertEqual(windows["movie.exfat_open_core"], (0x40905B50, 0x290))
        self.assertEqual(windows["movie.exfat_open_thunk"], (0x40905B48, 0x8))
        self.assertEqual(windows["movie.exfat_create_thunk"], (0x40905DE0, 0x8))
        self.assertEqual(windows["movie.close"], (0x402E6240, 0x48))
        self.assertEqual(windows["movie.exfat_flush"], (0x40909144, 0xDC))
        self.assertEqual(windows["movie.request"], (0x40F8D514, 0xC5C))
        self.assertEqual(windows["movie.stop"], (0x40F8E518, 0x154))
        self.assertEqual(windows["thermal.sample"], (0x4041237C, 0x214))
        self.assertEqual(windows["thermal.event_dispatch"], (0x40F638C4, 0x19C))
        for name in ("movie.task_entry", "movie.write_arm", "movie.dispatch",
                     "movie.block_write", "movie.file_write", "movie.card_guard",
                     "movie.suspend_xlate", "movie.flush", "movie.sync_guard",
                     "movie.sd_wp_probe", "movie.pool_alloc", "movie.media_check",
                     "movie.remount", "movie.exfat_media_check", "movie.exfat_remount",
                     "movie.exfat_recover", "movie.exfat_flush", "movie.request",
                     "movie.stop", "movie.exfat_open_core", "movie.exfat_open_thunk",
                     "movie.exfat_create_thunk", "movie.close"):
            address, size = windows[name]
            self.assertEqual(
                preimages.window_flags(address, size),
                preimages.FX_Z63_PREIMAGE_DEFERRED | preimages.FX_Z63_PREIMAGE_HOST_VERIFIED,
                name,
            )
        for name in ("thermal.sample", "thermal.sample_init", "thermal.display_log",
                     "thermal.threshold_query", "thermal.sensor_read", "thermal.sensor_calib",
                     "thermal.threshold_compare", "thermal.threshold_compare_2",
                     "thermal.threshold_compare_3", "thermal.threshold_compare_4",
                     "thermal.threshold_compare_5", "thermal.event_dispatch", "thermal.monitor"):
            address, size = windows[name]
            self.assertEqual(
                preimages.window_flags(address, size),
                preimages.FX_Z63_PREIMAGE_DEFERRED | preimages.FX_Z63_PREIMAGE_HOST_VERIFIED,
                name,
            )

    def test_policy_files_live_in_plugin_repo(self):
        for rel in (
            "src/platform/z63_c201/movie_trace.c",
            "src/platform/z63_c201/movie_trace.h",
            "src/platform/z63_c201/thermal_guard.c",
            "src/platform/z63_c201/thermal_guard.h",
            "src/platform/z63_c201/write_watermark.c",
            "src/platform/z63_c201/write_watermark.h",
        ):
            self.assertFalse((ROOT / rel).exists(), rel)
        source = (ROOT / "src/platform/z63_c201/movie_trace_bridge.c").read_text(
            encoding="utf-8")
        for needle in (
            "fx_z63_movie_trace_resource",
            "mechanical_stop_step",
            "fx_z63_thermal_sample_gate",
            "FX_Z63_MOVIE_TRACE_COMMAND",
        ):
            self.assertIn(needle, source)
        for forbidden in (
            "fx_z63_thermal_guard_sample",
            "fx_z63_write_watermark_sample",
            "fx_z63_movie_watermark_limit",
            "sensor_critical_c",
        ):
            self.assertNotIn(forbidden, source)


if __name__ == "__main__":
    unittest.main()
