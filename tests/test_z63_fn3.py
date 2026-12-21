"""Host regressions for the C2.01 Port Fn3 (Fn1 + Fn2) slice."""
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_fn3_layout as layout  # noqa: E402


def stock_eg():
    for name in ("FENESTRA_Z63_ORIGINAL", "Z63_STOCK_EG_201", "Z63_STOCK_EG"):
        path = os.environ.get(name)
        if path and Path(path).is_file():
            data = Path(path).read_bytes()
            try:
                layout.stock_sha256(data)
            except ValueError:
                continue
            return data
    return None


class Fn3Tests(unittest.TestCase):
    def test_plan_addresses_are_unique_and_gated(self):
        eg = stock_eg()
        if eg is None:
            self.skipTest("set FENESTRA_Z63_ORIGINAL to the C2.01 EG image")
        plan = layout.build_candidate(eg)
        sites = [change.address for change in plan]
        self.assertEqual(len(sites), len(set(sites)), "duplicate patch address")
        # Every redirected word is an instruction or pointer the stock image
        # actually contains, and no patch collides with the report hook.
        for change in plan:
            before = layout.stock_bytes(eg, change.address, len(change.before))
            self.assertEqual(before, change.before, hex(change.address))
            self.assertNotEqual(change.address, 0x40D2BD94)
        entry = {change.address for change in plan
                 if change.address in (layout.ALLOW_ROLE, layout.TEXT_BIND)}
        self.assertEqual(entry, {layout.ALLOW_ROLE, layout.TEXT_BIND})

    def test_installer_policy_moved_to_plugin_callback(self):
        builder = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        self.assertNotIn("'src/platform/z63_c201/fn3.c'", builder)
        self.assertIn("'src/platform/z63_c201/fn3_report.S'", builder)
        self.assertIn("'src/platform/z63_c201/sdk_services/z63_fn3.c'", builder)
        self.assertIn("'src/platform/z63_c201/sdk_services/z63_callbacks.c'", builder)
        self.assertFalse((ROOT / "src/platform/z63_c201/fn3.c").exists())
        self.assertTrue((ROOT / "src/platform/z63_c201/fn3_report.S").is_file())
        adapter = (ROOT / "src/platform/z63_c201/sdk_services/z63_fn3.c").read_text(
            encoding="utf-8")
        for old_policy in ("fn3_native_patches", "fn3_native_pages",
                           "fn3_native_blobs", "fn3_cfg_crc32", "cfg_restore"):
            self.assertNotIn(old_policy, adapter)
        port = (ROOT / "src/platform/z63_c201/port.c").read_text(encoding="utf-8")
        self.assertEqual(port.count("fx_z63_fn3_boot(state)"), 1)

    @unittest.skipUnless(
        os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
        "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image",
    )
    def test_filter_and_menu_commit_unicorn(self):
        eg = stock_eg()
        self.assertIsNotNone(eg, "EG image does not match the pinned C2.01 hash")
        try:
            import unicorn  # noqa: F401
        except ImportError:
            self.skipTest("Unicorn is required")
        llvm = Path(os.environ.get("FENESTRA_LLVM_BIN", ""))
        if not (llvm / "clang").is_file() and not (llvm / "clang.exe").is_file():
            self.skipTest("clang is required")
        result = subprocess.run(
            [sys.executable, "-B", "tests/verify_z63_fn3.py", "--original", stock_eg_path(),
             "--llvm-tools", str(llvm)],
            cwd=ROOT, capture_output=True, text=True, timeout=300,
        )
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("report, stock mailbox and edges PASS", result.stdout)
        self.assertIn("20 writes verified", result.stdout)


def stock_eg_path():
    for name in ("FENESTRA_Z63_ORIGINAL", "Z63_STOCK_EG_201", "Z63_STOCK_EG"):
        path = os.environ.get(name)
        if path and Path(path).is_file():
            return path
    return ""


if __name__ == "__main__":
    unittest.main()
