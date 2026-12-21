"""Host regression for the C2.01 gyro .gcsv sidecar recorder."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class GyroSidecarTests(unittest.TestCase):
    def test_sidecar_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-gyro-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                       "src/platform/z63_c201/gyro_bridge.c",
                       "tests/z63_gyro_sidecar_fixture.c", "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_hook_site_pinned(self):
        import sys
        sys.path.insert(0, str(ROOT / "host"))
        import z63_item51_preimages as preimages
        sites = {name: (site, word, target, link) for name, site, word, target, link in preimages.SITES}
        self.assertEqual(sites["gyro.evr_msg10_ok"], (0x41025464, 0x14000009, 0x41025488, False))
        windows = {name: (address, size) for name, address, size, _digest in preimages.WINDOWS}
        self.assertEqual(windows["gyro.evr_msg10"], (0x4102533C, 0x160))

    def test_route_targets_phase_gate_not_raw_hook(self):
        source = (ROOT / "src/platform/z63_c201/gyro_bridge.c").read_text(encoding="utf-8")
        self.assertIn("extern uint64_t fx_z63_gyro_evr_gate(uint64_t);", source)
        self.assertNotIn("fx_card_boot_code_write", source)
        self.assertIn("fx_z63_gyro_hook_armed", source)
        self.assertIn("FX_Z63_GYRO_VENEER_BEGIN", source)
        build = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        self.assertIn("--undefined=fx_z63_gyro_debug_snapshot", build)

    def test_policy_and_file_formatting_live_in_plugin_repo(self):
        source_root = ROOT / "src/platform/z63_c201"
        self.assertFalse((source_root / "gyro_sidecar.c").exists())
        self.assertFalse((source_root / "gyro_sidecar.h").exists())
        source = (source_root / "gyro_bridge.c").read_text(encoding="utf-8")
        for needle in (
            "fx_z63_gyro_resource",
            "FX_Z63_GYRO_SAMPLE_READ",
            "FX_Z63_GYRO_FILE_WRITE",
            "FX_Z63_GYRO_CLIP_DONE",
        ):
            self.assertIn(needle, source)
        for forbidden in (
            "GYROFLOW IMU LOG",
            "gyro_sidecar_format_row",
            "gyro_sidecar_derive_path",
            "gyro_sidecar_plan_stop",
            "gyro_sidecar_tick_events_for",
        ):
            self.assertNotIn(forbidden, source)

    def test_phase_gate_fallback_returns_to_stock_continuation(self):
        import sys
        sys.path.insert(0, str(ROOT / "host"))
        import build_z63_card_port as card_port
        site, before, _link, _gate = card_port.GYRO_ROUTES[0]
        original = bytearray(site - card_port.BASE + 4)
        offset = site - card_port.BASE
        original[offset:offset + 4] = before.to_bytes(4, "little")
        code, routes = card_port.gyro_routes(bytes(original))
        self.assertEqual(len(routes), 1)
        self.assertEqual(routes[0][0], site)
        self.assertEqual(routes[0][1], before)
        self.assertEqual(routes[0][3], "fx_z63_gyro_evr_gate")
        text = "\n".join(code)
        self.assertNotIn(".inst 0x14000009", text)
        self.assertIn("movz x16,#0x5488", text)
        self.assertIn("movk x16,#0x4102,lsl #16", text)
        self.assertIn("br x16", text)


if __name__ == "__main__":
    unittest.main()
