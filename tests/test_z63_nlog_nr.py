"""Host slice tests for the N-Log High ISO NR unlock and codec interlocks."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class NLogNrTests(unittest.TestCase):
    def test_preimages_routes_and_stock_interlocks(self):
        windows = {name: (address, size, digest)
                   for name, address, size, digest in preimages.WINDOWS}
        expected = {
            "nlog.nr.r115_site": (
                0x403B0394, 0x10,
                "0c24d3ca5272d665fe614c042f5aa18338b279ecbedb4bdcf292adcb6d39b377"),
            "nlog.nr.frame_site": (
                0x40F10F10, 0x18,
                "0693ecd5a09bd62cb9ff6b7eb139c8617b07294511df46ab76fab02d79a55708"),
            "nlog.nr.stock_level": (
                0x40F0C1D8, 0x20,
                "bdf5a8fe41400b840f1dae4222a66bb2631cc1395de98937a62c06103faf4e38"),
            "nlog.nr.stock_frame": (
                0x40F1D988, 0x20,
                "c969db266efcf15922ecad89a8ef32adaa0eed4000b663e0ab11e29ce55e2eb5"),
            "nlog.nr.tdnr_array": (
                0x4427ABE8, 0x20,
                "c93bb30e74695b475c824e94b212d291720d5c589a460424241d0292af5d895d"),
            "nlog.nr.tables": (
                0xA02ADF38E, 0x11D0,
                "5f9865632a4dfbdb0611b573e7ac15687572b5e4f7aa4dfdcc48c0ce7dfbdb34"),
        }
        for name, value in expected.items():
            self.assertEqual(windows.get(name), value, name)

        deferred = {entry["name"] for entry in preimages.audit_ranges()["windows_deferred"]}
        for name in ("nlog.nr.r115_site", "nlog.nr.frame_site",
                     "nlog.nr.stock_level", "nlog.nr.stock_frame"):
            self.assertIn(name, deferred)
        self.assertNotIn("nlog.nr.tdnr_array", deferred)
        self.assertNotIn("nlog.nr.tables", deferred)

        sites = {name: (site, before, target, link)
                 for name, site, before, target, link in preimages.SITES}
        self.assertEqual(sites["nlog.nr.r115"],
                         (0x403B0394, 0x94013E4F, 0x403FFCD0, True))
        self.assertEqual(sites["nlog.nr.frame"],
                         (0x40F10F10, 0x9400329E, 0x40F1D988, True))

        from build_z63_card_port import (ITEM51_RUNTIME_FLAGS,
                                         ITEM51_RUNTIME_TARGETS)
        self.assertEqual(ITEM51_RUNTIME_TARGETS["nlog.nr.r115"],
                         ("fx_z63_nlog_nr_r115", 1))
        self.assertEqual(ITEM51_RUNTIME_TARGETS["nlog.nr.frame"],
                         ("fx_z63_nlog_nr_frame", 1))
        for flag in (
            "--defsym=fx_z63_nlog_nr_stock_r115=0x403ffcd0",
            "--defsym=fx_z63_nlog_nr_stock_level=0x40f0c1d8",
            "--defsym=fx_z63_nlog_nr_stock_frame=0x40f1d988",
        ):
            self.assertIn(flag, ITEM51_RUNTIME_FLAGS)

        source = (ROOT / "src/platform/z63_c201/nlog_nr_routes.S").read_text(encoding="utf-8")
        self.assertIn("b fx_z63_nlog_nr_stock_frame", source)
        for register in ("x0, x1", "x16, x17", "x29, x30"):
            self.assertIn(f"stp {register}, [sp,", source)
            self.assertIn(f"ldp {register}, [sp,", source)

    def test_runtime_slice_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-nlog-nr-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/sdk_services/z63_nlog_nr.c",
                "tests/z63_nlog_nr_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)


if __name__ == "__main__":
    unittest.main()
