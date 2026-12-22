"""Host check: the Port restores plugin-owned state when the plugin goes away."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / "src" / "platform" / "z63_c201"


class PluginReleaseTests(unittest.TestCase):
    def test_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-plugin-release-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            (Path(temporary) / "fn3_sites.h").write_text(
                "static const FxZ63Fn3Site fn3_sites[] = {"
                "{0x60000000u, 200u, 20u}, {0x60000008u, 202u, 22u}};\n"
                "static const struct { uint64_t va; uint32_t stock, target; } fn3_page_words[] = {"
                "{0xA00000000ull, 100u, 1u}, {0xA00000004ull, 101u, 2u}, {0xA00000008ull, 102u, 3u}};\n"
                "static const struct { uint32_t va, bytes; } fn3_blobs[] = {{0x60000040u, 32u}};\n"
                "#define FN3_REPORT_SITE 0x60000100u\n", encoding="ascii")
            built = subprocess.run(
                [compiler, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Werror",
                 "-I", temporary, "-I", "include", "-I", str(PORT), "-I", str(PORT / "sdk_services"),
                 str(PORT / "sdk_services" / "z63_desqueeze.c"),
                 "src/memory.c", "tests/z63_plugin_release_fixture.c", "-o", str(binary)],
                cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("PASS plugin release", run.stdout)
            self.assertNotIn("SKIP", run.stdout)


if __name__ == "__main__":
    unittest.main()
