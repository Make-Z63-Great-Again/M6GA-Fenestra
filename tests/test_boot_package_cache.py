"""Host regressions for catalog boot-package cache discovery and fallback."""
import importlib.util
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
from test_native_extensions import COMMON

spec = importlib.util.spec_from_file_location("make_boot_package", ROOT / "tools" / "make-boot-package.py")
mk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mk)


class BootPackageCacheTests(unittest.TestCase):
    def setUp(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        (ROOT / "build").mkdir(exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(prefix="z63-bpkg-", dir=ROOT / "build")
        self.addCleanup(self.temp.cleanup)
        folder = Path(self.temp.name)
        code = struct.pack("<2I", 0xD2800000, 0xD65F03C0) * 64
        wlm_a = _make_wlm(PORTABLE_IDENTITY, code, required=0x310000)
        wlm_b = _make_wlm(PORTABLE_IDENTITY, code + struct.pack("<I", 0xD503201F), required=0x310000)
        self.pa = folder / "rawprec.wlm"
        self.pb = folder / "other.wlm"
        self.pa.write_bytes(wlm_a)
        self.pb.write_bytes(wlm_b)
        pkg_bytes, _ = mk.build([("rawprec", wlm_a), ("other", wlm_b)])
        self.pp = folder / "BOOTPKG.BIN"
        self.pp.write_bytes(pkg_bytes)
        # Crosses several 32 KiB read steps.
        big = _make_wlm(PORTABLE_IDENTITY, code * 150 + struct.pack("<I", 0xD503201F), required=0x310000)
        self.pbig = folder / "big.wlm"
        self.pbig.write_bytes(big)
        self.pp_big = folder / "BOOTPKG_BIG.BIN"
        self.pp_big.write_bytes(mk.build([("rawprec", wlm_a), ("other", big)])[0])
        pkg_mt, _ = mk.build([("rawprec", wlm_a), ("other", wlm_b)],
                             mtimes={"rawprec": 1700000123, "other": 1700000123},
                             mtime_kind=mk.MTIME_UNIX_S)
        self.pp_mt = folder / "BOOTPKG_MT.BIN"
        self.pp_mt.write_bytes(pkg_mt)
        self.exe = folder / "fixture.exe"
        built = subprocess.run([
            cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
            "-I", "include", "-I", "src/platform/z63_c201",
            "src/platform/z63_c201/catalog.c",
            "src/platform/z63_c201/boot_package_cache.c",
            "src/boot_package.c",
            "src/services.c",
            "src/module.c",
            "src/module_manager.c",
            "src/sha256.c",
            "src/memory.c",
            "tests/z63_boot_pkg_cache_fixture.c",
            "-o", str(self.exe),
        ], cwd=ROOT, capture_output=True, text=True, timeout=120)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)

    def run_mode(self, mode, pkg_path=None, plugins=None):
        p = pkg_path or self.pp
        a, b = plugins or (self.pa, self.pb)
        ran = subprocess.run([str(self.exe), mode, str(a), str(b), str(p)],
                             cwd=ROOT, capture_output=True, text=True, timeout=30)
        self.assertEqual(ran.returncode, 0, f"{mode}: {ran.stdout}{ran.stderr}")

    def test_low_memory_reads_package_piecewise(self):
        for name in ("low_memory", "low_memory_one", "low_memory_corrupt"):
            self.run_mode(name)
            self.run_mode(name, self.pp_big, (self.pa, self.pbig))

    def test_valid_and_fallback_modes(self):
        for mode in ("ok", "missing", "corrupt", "stale", "size_mismatch", "same_size",
                     "extra_wlm", "disabled_conflict"):
            self.run_mode(mode)
        self.run_mode("mtime_mismatch", self.pp_mt)
        self.run_mode("mtime_zero_ok", self.pp_mt)


if __name__ == "__main__":
    unittest.main()
