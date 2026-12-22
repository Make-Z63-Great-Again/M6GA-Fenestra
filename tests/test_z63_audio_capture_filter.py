"""Host checks for the C2.01 audio capture filter service and its route."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / "src" / "platform" / "z63_c201"


class AudioCaptureFilterTests(unittest.TestCase):
    def test_service_fixture(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-audio-filter-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                "-I", "include", "-I", str(PORT), "-DFX_Z63_AUDIO_FILTER_HOST=1",
                str(PORT / "audio_capture_filter.c"),
                "src/memory.c", "tests/z63_audio_capture_filter_fixture.c", "-o", str(binary),
            ]
            if os.name != "nt":
                command.append("-lm")
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            run = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True, timeout=60)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)
            self.assertIn("PASS audio capture filter", run.stdout)

    def test_gate_runs_the_displaced_instructions(self):
        text = (PORT / "audio_capture_routes.S").read_text(encoding="utf-8")
        body = text[text.index("1:  mov x8"):]
        order = ["mov x8, #0xfa58", "ldr x9, [x19, #0x28]", "movk x8, #0x2e7, lsl #16",
                 "movk x8, #0xa, lsl #32", "movk x8, #0, lsl #48", "movz x16, #0x14dc",
                 "movk x16, #0x40c8, lsl #16", "br x16"]
        places = [body.index(line) for line in order]
        self.assertEqual(places, sorted(places))


if __name__ == "__main__":
    unittest.main()
