"""Link the Port I/O wrappers to mock stock callbacks, without BOOT or hardware."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class PortDriveTests(unittest.TestCase):
    def test_selected_drive(self):
        with tempfile.TemporaryDirectory() as tmp:
            profile = Path(tmp) / "card_boot_profile.h"
            profile.write_text(
                "#pragma once\n#include <stdint.h>\n"
                "extern _Atomic uint32_t control[16];\n"
                "#define FX_BOOT_CONTROL_ADDRESS ((uintptr_t)control)\n"
                "int32_t fx_z63_stock_journal_native_open(const char *, uint32_t, uint32_t);\n"
                "#define FX_BOOT_OPEN fx_z63_stock_journal_native_open\n",
                encoding="ascii",
            )
            binary = Path(tmp) / "test-drive"
            subprocess.run([
                shutil.which("clang") or "gcc", "-std=c11", "-Wall", "-Werror",
                "-ffunction-sections", "-fdata-sections", "-DFX_Z63_EMBEDDED=1",
                "-include", str(profile), "-I", tmp, "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/movie_trace.c", "tests/z63_port_drive_fixture.c",
                "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections",
                "-o", str(binary)
            ], cwd=ROOT, check=True)
            subprocess.run([str(binary)], check=True, timeout=10)
