"""Public source export sanity check."""

from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PublicExportTests(unittest.TestCase):
    def test_public_sanitization_gate(self):
        result = subprocess.run(
            [sys.executable, "-B", "tools/check_public_export.py"],
            cwd=ROOT, capture_output=True, text=True, timeout=120,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("sanitization passed: 0 violations", result.stdout)


if __name__ == "__main__":
    unittest.main()
