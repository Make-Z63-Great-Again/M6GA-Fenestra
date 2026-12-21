import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import build_z63_card_port as port  # noqa: E402


class LogDisplayTests(unittest.TestCase):
    def test_icons_regenerate_from_geometry(self):
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-log-icons-", dir=build) as temporary:
            folder = Path(temporary)
            header = folder / "log_png.h"
            subprocess.run([
                sys.executable, "-B", str(ROOT / "tools" / "make-log-icons.py"),
                "--out", str(folder / "png"), "--header", str(header),
            ], cwd=ROOT, check=True, timeout=120)
            self.assertEqual(
                header.read_bytes(),
                (ROOT / "src/platform/z63_c201/log_png.h").read_bytes(),
            )
            dimensions = {
                "slog3_fill": (64, 32), "slog3_outline": (68, 36),
                "log3g10_fill": (64, 32), "log3g10_outline": (68, 36),
            }
            for name, expected in dimensions.items():
                data = (folder / "png" / f"{name}.png").read_bytes()
                self.assertEqual(data[:8], b"\x89PNG\r\n\x1a\n")
                self.assertEqual(struct.unpack(">II", data[16:24]), expected)
        committed = (ROOT / "src/platform/z63_c201/log_png.h").read_text(
            encoding="ascii")
        self.assertNotIn("GPL-3.0-only", committed)
        self.assertNotIn("NikonFirmwarePatch", committed)

    def test_host_interlock_and_icons(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-log-display-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/item51.c",
                "tests/z63_log_display_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True,
                                   timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True,
                                 timeout=10)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or
                         os.environ.get("Z63_STOCK_EG_201") or os.environ.get("EG"),
                         "set FENESTRA_Z63_ORIGINAL, Z63_STOCK_EG_201 or EG")
    def test_preimage_sites(self):
        path = (os.environ.get("FENESTRA_Z63_ORIGINAL") or
                os.environ.get("Z63_STOCK_EG_201") or os.environ["EG"])
        image = bytearray(Path(path).read_bytes())
        port.record_routes(image)
        self.assertEqual(len(port.LOG_DISPLAY_ROUTES), 9)
        for site, _, _, _ in port.LOG_DISPLAY_ROUTES:
            with self.subTest(site=hex(site)):
                image[site - port.BASE] ^= 1
                with self.assertRaisesRegex(ValueError, hex(site)):
                    port.record_routes(image)
                image[site - port.BASE] ^= 1


if __name__ == "__main__":
    unittest.main()
