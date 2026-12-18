"""Host regression for the C2.01 card-slot write trace gate."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class MovieTraceTests(unittest.TestCase):
    def test_write_gate_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-movie-trace-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                       "src/platform/z63_c201/movie_trace.c",
                       "src/platform/z63_c201/item51.c",
                       "tests/z63_movie_trace_fixture.c", "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_write_site_pinned(self):
        sys_path = ROOT / "host"
        import sys
        sys.path.insert(0, str(sys_path))
        import z63_item51_preimages as preimages
        sites = {name: (site, word, target, link) for name, site, word, target, link in preimages.SITES}
        self.assertEqual(sites["movie.write_arm"], (0x402E2704, 0x94000F5C, 0x402E6474, True))
        windows = {name: (address, size) for name, address, size, _digest in preimages.WINDOWS}
        self.assertEqual(windows["movie.write_arm"], (0x402E26DC, 0x28))
        self.assertEqual(windows["movie.file_write"], (0x402E6474, 0x40))
        for name in ("movie.task_entry", "movie.write_arm", "movie.dispatch",
                     "movie.block_write", "movie.file_write"):
            address, size = windows[name]
            self.assertEqual(
                preimages.window_flags(address, size),
                preimages.FX_Z63_PREIMAGE_DEFERRED | preimages.FX_Z63_PREIMAGE_HOST_VERIFIED,
                name,
            )


if __name__ == "__main__":
    unittest.main()
