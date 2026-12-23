"""Host regressions for fail-closed wide crops and RAW uncropped NEF hooks."""
from pathlib import Path
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as preimages  # noqa: E402


class Item51PhotoRawTests(unittest.TestCase):
    def test_photo_nef_routes_and_sites(self):
        sys.path.insert(0, str(ROOT / "host"))
        import build_z63_card_port as card_port

        entry_routes = list(card_port.PHOTO_ENTRY_ROUTES)
        self.assertEqual(entry_routes, [
            ("nef45", 0x4071D868, 0xD10103FF, "fx_z63_photo_nef45_hook"),
            ("nef0b", 0x4071B0C0, 0xD10103FF, "fx_z63_photo_nef0b_hook"),
            ("nefxmp", 0x40718C3C, 0xF81D0FFE, "fx_z63_photo_nefxmp_hook"),
        ])
        self.assertFalse(hasattr(card_port, "PHOTO_SIZE_ROUTES"))
        sites = {name: (site, word, target, link)
                 for name, site, word, target, link in preimages.SITES}
        for name, key in (("photo.nef45", "nef45"),
                          ("photo.nef0b", "nef0b"),
                          ("photo.nefxmp", "nefxmp")):
            site, word, target, link = sites[name]
            self.assertIsNone(target)
            self.assertFalse(link)
            self.assertEqual(preimages.window_flags(site, 4), 3)
            self.assertIn((key, site, word), [
                (name_, site_, word_)
                for name_, site_, word_, _ in entry_routes
            ])
        windows = {name: (address, size)
                   for name, address, size, _digest in preimages.WINDOWS}
        for name in ("photo.nef45_leaf", "photo.nef0b_leaf",
                     "photo.nef_xmp_leaf"):
            self.assertIn(name, windows)
            self.assertEqual(preimages.window_flags(*windows[name]), 3)
        for name in ("photo.nef_compression", "photo.nef_quality"):
            self.assertIn(name, windows)
            self.assertEqual(preimages.window_flags(*windows[name]), 3)
        for name in ("photo.xmp_template_a", "photo.xmp_template_b"):
            self.assertIn(name, windows)
            self.assertEqual(preimages.window_flags(*windows[name]), 0)

        length = max(site for _, site, _, _ in entry_routes) - card_port.BASE + 4
        original = bytearray(length)
        for _name, site, before, _target in entry_routes:
            struct.pack_into("<I", original, site - card_port.BASE, before)
        code, routes = card_port.photo_routes(bytes(original))
        self.assertEqual(routes, [
            (0x4071D868, 0xD10103FF, 0, "z63_photo_nef45_gate", True),
            (0x4071B0C0, 0xD10103FF, 0, "z63_photo_nef0b_gate", True),
            (0x40718C3C, 0xF81D0FFE, 0, "z63_photo_nefxmp_gate", True),
        ])
        for label in ("z63_photo_nef45_gate", "z63_photo_nef0b_gate",
                      "z63_photo_nefxmp_gate", "fx_z63_photo_nef45_original",
                      "fx_z63_photo_nef0b_original",
                      "fx_z63_photo_nefxmp_original"):
            self.assertIn(label + ":", "\n".join(code))

    def test_photo_raw_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-item51-photo-raw-",
                                         dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow",
                "-DFENESTRA_PHOTO_TOOLS_TEST", "-DFX_Z63_ROUTE_B_PRODUCTION=1",
                "-I", "include", "-I", "src",
                "-I", "src/platform/z63_c201", "-I", "core/extension_gate",
                "-I", "adapters/fenestra",
                "src/platform/z63_c201/item51.c",
                "src/platform/z63_c201/photo_tools.c",
                "src/platform/z63_c201/photo_nef_writer.c",
                "src/platform/z63_c201/sdk_services/z63_photo_tools.c",
                "src/memory.c",
                "tests/z63_item51_photo_raw_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True,
                                   text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=20)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("item51-photo-raw: PASS", run.stdout)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or
                         os.environ.get("Z63_STOCK_EG_201"),
                         "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201")
    def test_original_image_photo_raw_preimages(self):
        original = (os.environ.get("FENESTRA_Z63_ORIGINAL") or
                    os.environ["Z63_STOCK_EG_201"])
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
