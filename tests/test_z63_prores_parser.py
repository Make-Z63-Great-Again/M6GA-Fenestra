"""Host regression for the read-only C2.01 ProRes parser reconnaissance."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_FIRMWARE = ROOT / "out" / "missing" / "stock-image.bin"


class ProResParserTests(unittest.TestCase):
    def test_parser_preimage(self):
        firmware = Path(os.environ.get("Z63_STOCK_EG", DEFAULT_FIRMWARE))
        if not firmware.is_file():
            self.skipTest("stock C2.01 EG input is not present")
        with tempfile.TemporaryDirectory(prefix="z63-prores-parser-", dir=ROOT / "build") as temporary:
            output = Path(temporary) / "parser.json"
            result = subprocess.run(
                [sys.executable, "-B", "tests/verify_z63_prores_parser.py",
                 "--firmware", str(firmware), "--output", str(output)],
                cwd=ROOT, capture_output=True, text=True, timeout=60)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            self.assertIn("PASS parser preimage", result.stdout)


if __name__ == "__main__":
    unittest.main()
