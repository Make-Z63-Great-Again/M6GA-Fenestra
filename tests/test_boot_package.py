"""Host regressions for the machine-independent boot package cache."""
import hashlib
import importlib.util
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("make_boot_package", ROOT / "tools" / "make-boot-package.py")
mk = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mk)

IDENTITY = bytes(range(32))


def wlm(tag, size=300):
    return b"H" * 24 + IDENTITY + bytes([tag]) * (size - 56)


def resign_digest(buf):
    buf[72:104] = hashlib.sha256(bytes(buf[128:])).digest()
    return bytes(buf)


class BuildTests(unittest.TestCase):
    def test_order_puts_requested_first_and_rest_sorted(self):
        self.assertEqual(mk.order(["b", "a", "rawprec", "z"], ["rawprec", "nope"]),
                         ["rawprec", "a", "b", "z"])

    def test_rejects_mixed_identity_duplicate_and_bad_name(self):
        other = b"H" * 24 + b"x" * 32 + b"\0" * 10
        with self.assertRaises(ValueError):
            mk.build([("a", wlm(1)), ("b", other)])
        with self.assertRaises(ValueError):
            mk.build([("a", wlm(1)), ("a", wlm(2))])
        with self.assertRaises(ValueError):
            mk.build([("Bad Name", wlm(1))])

    def test_round_trip_is_byte_exact_and_aligned(self):
        image, identity = mk.build([("zz", wlm(1, 301)), ("a", wlm(2, 200))])
        self.assertEqual(identity, IDENTITY)
        self.assertEqual(len(image) % 4, 0)
        self.assertEqual(image[:8], mk.MAGIC)
        offset = mk.HEADER + 2 * mk.ENTRY
        self.assertEqual(image[offset:offset + 301], wlm(1, 301))

    def test_explicit_identity_overrides_portable_wlm_identity(self):
        target = bytes(range(100, 132))
        image, identity = mk.build([("a", wlm(1))], identity=target)
        self.assertEqual(identity, target)
        self.assertEqual(image[40:72], target)
        with self.assertRaises(ValueError):
            mk.build([("a", wlm(1))], identity=b"short")


class ParseTests(unittest.TestCase):
    def setUp(self):
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        exe = Path(self.temp.name) / "fixture.exe"
        built = subprocess.run([
            cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
            "-I", "include", "src/boot_package.c", "src/sha256.c", "src/memory.c",
            "tests/boot_package_fixture.c", "-o", str(exe),
        ], cwd=ROOT, capture_output=True, text=True, timeout=120)
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        self.exe = str(exe)

    def run_fixture(self, image, extra=b""):
        ran = subprocess.run([self.exe, image.hex(), extra.hex()], capture_output=True, text=True, timeout=30)
        self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_valid_corrupt_truncated_stale_dup_padding_and_mtime(self):
        image, _ = mk.build([("rawprec", wlm(1)), ("b", wlm(2, 133))])
        self.run_fixture(image)
        for at in (0, 12, 16, 24, 28, 32, 36, 40, 72, 104):
            corrupt = bytearray(image)
            corrupt[at] ^= 0x5A
            self.run_fixture(image, bytes([1]) + corrupt)
        self.run_fixture(image, bytes([2]) + image[:-1])       # truncated
        self.run_fixture(image, bytes([2]) + image + b"\0")    # size mismatch
        body = bytearray(image)
        body[-1] ^= 1                                          # payload bit flip
        self.run_fixture(image, bytes([3]) + body)
        stale = bytearray(image)
        stale[40] ^= 1                                         # other target identity
        self.run_fixture(image, bytes([4]) + stale)
        self.run_fixture(image, bytes([5]) + image)            # valid via extra slot
        # Duplicate entry name with valid digest must still be rejected.
        dup = bytearray(image)
        dup[128 + 128:128 + 128 + 32] = dup[128:128 + 32]
        self.run_fixture(image, bytes([3]) + resign_digest(dup))
        # Non-zero trailing byte after NUL in entry name must be rejected.
        pad = bytearray(image)
        pad[128 + 20] = 0x41
        self.run_fixture(image, bytes([3]) + resign_digest(pad))
        # Valid mtime metadata round-trips cleanly.
        with_mt, _ = mk.build([("rawprec", wlm(1)), ("b", wlm(2, 133))],
                              mtimes={"rawprec": 1700000123}, mtime_kind=mk.MTIME_UNIX_S)
        self.run_fixture(image, bytes([6]) + with_mt)
        # Flag clear with non-zero mtime must be rejected.
        bad_mt = bytearray(image)
        struct.pack_into("<Q", bad_mt, 128 + 48, 12345)
        self.run_fixture(image, bytes([3]) + resign_digest(bad_mt))

    def test_streaming_builder_round_trip_and_guards(self):
        image, _ = mk.build([("rawprec", wlm(1)), ("b", wlm(2, 133))])
        self.run_fixture(image, bytes([7]))


if __name__ == "__main__":
    unittest.main()
