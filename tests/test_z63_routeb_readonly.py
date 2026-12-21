"""Host checks for the Route B read-only real-camera evidence script."""
from pathlib import Path
import json
import os
import subprocess
import sys
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import z63_routeb_readonly as routeb  # noqa: E402


class RouteBReadonlyTests(unittest.TestCase):
    def test_stock_sites_and_forbidden_points_are_pinned(self):
        original = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201")
        if not original:
            self.skipTest("set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201")
        report = routeb.verify_stock(original)
        errors = report["errors"]
        # Public snapshots keep word/window pins but replace the full image hash with a placeholder.
        if routeb.STOCK_SHA256.startswith("<") and routeb.STOCK_SHA256.endswith(">"):
            errors = [error for error in errors
                      if not error.startswith("stock EG SHA-256 mismatch:")]
        self.assertEqual(errors, [])
        self.assertEqual(report["words"]["routeb.jpeg_site"], "0x97ff437b")
        self.assertEqual(report["words"]["routeb.heif_site"], "0x97ff4180")
        self.assertEqual(report["words"]["routeb.lv_site"], "0x9407783d")
        self.assertEqual(report["words"]["routeb.af_site"], "0x9401cafa")

    def test_read_plan_is_ddr_only_and_uses_only_read_command(self):
        plan = routeb.build_read_plan(0xA03D00000, 0xA03D00100,
                                      0xA03D00200, 0xA03D00300, 0xA03D00400)
        self.assertEqual(plan[0]["address"], "0xa03d849e0")
        addresses = {row["address"] for row in plan}
        for expected in ("0xa03d21cd8", "0xa03d21d10", "0xa02e62328",
                         "0xa02e623a8", "0xa03d00000"):
            self.assertIn(expected, addresses)
        for row in plan:
            address = int(row["address"], 0)
            self.assertLessEqual(row["length"], 512)
            self.assertTrue(routeb.in_ddr(address, row["length"]), row)
            command = routeb.bridge_command(
                sys.executable, "host/z63_debug_cli.py", address, row["length"])
            self.assertIn("read", command)
            self.assertEqual(command[2], "read")
            for word in ("write", "toggle", "gate-set", "key", "trigger"):
                self.assertNotIn(word, command)
        with self.assertRaises(ValueError):
            routeb.bridge_command(sys.executable, "bridge", 0x40E8F278, 4)

    def test_camera_capture_only_calls_bridge_read_and_decodes_snapshot(self):
        k = 0xA03D00000
        p = 0xA03D01000
        f = 0xA03D02000
        c = 0xA03D03000
        s = 0xA03D04000
        payloads = {}

        def put64(addr, value):
            payloads[addr] = value.to_bytes(8, "little")

        def put32(addr, value):
            payloads[addr] = value.to_bytes(4, "little")

        put32(0xA03D849E0, 12)
        put32(k, 12)
        put64(k + 0x600, p)
        put64(k + 0x620, f)
        put64(k + 0x710, c)
        put64(k + 0xA58, s)
        d = bytearray(0x28)
        d[0x08:0x0A] = (6048).to_bytes(2, "little")
        d[0x0A:0x0C] = (6048).to_bytes(2, "little")
        d[0x0C:0x0E] = (6048).to_bytes(2, "little")
        d[0x0E:0x10] = (4032).to_bytes(2, "little")
        d[0x10:0x12] = (6048).to_bytes(2, "little")
        d[0x12:0x14] = (4032).to_bytes(2, "little")
        d[0x14:0x16] = (8).to_bytes(2, "little")
        d[0x16:0x18] = (4).to_bytes(2, "little")
        d[0x18:0x20] = (0xA03D10000).to_bytes(8, "little")
        d[0x20:0x28] = (0xA03D10000 + 6048 * 4032).to_bytes(8, "little")
        payloads[p + 0x30] = bytes(d)
        cblock = bytearray(0x94)
        cblock[0x00:0x04] = (0).to_bytes(4, "little")
        cblock[0x28:0x2C] = (0).to_bytes(4, "little")
        cblock[0x90:0x94] = (0).to_bytes(4, "little")
        payloads[c + 0x26C] = bytes(cblock)
        payloads[c + 0x71] = b"\0"
        payloads[c + 0x2578] = (0).to_bytes(4, "little")
        sblock = bytearray(0x18)
        sblock[0:4] = (1000).to_bytes(4, "little")
        sblock[8:12] = (1000).to_bytes(4, "little")
        sblock[0x10:0x14] = (0).to_bytes(4, "little")
        payloads[s + 0x380] = bytes(sblock)
        s390 = bytearray(0x58)
        payloads[s + 0x390] = bytes(s390)
        payloads[s + 0x8E8] = (0).to_bytes(4, "little")

        def fake_run(command, **kwargs):
            self.assertEqual(command[2], "read")
            address = int(command[command.index("--address") + 1], 0)
            length = int(command[command.index("--length") + 1], 0)
            data = payloads.get(address, b"\0" * length)
            if address == p + 0x30:
                data = payloads[address]
            data = data[:length].ljust(length, b"\0")
            reply = {
                "command": "read", "command_is_read_only": True,
                "flash_write": False, "nvm_write": False,
                "firmware_write": False, "arbitrary_memory_write": False,
                "result": {"hex": data.hex()},
            }
            return mock.Mock(returncode=0, stdout=json.dumps(reply), stderr="")

        args = mock.Mock(
            python=sys.executable,
            bridge=ROOT / "host" / "z63_debug_cli.py",
            timeout=5.0, k=k, p=None, f=None, c=None, s=None,
            scene="fx-jpeg-l", previous=None,
        )
        with mock.patch.object(routeb.subprocess, "run", side_effect=fake_run) as run:
            snapshot = routeb.camera_capture(args)
        self.assertGreater(run.call_count, 10)
        self.assertTrue(snapshot["read_only"])
        self.assertEqual(snapshot["values"]["shot_counter"], 12)
        self.assertEqual(snapshot["values"]["k_job_id"], 12)
        self.assertEqual(snapshot["values"]["c_image_area"], 0)
        self.assertEqual(snapshot["values"]["s_image_area"], 0)
        self.assertTrue(snapshot["checks"]["descriptor_fx_baseline"])
        self.assertTrue(snapshot["checks"]["area_context_matches_session"])
        self.assertTrue(snapshot["checks"]["scene_area_matches"])


if __name__ == "__main__":
    unittest.main()
