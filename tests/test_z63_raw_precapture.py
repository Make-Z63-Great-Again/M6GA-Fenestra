"""Host regressions for Item 51 C15/C30/C60/C120 HE/HE* RAW pre-capture."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_raw_precapture_preimages as preimages  # noqa: E402


class RawPrecaptureTests(unittest.TestCase):
    def test_host_state_machine_and_fail_closed_paths(self):
        compiler = shutil.which("clang") or shutil.which("gcc")
        self.assertIsNotNone(compiler, "Clang or GCC is required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-pc-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion",
                "-Wshadow", "-I", "include", "-I", "src/platform/z63_c201",
                "src/platform/z63_c201/sdk_services/z63_raw_precapture.c",
                "tests/z63_raw_precapture_fixture.c",
                "-o", str(binary),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True,
                                   text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                 text=True, timeout=30)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)

    def test_preimage_audit_deferred_flag_and_asm(self):
        audit = preimages.audit_ranges()
        deferred_names = {entry["name"] for entry in audit["windows_deferred"]}
        expected_deferred = {
            name for name, address, size, _digest in preimages.WINDOWS
            if not (preimages.STAGE6_SAFE_BEGIN <= address and
                    address + size <= preimages.STAGE6_SAFE_END)
        }
        self.assertEqual(deferred_names, expected_deferred)
        self.assertEqual(len(audit["windows_deferred"]), 25)
        for name, site, _exp, _target, _link in preimages.SITES:
            self.assertEqual(preimages.window_flags(site, 4), 3, name)
        for name, site, _word, _resume in preimages.ENTRY_SITES:
            self.assertEqual(preimages.window_flags(site, 4), 3, name)
        # The C60/C120 action bodies sit below the stage-6 safe window and are
        # host-verified only; their value triples live in safe rodata.
        self.assertIn(
            {"name": "release.c60_c120_actions", "address": "0x4061d0e0",
             "bytes": 0xE0, "flags": 3}, audit["windows_deferred"])
        rows = [(name, address, size, bytes.fromhex(digest))
                for name, address, size, digest in preimages.WINDOWS]
        asm = "\n".join(preimages.assembly_rows(rows))
        self.assertIn(".quad 0x4554e430\n.word 0x30,0x3", asm)
        self.assertIn(".quad 0x4554e9a0\n.word 0x30,0x3", asm)
        self.assertIn(".quad 0x403bdd94\n.word 0x50,0x3", asm)
        self.assertIn(".quad 0x42bd9a48\n.word 0xc,0x0", asm)
        self.assertIn(".quad 0x42bd9a3c\n.word 0x30,0x0", asm)
        self.assertIn(".quad 0x4061d0e0\n.word 0xe0,0x3", asm)

    @unittest.skipUnless(
        os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
        "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image",
    )
    def test_original_image_preimages(self):
        original = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ["Z63_STOCK_EG_201"]
        report = ROOT / "build" / "z63-raw-precapture-preimages.json"
        report.parent.mkdir(exist_ok=True)
        result = subprocess.run(
            [sys.executable, "tests/verify_z63_raw_precapture_preimages.py",
             "--original", original, "--json", str(report)],
            cwd=ROOT, capture_output=True, text=True, timeout=120,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn('"passed": true', report.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
