"""Host contracts for the visible, default-off, fail-closed C2.01 Dehaze slice."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
sys.path.insert(0, str(ROOT / "tests"))
import z63_dehaze_preimages as preimages  # noqa: E402


class Z63DehazeTests(unittest.TestCase):
    def test_catalog_and_wiring_are_visible_default_off_and_fail_closed(self):
        catalog = (ROOT / "core/extension_gate/z63_feature_catalog.c").read_text(
            encoding="utf-8")
        header = (ROOT / "core/extension_gate/z63_feature_catalog.h").read_text(
            encoding="utf-8")
        gate = (ROOT / "src/platform/z63_c201/fenestra_gate.c").read_text(
            encoding="utf-8")
        build = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        diag = (ROOT / "src/platform/z63_c201/debug_primitives.c").read_text(
            encoding="utf-8")
        self.assertIn("#define Z63_FEATURE_CATALOG_COUNT 34u", header)
        self.assertIn("Z63_FEATURE_DEHAZE = 33", header)
        self.assertIn('"dehaze", "z63.c201.dehaze"', catalog)
        dehaze_entry = catalog[catalog.index('"dehaze", "z63.c201.dehaze"'):]
        dehaze_entry = dehaze_entry[:dehaze_entry.index("Z63_CATEGORY_PHOTO")]
        self.assertNotIn("Z63_EXT_FLAG_HIDDEN", dehaze_entry)
        self.assertIn("Z63_EXT_FLAG_DEFAULT_OFF", dehaze_entry)
        self.assertIn("Z63_MENU_AREA_PHOTO", dehaze_entry)
        self.assertNotIn("fx_z63_dehaze_arm(port)", gate)
        self.assertNotIn("fx_z63_dehaze_rollback(port)", gate)
        self.assertIn("dehaze_preimages_mod.validate(original)", build)
        self.assertIn(".section .rodata.z63_dehaze_preimages", build)
        self.assertIn("src/platform/z63_c201/dehaze_preimage.c", build)
        self.assertIn("dehaze_preimage=", diag)
        self.assertIn("dehaze_provider=", diag)
        self.assertIn("dehaze_route=", diag)
        self.assertIn("dehaze_strength=", diag)
        self.assertFalse((ROOT / "src/platform/z63_c201/dehaze.c").exists())
        self.assertFalse((ROOT / "src/platform/z63_c201/dehaze.h").exists())
        service = (ROOT / "src/platform/z63_c201/sdk_services/z63_dehaze.c").read_text(
            encoding="utf-8")
        sdk = (ROOT / "src/platform/z63_c201/sdk.c").read_text(encoding="utf-8")
        self.assertIn("FX_Z63_DEHAZE_BINDING", sdk)
        self.assertIn("Z63_DEHAZE", sdk)
        self.assertIn("FX_Z63_DEHAZE_PICTURE_CONTROL_KEY", service)
        self.assertIn("0x05000590", (
            ROOT / "src/platform/z63_c201/sdk_services/z63_dehaze.h").read_text(encoding="utf-8"))
        self.assertIn("fx_z63_dehaze_request_toggle(", service)
        # Dehaze menu row is now plugin-declared; menu.c must not call it directly.
        self.assertNotIn("fx_z63_dehaze_request_toggle()", (
            ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8"))

    def test_preimage_fixture_checks_every_window_and_fails_closed(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-dehaze-", dir=build) as tmp:
            work = Path(tmp)
            image = work / "window-image.bin"
            highest = max(address - preimages.BASE + size
                          for _name, address, size, _digest in preimages.WINDOWS)
            image.write_bytes(bytes(highest))
            binary = work / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src", "-I", "src/platform/z63_c201",
                "-I", "core/extension_gate", "-I", "adapters/fenestra",
                "src/sha256.c",
                "src/platform/z63_c201/preimage.c",
                "src/platform/z63_c201/sdk_services/z63_dehaze.c",
                "src/platform/z63_c201/dehaze_preimage.c",
                "tests/z63_dehaze_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True,
                                   text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary), str(image)], cwd=ROOT,
                                 capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("PASS dehaze:", ran.stdout)

    @unittest.skipUnless(
        os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
        "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image",
    )
    def test_stock_fixture_matches_pinned_windows_and_rejects_mutation(self):
        path = Path(os.environ.get("FENESTRA_Z63_ORIGINAL") or
                    os.environ["Z63_STOCK_EG_201"])
        original = bytearray(path.read_bytes())
        rows = preimages.validate(original)
        self.assertEqual(len(rows), 5)
        self.assertEqual([row[1] for row in rows], [
            0x40C9076C, 0x40C90B94, 0x41878FC4, 0x41884988, 0x418F2790,
        ])
        offset = 0x40C9076C - preimages.BASE
        old = original[offset]
        original[offset] ^= 0x5A
        with self.assertRaisesRegex(ValueError, "classifier preimage differs"):
            preimages.validate(original)
        original[offset] = old
        self.assertEqual(len(preimages.validate(original)), 5)


if __name__ == "__main__":
    unittest.main()
