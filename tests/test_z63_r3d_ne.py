"""Host regression for the read-only C2.01 R3D NE site check."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_FIRMWARE = ROOT / "out" / "missing" / "stock-image.bin"


class R3DNeTests(unittest.TestCase):
    def test_site_preimages(self):
        firmware = Path(os.environ.get("Z63_STOCK_EG", DEFAULT_FIRMWARE))
        if not firmware.is_file():
            self.skipTest("stock C2.01 EG input is not present")
        with tempfile.TemporaryDirectory(prefix="z63-r3d-ne-", dir=ROOT / "build") as temporary:
            output = Path(temporary) / "r3d-ne.json"
            result = subprocess.run(
                [sys.executable, "-B", "tests/verify_z63_r3d_ne.py",
                 "--firmware", str(firmware), "--output", str(output)],
                cwd=ROOT, capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("PASS R3D NE 26/26", result.stdout)


if __name__ == "__main__":
    unittest.main()
