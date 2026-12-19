"""Host regression for Z6III C2.01 vendor PTP 0x95Ex lookup routing (Bug C)."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

PROFILE_HEADER = """#ifndef FX_Z63_PTP_PROFILE_H
#define FX_Z63_PTP_PROFILE_H
#define FX_Z63_PTP_SESSION_ADDRESS 0x0ULL
#define FX_Z63_PTP_OPERATIONS_ADDRESS 0x0ULL
#define FX_Z63_PTP_OPERATIONS_CAPACITY 0u
#define FX_Z63_PTP_PAYLOAD_ADDRESS 0x0ULL
#define FX_Z63_PTP_CAPACITY_ADDRESS 0x0ULL
#define FX_Z63_PTP_INCOMING_ADDRESS 0x0ULL
#define FX_Z63_PTP_RESPONSE_ADDRESS 0x0ULL
#define FX_Z63_PTP_SEND_ADDRESS 0x0ULL
#define FX_Z63_PTP_RUNTIME_WORD_COUNT 0u
#define FX_Z63_PTP_RUNTIME_CHECKS(X)
#endif
"""


class Z63PtpRouteTests(unittest.TestCase):
    def test_lookup_distinguishes_stock_fallback_from_native_closed(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-ptp-route-", dir=build) as temporary:
            temp = Path(temporary)
            (temp / "z63_ptp_profile.h").write_text(PROFILE_HEADER, encoding="ascii")
            binary = temp / ("fixture.exe" if os.name == "nt" else "fixture")
            sources = [
                "src/memory.c",
                "src/ptp.c",
                "src/ptp_device_info.c",
                "src/native_ptp.c",
                "src/platform/z63_c201/ptp.c",
                "tests/z63_ptp_route_fixture.c",
            ]
            built = subprocess.run([
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                "-I", "include", "-I", "src", "-I", "core/extension_gate",
                "-I", "adapters/fenestra", "-I", "src/platform/z63_c201", "-I", str(temp),
                *sources, "-o", str(binary),
            ], cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True, text=True,
                                 timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("Z63_PTP_ROUTE_OK", ran.stdout)


if __name__ == "__main__":
    unittest.main()
