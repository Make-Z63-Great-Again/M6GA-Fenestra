"""Host regression for the C2.01 ProRes writer descriptor edits."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class ProResWriterTests(unittest.TestCase):
    def test_writer_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-prores-writer-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "src/platform/z63_c201",
                       "src/platform/z63_c201/prores_writer.c",
                       "tests/z63_prores_writer_fixture.c", "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
