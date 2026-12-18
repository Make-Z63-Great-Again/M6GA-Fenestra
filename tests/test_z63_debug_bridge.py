"""Host regressions for the C2.01 debug bridge protocol, CLI, and build."""
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))

import z63_debug_cli as cli
from ptp_client import Client
import z63_ptp_profile as ptp_profile


def _compiler():
    compiler = shutil.which("clang") or shutil.which("gcc")
    if not compiler:
        raise unittest.SkipTest("host C compiler required")
    return compiler


class BridgeServer:
    def __init__(self, *, auto_ack=True):
        self.auto_ack = auto_ack
        self.submitted = None
        self.issue_count = 0
        self.completed_sequence = 0
        self.completed_result = 0
        self.pending_sequence = 0
        self.pending_action = 0
        self.denied_write_attempts = 0
        self.bad_flags = False
        self.modules = [
            {
                "name": f"mod{i}".encode(),
                "digest": bytes([i]) * 32,
                "phase": i % 5,
                "entered": 1 if i else 0,
                "ui_puts": i,
                "bytes": 1000 + i,
            }
            for i in range(9)
        ]
        self.log_records = [
            {"sequence": seq, "time": seq * 10, "level": seq & 3,
             "text": f"event{seq}".encode()}
            for seq in range(3, 19)
        ]
        self.log_dropped = 2

    def hello(self):
        return (
            struct.pack("<4sIQ4I", b"FXP2", 2, 0x123456789, 1024, 515, 201, 1)
            + struct.pack("<I", 0) + struct.pack("<I", 4)
            + b"Z6III".ljust(24, b"\0")
        )

    def read(self, opcode, params, maximum):
        if opcode == 0x95E0:
            return self.hello()
        if opcode != 0x95E2 or maximum != 1056 or self.submitted is None:
            raise AssertionError("unexpected PTP read")
        request = self.submitted
        magic, version, backend_op, _session, request_id, length, status, crc = \
            struct.unpack_from("<4sHHQIIII", request)
        if (magic, version, backend_op, status) != (b"FXP2", 2, cli.BRIDGE_OPERATION, 0):
            raise AssertionError("unexpected FXP2 submit")
        if zlib.crc32(request[:28] + b"\0" * 4 + request[32:]) != crc:
            raise AssertionError("bad FXP2 request CRC")
        reply = self.debug_reply(request[32:32 + length])
        head = bytearray(request[:24])
        struct.pack_into("<I", head, 20, len(reply))
        raw = bytes(head) + struct.pack("<I", 0x80000000) + bytes(4) + reply
        crc = zlib.crc32(raw[:28] + bytes(4) + raw[32:]) & 0xFFFFFFFF
        return raw[:28] + struct.pack("<I", crc) + raw[32:]

    def write(self, opcode, params, payload):
        if opcode != 0x95E1 or params:
            raise AssertionError("unexpected PTP write")
        self.submitted = bytes(payload)

    def _reply(self, operation, request_id, status=0, data=b"", *, flags=1, sequence=0):
        return struct.pack(
            "<4sHHIIIIII", b"FDBR", 1, operation, request_id, status,
            len(data), 0 if self.bad_flags else flags, sequence, 0,
        ) + data

    def debug_reply(self, request):
        magic, version, operation, request_id, arg0, address, arg1, reserved = \
            struct.unpack("<4sHHIIQII", request)
        if (magic, version, reserved) != (b"FDBG", 1, 0) or not request_id:
            return self._reply(operation, request_id, 4)
        if operation == cli.WRITE_MEMORY:
            self.denied_write_attempts += 1
            return self._reply(operation, request_id, 5)
        if operation == cli.STATUS:
            if self.pending_sequence and self.auto_ack:
                self.completed_sequence = self.pending_sequence
                self.completed_result = 0
                self.pending_sequence = 0
            data = struct.pack(
                "<14I", 1, 1, 0, 1, 1, len(self.modules), 6,
                min(16, len(self.log_records)), self.log_dropped,
                self.issue_count, self.completed_sequence, self.completed_result, 1, 1)
            return self._reply(operation, request_id, 0, data)
        if operation == cli.REGISTERS:
            return self._reply(operation, request_id, 0, struct.pack("<10Q", *range(10)))
        if operation == cli.READ_MEMORY:
            if not 1 <= arg1 <= 512:
                return self._reply(operation, request_id, 1)
            if address < 0xA00010000 or address + arg1 > 0xA00011000:
                return self._reply(operation, request_id, 5)
            data = bytes((address + index) & 0xFF for index in range(arg1))
            return self._reply(operation, request_id, 0, data)
        if operation == cli.MODULES:
            if not 1 <= arg1 <= 8:
                return self._reply(operation, request_id, 1)
            chosen = self.modules[arg0:arg0 + arg1]
            body = bytearray(struct.pack("<II", len(self.modules), len(chosen)))
            for module in chosen:
                body.extend(module["name"].ljust(16, b"\0"))
                body.extend(module["digest"])
                body.extend(struct.pack(
                    "<4I", module["phase"], module["entered"],
                    module["ui_puts"], module["bytes"]))
            return self._reply(operation, request_id, 0, bytes(body))
        if operation == cli.LOGS:
            if not 1 <= arg1 <= 8:
                return self._reply(operation, request_id, 1)
            chosen = [row for row in self.log_records if row["sequence"] > address][:arg1]
            last = chosen[-1]["sequence"] if chosen else 0
            body = bytearray(struct.pack("<QII", last, self.log_dropped, len(chosen)))
            for row in chosen:
                text = row["text"]
                body.extend(struct.pack(
                    "<4I", row["sequence"], row["time"], row["level"], len(text)))
                body.extend(text.ljust(48, b"\0"))
            return self._reply(operation, request_id, 0, bytes(body))
        if operation == cli.MENU:
            data = struct.pack(
                "<IIIIQQ", 1, 51, 2, 0, 0x0002000070000000, 0xA1001234)
            return self._reply(operation, request_id, 0, data)
        if operation == cli.TRIGGER:
            if arg0 not in (1, 2) or address or arg1:
                return self._reply(operation, request_id, 1)
            if self.pending_sequence:
                return self._reply(operation, request_id, 2)
            self.issue_count += 1
            self.pending_sequence = self.issue_count
            self.pending_action = arg0
            data = struct.pack("<II", self.issue_count, arg0)
            return self._reply(operation, request_id, 0, data)
        return self._reply(operation, request_id, 3)


class DebugProtocolTests(unittest.TestCase):
    def test_c_protocol_fixture(self):
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-debug-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                _compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", "-I", str(ROOT / "include"),
                str(ROOT / "src" / "z63_debug_protocol.c"),
                str(ROOT / "src" / "memory.c"),
                str(ROOT / "tests" / "z63_debug_protocol_fixture.c"),
                "-o", str(binary),
            ]
            built = subprocess.run(command, capture_output=True, text=True, timeout=60)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("Z63_DEBUG_PROTOCOL_OK", ran.stdout)


class DebugCliTests(unittest.TestCase):
    def setUp(self):
        self.server = BridgeServer()
        self.transport = self.server
        self.client = Client(self.transport)
        self.bridge = cli.DebugBridgeClient(self.client)
        self.bridge.hello()

    def test_status_registers_and_menu(self):
        status = self.bridge.status()
        self.assertTrue(status["read_only"])
        self.assertFalse(status["write_enabled"])
        self.assertEqual(status["modules"], {"total": 9, "active": 6})
        self.assertEqual(self.bridge.registers()["CurrentEL"], "0x0000000000000000")
        self.assertEqual(self.bridge.registers()["CNTFRQ_EL0"], "0x0000000000000009")
        menu = self.bridge.menu()
        self.assertEqual(menu["rows"], 51)
        self.assertEqual(menu["page_identity"], "0x0002000070000000")

    def test_memory_chunks_and_denial(self):
        data = self.bridge.read_memory(0xA00010000, 600)
        self.assertEqual(data[:5], b"\x00\x01\x02\x03\x04")
        self.assertEqual(data[-1], bytes([(0xA00010000 + 599) & 0xFF])[0])
        with self.assertRaises(cli.DebugBridgeError) as caught:
            self.bridge.read_memory(0x40160000, 16)
        self.assertEqual(caught.exception.status, 5)

    def test_module_and_log_pagination(self):
        modules = self.bridge.modules(8)
        self.assertEqual(modules["total"], 9)
        self.assertEqual([entry["index"] for entry in modules["modules"]], list(range(9)))
        self.assertEqual(modules["modules"][8]["sha256"], "08" * 32)
        logs = self.bridge.logs(after=0, all_records=True)
        self.assertEqual([entry["sequence"] for entry in logs["records"]], list(range(3, 19)))
        self.assertEqual(logs["dropped"], 2)
        page = self.bridge.logs(after=3, count=4)
        self.assertEqual([entry["sequence"] for entry in page["records"]], [4, 5, 6, 7])
        self.assertEqual(page["last_sequence"], 7)

    def test_trigger_wait_and_timeout(self):
        result = self.bridge.trigger("selftest", wait=True, timeout=1)
        self.assertTrue(result["completed"])
        self.assertEqual(result["sequence"], 1)
        self.assertEqual(result["result"], 0)
        self.server.auto_ack = False
        with self.assertRaises(TimeoutError):
            self.bridge.trigger("ui-refresh", wait=True, timeout=0.05)

    def test_write_command_is_denied_without_effect(self):
        with self.assertRaises(cli.DebugBridgeError) as caught:
            self.bridge._request(cli.WRITE_MEMORY, address=0xA00010000, arg1=4)
        self.assertEqual(caught.exception.status, 5)
        self.assertEqual(self.server.denied_write_attempts, 1)

    def test_reply_requires_read_only_flag(self):
        self.server.bad_flags = True
        with self.assertRaises(ValueError):
            self.bridge.status()
        self.server.bad_flags = False

    def test_cli_main_emits_structured_status(self):
        output = io.StringIO()
        with mock.patch.object(cli, "_open_transport", return_value=contextlib.nullcontext(self.transport)):
            with contextlib.redirect_stdout(output):
                self.assertEqual(cli.main(["status"]), 0)
        document = json.loads(output.getvalue())
        self.assertEqual(document["command"], "status")
        self.assertTrue(document["read_only"])
        self.assertFalse(document["result"]["write_enabled"])

    def test_import_does_not_open_transport(self):
        self.assertFalse(hasattr(cli, "transport"))


class DebugPreimageTests(unittest.TestCase):
    def test_invalid_window_fails_closed(self):
        with self.assertRaises(ValueError):
            ptp_profile.verify(bytearray(0x700000), complete=False)

    @unittest.skipUnless(os.environ.get("Z63_STOCK_EG_201"),
                         "set Z63_STOCK_EG_201 to a local C2.01 EG")
    def test_stock_eg_and_mutated_callback(self):
        original = Path(os.environ["Z63_STOCK_EG_201"]).read_bytes()
        report = ptp_profile.verify(original)
        self.assertTrue(report["fail_closed"])
        self.assertEqual(len(report["hooks"]), 3)
        prefix = bytearray(original[:0x700000])
        ptp_profile.verify(prefix, complete=False)
        prefix[0x40831300 - ptp_profile.APPLICATION_BASE] ^= 1
        with self.assertRaises(ValueError):
            ptp_profile.verify(prefix, complete=False)


class DebugModuleBuildTests(unittest.TestCase):
    def test_module_state_machine_fixture(self):
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-debug-module-", dir=build) as temporary:
            binary = Path(temporary) / "fixture.exe"
            command = [
                _compiler(), "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", "-I", str(ROOT / "include"),
                str(ROOT / "tests" / "z63_debug_module_fixture.c"),
                str(ROOT / "src" / "memory.c"), "-o", str(binary),
            ]
            built = subprocess.run(command, capture_output=True, text=True, timeout=60)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            ran = subprocess.run([str(binary)], capture_output=True, text=True, timeout=10)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("Z63_DEBUG_MODULE_OK", ran.stdout)

    def test_debug_bridge_portable_wlm_builds_with_locked_capabilities(self):
        clang = shutil.which("clang")
        lld = shutil.which("ld.lld")
        if not clang or not lld:
            self.skipTest("LLVM AArch64 compiler/linker required")
        build = ROOT / "build"
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="z63-debug-wlm-", dir=build) as temporary:
            output = Path(temporary) / "module"
            command = [
                sys.executable, "-B", str(ROOT / "fenestra.py"), "module",
                str(ROOT / "modules" / "debug_bridge" / "module.c"),
                "--id", "debug_bridge", "--portable", "--required", "0x310000",
                "--output-dir", str(output),
            ]
            built = subprocess.run(command, cwd=ROOT, capture_output=True, text=True, timeout=120)
            self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
            package = output / "debug_bridge.wlm"
            self.assertTrue(package.is_file())
            data = package.read_bytes()
            self.assertEqual(data[:8], b"FENESTRA")
            report = json.loads((output / "module.json").read_text(encoding="utf-8"))
            self.assertEqual(report["modules"][0]["required"], 0x310000)
            self.assertTrue(report["portable"])
            self.assertEqual(report["modules"][0]["sha256"],
                             hashlib.sha256(data).hexdigest())


if __name__ == "__main__":
    unittest.main()
