"""Regression test for tools/check_port_menu_decl.py."""
from __future__ import annotations

import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "tools/check_port_menu_decl.py"


class PortMenuDeclCheckTest(unittest.TestCase):
    def test_port_menu_sources_have_no_hardcoded_features(self) -> None:
        proc = subprocess.run(
            [sys.executable, "-B", str(SCRIPT)],
            cwd=str(ROOT),
            capture_output=True,
            text=True,
        )
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        self.assertIn("0 violations", proc.stdout)


if __name__ == "__main__":
    unittest.main()
