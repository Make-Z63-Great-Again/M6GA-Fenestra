"""Host behavior checks for the shared freestanding string helpers."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class MemoryStringTests(unittest.TestCase):
    def test_helpers_live_in_the_shared_memory_layer(self):
        gate = (ROOT / "src/platform/z63_c201/fenestra_gate.c").read_text(
            encoding="utf-8")
        memory = (ROOT / "src/memory.c").read_text(encoding="utf-8")
        header = (ROOT / "include/fenestra_memory.h").read_text(encoding="utf-8")
        self.assertNotIn("char *fx_strchr(", gate)
        self.assertNotIn("int fx_strcmp(", gate)
        self.assertEqual(memory.count("char *fx_strchr("), 1)
        self.assertEqual(memory.count("int fx_strcmp("), 1)
        self.assertIn("#define strchr fx_strchr", header)
        self.assertIn("#define strcmp fx_strcmp", header)

    def test_fx_string_helpers_and_standard_macros(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="memory-strings-", dir=build) as temporary:
            folder = Path(temporary)
            harness = folder / "memory_strings.c"
            binary = folder / "fixture.exe"
            harness.write_text(r'''
#include <assert.h>
#include "fenestra_memory.h"
#include <string.h>
int main(void) {
    char text[] = "alpha=beta";
    assert(fx_strchr(text, '=') == text + 5);
    assert(fx_strchr(text, 'z') == 0);
    assert(fx_strcmp("alpha", "alpha") == 0);
    assert(fx_strcmp("alpha", "alphb") < 0);
    assert(fx_strcmp("b", "a") > 0);
    const char high[] = {(char)0xff, 0};
    const char low[] = {(char)0x01, 0};
    assert(fx_strcmp(high, low) > 0);
    assert(strchr(text, '=') == text + 5);
    assert(strcmp("a", "b") < 0);
    return 0;
}
''', encoding="ascii")
            subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", "-I", str(ROOT / "include"),
                str(ROOT / "src" / "memory.c"), str(harness), "-o", str(binary),
            ], cwd=ROOT, check=True, timeout=120)
            subprocess.run([str(binary)], cwd=ROOT, check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
