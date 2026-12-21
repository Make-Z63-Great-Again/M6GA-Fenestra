"""Host regression for the C2.01 ProRes v2 service hook."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


class ProResTests(unittest.TestCase):
    def build_and_run(self, prefix, sources, defines):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix=prefix, dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                       "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                       *defines, *sources, "-o", str(binary)]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_prores_v2_hook_fixture(self):
        sources = [
            "src/platform/z63_c201/video_controls.c",
            "src/platform/z63_c201/prores_hook.c",
            "src/platform/z63_c201/prores_writer_routes.c",
            "src/platform/z63_c201/item51.c",
            "tests/z63_prores_fixture.c",
        ]
        self.build_and_run("z63-prores-", sources, ["-DFX_Z63_PRO_RES_WRITER=1"])
        self.build_and_run("z63-prores-nowriter-", sources,
                           ["-DFX_Z63_PRO_RES_WRITER=0"])


if __name__ == "__main__":
    unittest.main()
