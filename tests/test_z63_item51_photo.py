"""Host regressions for Item 51 photo tools menu and state routing."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class Item51PhotoTests(unittest.TestCase):
    def test_photo_preimage_flags_and_menu_structure(self):
        audit = preimages.audit_ranges()
        deferred = {row["name"]: row for row in audit["windows_deferred"]}
        for name in ("photo.page43", "photo.page44", "photo.page45"):
            self.assertIn(name, deferred)
            self.assertEqual(deferred[name]["flags"], 3)
        mapped = {name: (addr, size) for name, addr, size, _digest in preimages.WINDOWS}
        self.assertEqual(mapped["photo.desc43"], (0xA028D8560, 0x40))
        self.assertEqual(mapped["photo.handlers44.all"], (0x43F0AB20, 0xB40))
        self.assertEqual(mapped["photo.setting_get"], (0x403FFCD0, 0x10))
        self.assertEqual(mapped["photo.ui_enter"], (0x406087A0, 0x90))
        self.assertEqual(preimages.window_flags(0xA028D8560, 0x40), 0)
        self.assertEqual(preimages.window_flags(0x43F0AB20, 0xB40), 0)
        self.assertEqual(preimages.window_flags(0x452F0B70, 0x60), 3)

    def test_sdr_heif_route_and_encode_chain_preimages(self):
        names = {name for name, *_ in preimages.WINDOWS}
        for name in ("sdr.descriptor", "sdr.capacity", "sdr.admission",
                     "sdr.ctx_copy", "sdr.dcf_type", "sdr.naming",
                     "sdr.hif_suffix", "sdr.dispatch",
                     "sdr.job_entry", "sdr.job_dispatch", "sdr.worker_loop",
                     "sdr.encoder_step", "sdr.submit_dispatch", "sdr.submit",
                     "sdr.stream_copy", "sdr.copy_wrapper", "sdr.bmff_init",
                     "sdr.bmff_add"):
            self.assertIn(name, names)
        tools = (ROOT / "src/platform/z63_c201/photo_tools.c").read_text(
            encoding="utf-8")
        self.assertIn("FX_Z63_PHOTO_SDR_MODE_HEIF", tools)
        for word in ("0xb942fd08", "0x97ff2e42", "0x140046d6", "0x94175f63"):
            self.assertIn(word.lower(), tools.lower())
        # Policy moved to the plugin: the hook only projects SDR_READY.
        self.assertIn("FX_Z63_PT_R_SDR_READY", tools)
        self.assertNotIn("fx_z63_photo_tools_sdr_route_ready", tools)
        self.assertNotIn("fx_z63_photo_tools_select_sdr", tools)
        self.assertNotIn("fx_z63_photo_tools_select_area", tools)
        self.assertNotIn("fx_z63_photo_tools_toggle_raw", tools)
        fixture = (ROOT / "tests/z63_item51_photo_fixture.c").read_text(
            encoding="utf-8")
        self.assertIn("test_sdr_hook", fixture)
        self.assertIn("test_report_mirror", fixture)

    def test_photo_tools_state_and_menu_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-item51-photo-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-DFENESTRA_PHOTO_TOOLS_TEST", "-I", "include", "-I", "src", "-I",
                "src/platform/z63_c201", "-I", "core/extension_gate", "-I",
                "adapters/fenestra",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/photo_tools.c",
                "src/platform/z63_c201/photo_menu.c",
                "src/platform/z63_c201/sdk_services/z63_photo_tools.c",
                "src/memory.c",
                "tests/z63_item51_photo_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
                         "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image")
    def test_original_image_photo_preimages(self):
        original = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ["Z63_STOCK_EG_201"]
        report = ROOT / "build" / "item51-preimages.json"
        report.parent.mkdir(exist_ok=True)
        result = subprocess.run([
            sys.executable, "tests/verify_item51_preimages.py",
            "--original", original, "--json", str(report),
        ], cwd=ROOT, capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('"passed": true', report.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
