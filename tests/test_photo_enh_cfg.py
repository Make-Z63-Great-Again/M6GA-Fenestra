"""Host tests for the offline PHOTOENH.CFG tool and firmware parser."""
from pathlib import Path
import json
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import photo_enh_cfg as cfg  # noqa: E402


class PhotoEnhCfgTests(unittest.TestCase):
    def test_record_layout_and_firmware_struct_match(self):
        source = (ROOT / "src/platform/z63_c201/photo_enhance.c").read_text(
            encoding="utf-8")
        self.assertIn("_Static_assert(sizeof(PhotoEnhanceCfg) == 16u", source)
        self.assertIn("'F', 'X', 'P', 'H', '1', 0, 0, 0", source)
        self.assertIn('FX_Z63_CONFIG_DIR "\\\\PHOTOENH.CFG"', source)
        self.assertNotIn('FX_Z63_CONFIG_DIR "\\\\PHOTO_ENH.CFG"', source)
        catalog_header = (
            ROOT / "core/extension_gate/z63_feature_catalog.h"
        ).read_text(encoding="utf-8")
        self.assertIn("#define Z63_FEATURE_CATALOG_COUNT 33u", catalog_header)
        self.assertIn("Z63_FEATURE_PIXEL_SHIFT = 25", catalog_header)
        self.assertIn("Z63_FEATURE_PHOTO_ENHANCE = 26", catalog_header)
        self.assertIn("Z63_FEATURE_3D_LUT = 27", catalog_header)
        catalog_source = (
            ROOT / "core/extension_gate/z63_feature_catalog.c"
        ).read_text(encoding="utf-8")
        self.assertIn("Z63_EXT_FLAG_DEFAULT_OFF", catalog_source)
        self.assertLess(
            catalog_source.index('"item51.custom_lut"'),
            catalog_source.index('"photo_enhance"'),
        )
        body = b"FXPH1\0\0\0" + bytes((2, 1, 0, 0))
        expected = body + struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)
        self.assertEqual(cfg.encode_record(2, 1), expected)
        self.assertEqual(len(expected), 16)

    def test_all_levels_roundtrip(self):
        for flicker_name, flicker in cfg.FLICKER_LEVELS.items():
            for dark_name, dark in cfg.DARK_CURRENT_LEVELS.items():
                report = cfg.check_record(cfg.encode_record(flicker, dark))
                self.assertTrue(report["ok"], report)
                self.assertEqual(report["flicker_name"], flicker_name)
                self.assertEqual(report["dark_current_name"], dark_name)
                self.assertEqual(report["reserved"], [0, 0])
        with self.assertRaises(cfg.CfgError):
            cfg.encode_record(3, 0)
        with self.assertRaises(cfg.CfgError):
            cfg.encode_record(0, 2)

    def test_check_rejects_every_corruption_mode(self):
        base = cfg.encode_record(2, 1)
        expected = {
            "truncate": "length",
            "extra": "length",
            "magic": "bad magic",
            "crc": "bad crc",
            "reserved": "reserved",
            "flicker": "flicker_smooth out of range",
            "dark": "dark_current out of range",
        }
        for mode in cfg.CORRUPTION_MODES:
            report = cfg.check_record(cfg.corrupt_record(base, mode))
            self.assertFalse(report["ok"], mode)
            self.assertTrue(
                any(expected[mode] in error for error in report["errors"]),
                f"{mode}: {report['errors']}")
        high_reserved = bytearray(base)
        high_reserved[11] = 1
        high_reserved[12:16] = struct.pack(
            "<I", zlib.crc32(bytes(high_reserved[:12])) & 0xFFFFFFFF)
        self.assertIn("reserved", " ".join(cfg.check_record(bytes(high_reserved))["errors"]))
        self.assertIn("length", cfg.check_record(b"")["errors"][0])
        self.assertTrue(cfg.corruption_selftest()["ok"])

    def test_cli_generate_check_corrupt_repair(self):
        tool = str(ROOT / "tools/photo_enh_cfg.py")

        def run(*args):
            return subprocess.run(
                [sys.executable, "-B", tool, *map(str, args)],
                cwd=ROOT, capture_output=True, text=True, timeout=30)

        with tempfile.TemporaryDirectory(prefix="photo-enh-cfg-") as temporary:
            temp = Path(temporary)
            valid = temp / "PHOTOENH.CFG"
            broken = temp / "PHOTOENH.BAD"
            repaired = temp / "PHOTOENH.FIXED"
            generated = run("generate", valid, "--flicker", "high", "--dark", "extended")
            self.assertEqual(generated.returncode, 0, generated.stderr)
            self.assertEqual(valid.read_bytes(), cfg.encode_record(2, 1))
            checked = run("check", valid)
            self.assertEqual(checked.returncode, 0)
            payload = json.loads(checked.stdout)
            self.assertTrue(payload["ok"])
            self.assertEqual(payload["flicker_name"], "high")
            self.assertEqual(payload["dark_current_name"], "extended")
            refused = run("generate", valid, "--flicker", "low")
            self.assertEqual(refused.returncode, 2)
            self.assertEqual(valid.read_bytes(), cfg.encode_record(2, 1))
            corrupted = run("corrupt", valid, broken, "--mode", "crc")
            self.assertEqual(corrupted.returncode, 0, corrupted.stderr)
            self.assertEqual(run("check", broken).returncode, 1)
            fixed = run("repair", broken, repaired, "--flicker", "low", "--dark", "extended")
            self.assertEqual(fixed.returncode, 0, fixed.stderr)
            self.assertEqual(repaired.read_bytes(), cfg.encode_record(1, 1))
            self.assertEqual(run("check", repaired).returncode, 0)
            self.assertEqual(json.loads(fixed.stdout)["input_was_valid"], False)
            selftest = run("selftest")
            self.assertEqual(selftest.returncode, 0)
            self.assertTrue(json.loads(selftest.stdout)["ok"])

    def test_c_fixture_fail_closed_and_recovery(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-photo-cfg-", dir=build) as temporary:
            temp = Path(temporary)
            binary = temp / "fixture.exe"
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                "-I", "core/extension_gate", "-I", "adapters/fenestra",
                "src/memory.c", "src/platform/z63_c201/photo_enhance.c",
                "tests/photo_enh_cfg_fixture.c", "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)

            def run_fixture(source, output=None, flicker=None, dark=None):
                command = [str(binary), str(source), str(output or temp / "unused.cfg")]
                if flicker is not None:
                    command += [str(flicker), str(dark)]
                ran = subprocess.run(command, cwd=ROOT, capture_output=True,
                                     text=True, timeout=30)
                self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
                arm = re.search(
                    r"arm flicker=(\d+) dark=(\d+) stock0=(\d+) stock1=(\d+)", ran.stdout)
                self.assertIsNotNone(arm, ran.stdout)
                result = {"arm": tuple(int(v) for v in arm.groups())}
                chosen = re.search(
                    r"select flicker_rc=(-?\d+) dark_rc=(-?\d+) cfg_len=(\d+) "
                    r"stock0=(\d+) flicker=(\d+) dark=(\d+)", ran.stdout)
                if chosen:
                    result["select"] = tuple(int(v) for v in chosen.groups())
                return result

            for flicker_name, flicker in cfg.FLICKER_LEVELS.items():
                for dark_name, dark in cfg.DARK_CURRENT_LEVELS.items():
                    path = temp / f"valid-{flicker_name}-{dark_name}.cfg"
                    path.write_bytes(cfg.encode_record(flicker, dark))
                    result = run_fixture(path)
                    self.assertEqual(result["arm"], (flicker, dark, int(flicker != 0), 0))

            base = cfg.encode_record(2, 1)
            for mode in cfg.CORRUPTION_MODES:
                broken = temp / f"broken-{mode}.cfg"
                broken.write_bytes(cfg.corrupt_record(base, mode))
                recovered = temp / f"recovered-{mode}.cfg"
                result = run_fixture(broken, recovered, 1, 1)
                self.assertEqual(result["arm"], (0, 0, 0, 0), mode)
                self.assertEqual(result["select"], (0, 0, 16, 1, 1, 1), mode)
                report = cfg.check_record(recovered.read_bytes())
                self.assertTrue(report["ok"], (mode, report))
                self.assertEqual(report["flicker_name"], "low")
                self.assertEqual(report["dark_current_name"], "extended")
                rebooted = run_fixture(recovered)
                self.assertEqual(rebooted["arm"], (1, 1, 1, 0), mode)


if __name__ == "__main__":
    unittest.main()
