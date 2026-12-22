"""Host check: the Port accepts its own routes at shared stock leaves."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class RouteSiteTests(unittest.TestCase):
    def test_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-route-site-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            built = subprocess.run(
                [compiler, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                 "tests/z63_route_site_fixture.c", "-o", str(binary)],
                cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)


if __name__ == "__main__":
    unittest.main()
