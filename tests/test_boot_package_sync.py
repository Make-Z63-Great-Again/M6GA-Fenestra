"""Host tests for v2 camera-side streaming boot-package sync and .BAK fallback."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tests"))
from test_multi_camera_card import PORTABLE_IDENTITY, _make_wlm


class BootPackageSyncTests(unittest.TestCase):
    def test_sync_lifecycle_and_guards(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        with tempfile.TemporaryDirectory() as td:
            wlm_tpl = Path(td) / "tpl.wlm"
            code = struct.pack("<2I", 0xD2800000, 0xD65F03C0) * 64
            wlm_tpl.write_bytes(_make_wlm(PORTABLE_IDENTITY, code, required=0x310000))
            exe = Path(td) / "sync_fixture.exe"
            built = subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", "include", "-I", "src/platform/z63_c201",
                "src/boot_package.c", "src/sha256.c", "src/memory.c",
                "src/services.c", "src/module.c", "src/module_manager.c",
                "core/extension_gate/z63_feature_catalog.c",
                "src/platform/z63_c201/boot_package_cache.c",
                "src/platform/z63_c201/boot_package_sync.c",
                "src/platform/z63_c201/catalog.c",
                "tests/z63_boot_pkg_sync_fixture.c",
                "-o", str(exe),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(exe), str(wlm_tpl)], capture_output=True, text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            print(ran.stdout.strip())
            self.assertIn("RAWPREC_ONLY entries=2 menu_cache=23", ran.stdout)
            self.assertIn("ALL_23 entries=23", ran.stdout)


if __name__ == "__main__":
    unittest.main()
