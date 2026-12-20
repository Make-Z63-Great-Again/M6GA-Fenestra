"""Controlled Nikon Z6III C2.01 debug bridge CLI over native USB/PTP.

Importing this module does not open a camera. The bridge can read diagnostics
and issue gated key, runtime-toggle, health-smoke, volatile-config and debug
scratch commands. Flash/NOR/NAND, NVM, firmware loading and arbitrary memory
writes are not exposed by the protocol or CLI.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import time
import zlib

from ptp_client import Client

BRIDGE_OPERATION = 10
PROTOCOL_VERSION = 2
PROTOCOL_VERSION_V1 = 1
HEADER = 32
MAX_DATA = 768
MAX_PAYLOAD = 64
MAX_CLI_READ = 16 * 1024 * 1024
CONFIG_SLOTS = 8
PROBE_BYTES = 256
TEST_PAGE = 24
TEST_ALL = 0xFFFFFFFF

STATUS = 1
REGISTERS = 2
READ_MEMORY = 3
MODULES = 4
LOGS = 5
MENU = 6
TRIGGER = 7
WRITE_MEMORY = 9
REMOTE_KEY = 10
REMOTE_TOGGLE = 11
REMOTE_TEST = 12
CONFIG_GET = 13
CONFIG_SET = 14
PROBE_WRITE = 15
PROBE_READ = 16
GATE_GET = 17
GATE_SET = 18
DIAG_DUMP = 19
DIAG_READ = 20
FLAG_CLEAR = 21
FS_STAT = 22
FS_READ_CHUNK = 23
FS_WRITE_BEGIN = 24
FS_WRITE_CHUNK = 25
FS_WRITE_COMMIT = 26
FS_WRITE_ABORT = 27
UI_TAP = 28
UI_GOTO = 29
UI_STATE = 30
FS_LIST = 31
FS_DELETE = 32
FS_BACKUPS = 33
FS_ROLLBACK = 34
FS_AUDIT = 35
V1_OPERATIONS = frozenset((STATUS, REGISTERS, READ_MEMORY, MODULES, LOGS, MENU, TRIGGER))

GATE_MASTER = 0xFFFFFFFF
GATE_FLAG_ENABLE = 1
GATE_FLAG_PERSIST = 2
FLAG_CLEAR_BACKUP = 1
FS_CHUNK = 512
FS_MAX_NAME = 48
FS_MAX_FILE_BYTES = 16 * 1024 * 1024
FS_MAX_TOTAL_BYTES = 64 * 1024 * 1024
FS_LIST_PAGE = 8
MAX_REQ_PAYLOAD = FS_CHUNK
FS_CHECK_CRC32 = 1
FS_CHECK_SHA256 = 2
CARD_ALLOWED_DIRS = ("FONTS", "PORTS", "SND", "PLUGINS")
CARD_ALLOWED_EXTS = (
    ".cfg", ".txt", ".log", ".bin", ".wlm", ".hif", ".jsn", ".json",
    ".nor", ".0", ".1", ".wav",
)
UI_NORM_MAX = 10000
UI_ACTIONS = {"tap": 0, "press": 1, "release": 2}
UI_PAGE_ALIASES = {
    "setup": 690,
    "fenestra": 0x7000,
    "h265": 0x7004,
    "nraw": 0x7005,
    "desqueeze": 0x7006,
}


def validate_card_name(name):
    if not isinstance(name, str) or not name:
        raise ValueError("card filename must be a non-empty string")
    raw = name.encode("ascii")
    if len(raw) >= FS_MAX_NAME:
        raise ValueError(f"card filename must be < {FS_MAX_NAME} bytes")
    parts = name.split("/")
    if len(parts) > 2 or any(not part for part in parts):
        raise ValueError(f"invalid card path: {name!r}")
    if len(parts) == 2 and parts[0].upper() not in CARD_ALLOWED_DIRS:
        raise ValueError(f"directory {parts[0]!r} not in A:\\FENESTRA\\ allowlist")
    filename = parts[-1]
    if (filename.startswith(".") or filename.endswith(".") or ".." in filename or
            ".." in name):
        raise ValueError(f"invalid card filename: {name!r}")
    for ch in name:
        code = ord(ch)
        if code <= 0x20 or code >= 0x7F or ch in '\\:*?"<>|~':
            raise ValueError(f"forbidden character in card filename: {name!r}")
    for part in parts:
        if part.endswith(".") or part.startswith(".") or len(part) > 31:
            raise ValueError(f"invalid card path segment: {part!r}")
    base = filename.split(".", 1)[0].upper()
    if base in ("CON", "PRN", "AUX", "NUL") or (
            len(base) == 4 and base[:3] in ("COM", "LPT") and base[3] in "123456789"):
        raise ValueError(f"reserved device name in card path: {name!r}")
    dot = filename.rfind(".")
    if dot <= 0 or dot == len(filename) - 1:
        raise ValueError(f"card filename missing extension: {name!r}")
    ext = filename[dot:].lower()
    if ext not in CARD_ALLOWED_EXTS:
        raise ValueError(f"extension {ext!r} not in A:\\FENESTRA\\ allowlist")
    if name.upper() == "AUDIT.LOG":
        raise ValueError("AUDIT.LOG is moved only by the camera audit path")
    return raw


def validate_card_read_path(name):
    if not isinstance(name, str) or not name:
        raise ValueError("card path must be a non-empty string")
    raw = name.encode("ascii")
    if len(raw) >= FS_MAX_NAME:
        raise ValueError(f"card path must be < {FS_MAX_NAME} bytes")
    parts = name.split("/")
    if len(parts) > 2 or any(not p or p in (".", "..") for p in parts):
        raise ValueError(f"invalid card path: {name!r}")
    if len(parts) == 2:
        if parts[0].upper() not in (*CARD_ALLOWED_DIRS, "BACKUP"):
            raise ValueError(f"directory {parts[0]!r} not in A:\\FENESTRA\\ read allowlist")
        if parts[0].upper() == "BACKUP":
            if parts[1].startswith(".") or parts[1].endswith(".") or ".." in parts[1]:
                raise ValueError(f"invalid backup path: {name!r}")
        elif not parts[1] or parts[1].startswith(".") or parts[1].endswith("."):
            raise ValueError(f"invalid card path: {name!r}")
    for ch in name:
        code = ord(ch)
        allowed_tilde = len(parts) == 2 and parts[0].upper() == "BACKUP"
        if (code <= 0x20 or code >= 0x7F or ch in '\\:*?"<>|' or
                (ch == "~" and not allowed_tilde)):
            raise ValueError(f"forbidden character in card path: {name!r}")
    return raw


def load_wlm_jsn_pair(wlm_path, jsn_path):
    """Validate a local WLM + manifest pair before any transport is opened."""
    wlm_path = Path(wlm_path)
    jsn_path = Path(jsn_path)
    wlm_name = wlm_path.name
    if not wlm_name.lower().endswith(".wlm"):
        raise ValueError(f"WLM pair source must end with .wlm: {wlm_name!r}")
    if not jsn_path.name.lower().endswith((".jsn", ".json")):
        raise ValueError(f"JSN source must end with .jsn or .json: {jsn_path.name!r}")
    validate_card_name(wlm_name)
    stem = wlm_name[:-4]
    jsn_name = f"{stem}.jsn"
    validate_card_name(jsn_name)
    if not wlm_path.is_file() or not jsn_path.is_file():
        raise ValueError("both WLM and JSN sources must be existing files")
    wlm = wlm_path.read_bytes()
    jsn = jsn_path.read_bytes()
    if len(wlm) > FS_MAX_FILE_BYTES or len(jsn) > FS_MAX_FILE_BYTES:
        raise ValueError("card write payload exceeds 16 MiB limit")
    try:
        doc = json.loads(jsn.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ValueError(f"JSN is not valid UTF-8 JSON: {error}") from error
    if not isinstance(doc, dict):
        raise ValueError("JSN must be a JSON object")
    try:
        if "schema" in doc:
            from module_manifest import validate_manifest
            manifest = validate_manifest(doc)
        else:
            manifest = doc
    except (KeyError, TypeError, ValueError) as error:
        raise ValueError(f"invalid JSN module manifest: {error}") from error
    wlm_sha = hashlib.sha256(wlm).hexdigest()
    sha = manifest.get("sha256")
    if not isinstance(sha, str) or len(sha) != 64 or \
            any(ch not in "0123456789abcdefABCDEF" for ch in sha) or \
            sha.lower() != wlm_sha:
        raise ValueError("JSN sha256 differs from WLM")
    size = manifest.get("bytes")
    if isinstance(size, bool) or not isinstance(size, int) or size != len(wlm):
        raise ValueError("JSN bytes differs from WLM")
    package_id = manifest.get("package_id")
    if not isinstance(package_id, str) or package_id.lower() != stem.lower():
        raise ValueError("JSN package_id differs from WLM filename stem")
    file_name = manifest.get("file")
    if file_name is not None and (
            not isinstance(file_name, str) or file_name.lower() != wlm_name.lower()):
        raise ValueError("JSN file differs from WLM filename")
    return {
        "wlm_name": wlm_name,
        "jsn_name": jsn_name,
        "wlm": wlm,
        "jsn": jsn,
        "package_id": package_id,
        "wlm_sha256": wlm_sha,
        "jsn_sha256": hashlib.sha256(jsn).hexdigest(),
    }


def parse_ui_page(text):
    key = str(text).strip().lower()
    if key in UI_PAGE_ALIASES:
        return UI_PAGE_ALIASES[key]
    return int(key, 0)

STATUS_NAMES = {
    0: "ok",
    1: "argument",
    2: "busy",
    3: "unsupported",
    4: "integrity",
    5: "denied",
    6: "bounds",
    7: "stale",
    8: "not_ready",
    9: "no_space",
    10: "low_power",
    11: "rollback_failed",
    12: "not_found",
}
REGISTER_NAMES = (
    "CurrentEL", "DAIF", "TTBR0_EL1", "TTBR1_EL1", "TCR_EL1",
    "MAIR_EL1", "VBAR_EL1", "TPIDRRO_EL0", "CNTPCT_EL0", "CNTFRQ_EL0",
)
TRIGGER_ACTIONS = {"selftest": 1, "ui-refresh": 2, "ui_refresh": 2}
PHASE_NAMES = ("loading", "active", "finished", "stopped", "fault")
KEY_CODES = {
    "up": 1, "down": 2, "left": 3, "right": 4,
    "ok": 5, "menu": 6, "back": 7,
}
KEY_MASKS = {
    "up": 1 << 5,
    "down": 1 << 4,
    "left": 1 << 6,
    "right": 1 << 7,
    "ok": 1 << 16,
    "menu": 1 << 31,
    "back": 1 << 30,
}


class DebugBridgeError(RuntimeError):
    def __init__(self, status, operation=None):
        name = STATUS_NAMES.get(status, f"unknown_{status}")
        self.status = status
        self.operation = operation
        suffix = f" for operation {operation}" if operation is not None else ""
        super().__init__(f"debug bridge response {name}{suffix}")


class DebugBridgeClient:
    def __init__(self, client, *, protocol=None):
        if not isinstance(client, Client):
            raise TypeError("Fenestra Client required")
        if protocol not in (None, PROTOCOL_VERSION_V1, PROTOCOL_VERSION):
            raise ValueError("debug bridge protocol must be 1, 2 or None")
        self.client = client
        self.next_request = 0
        self.protocol_version = PROTOCOL_VERSION if protocol is None else protocol

    def hello(self):
        report = self.client.hello()
        if not self.client.capabilities & (1 << (BRIDGE_OPERATION - 1)):
            raise RuntimeError("endpoint does not advertise the C2.01 debug bridge")
        return report

    def _exchange(self, version, operation, request_id, arg0, address, arg1, data):
        raw = struct.pack(
            "<4sHHIIQII", b"FDBG", version, operation, request_id,
            arg0, address, arg1, 0,
        ) + data
        reply = self.client.query(BRIDGE_OPERATION, raw)
        if len(reply) < HEADER:
            raise ValueError("short debug bridge reply")
        magic, echoed_ver, echoed, echoed_id, status, length, flags, sequence, reserved = \
            struct.unpack_from("<4sHHIIIIII", reply)
        return reply, magic, echoed_ver, echoed, echoed_id, status, length, flags, sequence, reserved

    def _request(self, operation, *, arg0=0, address=0, arg1=0, data=b""):
        if not 0 <= address < 1 << 64 or not 0 <= arg0 < 1 << 32 or not 0 <= arg1 < 1 << 32:
            raise ValueError("debug bridge request fields must be uint64/uint32")
        if not isinstance(data, (bytes, bytearray)):
            raise TypeError("debug bridge payload must be bytes")
        data = bytes(data)
        if len(data) > MAX_REQ_PAYLOAD:
            raise ValueError(f"debug bridge payload exceeds {MAX_REQ_PAYLOAD} bytes")
        if operation == PROBE_WRITE:
            if not data or arg1 != len(data) or len(data) > MAX_PAYLOAD:
                raise ValueError("probe write requires a 1..64 byte payload matching arg1")
        elif operation in (FS_STAT, FS_READ_CHUNK):
            if not data or arg1 != len(data) or len(data) >= FS_MAX_NAME:
                raise ValueError("fs name payload length mismatch")
        elif operation == FS_WRITE_BEGIN:
            if len(data) != 104 or arg1 != 104:
                raise ValueError("fs write begin requires 104-byte descriptor")
        elif operation == FS_WRITE_CHUNK:
            if not data or arg1 != len(data) or len(data) > FS_CHUNK:
                raise ValueError("fs write chunk requires 1..512 byte payload matching arg1")
        elif operation == FS_LIST:
            if arg1 != len(data) or len(data) > 12:
                raise ValueError("fs list directory payload length mismatch")
        elif operation == FS_BACKUPS:
            if arg1 != len(data) or len(data) >= FS_MAX_NAME:
                raise ValueError("fs backups filter payload length mismatch")
        elif operation in (FS_DELETE, FS_ROLLBACK):
            if not data or arg1 != len(data) or len(data) >= FS_MAX_NAME:
                raise ValueError("fs path payload length mismatch")
        elif operation == FS_AUDIT:
            if data or arg1 > FS_CHUNK:
                raise ValueError("fs audit read requires a bounded empty-payload chunk")
        elif data:
            raise ValueError("unexpected payload for debug bridge operation")
        if self.protocol_version == PROTOCOL_VERSION_V1 and operation not in V1_OPERATIONS:
            raise DebugBridgeError(3, operation)
        self.next_request = (self.next_request % 0xFFFFFFFF) + 1
        request_id = self.next_request
        req_version = self.protocol_version
        reply, magic, echoed_ver, echoed, echoed_id, status, length, flags, sequence, reserved = \
            self._exchange(req_version, operation, request_id, arg0, address, arg1, data)
        if (req_version == PROTOCOL_VERSION and not data and operation in V1_OPERATIONS and
                (magic, echoed_ver, echoed, echoed_id, status, length, reserved) ==
                (b"FDBR", PROTOCOL_VERSION_V1, operation, request_id, 4, 0, 0) and
                flags & 1 and len(reply) == HEADER):
            self.protocol_version = PROTOCOL_VERSION_V1
            req_version = PROTOCOL_VERSION_V1
            self.next_request = (self.next_request % 0xFFFFFFFF) + 1
            request_id = self.next_request
            reply, magic, echoed_ver, echoed, echoed_id, status, length, flags, sequence, reserved = \
                self._exchange(req_version, operation, request_id, arg0, address, arg1, data)
        if (magic, echoed_ver, echoed, echoed_id) != (b"FDBR", req_version, operation, request_id):
            raise ValueError("debug bridge reply identity differs")
        if reserved or not flags & 1 or length > MAX_DATA or len(reply) != HEADER + length:
            raise ValueError("debug bridge reply bounds/flag differs")
        if status:
            raise DebugBridgeError(status, operation)
        return reply[HEADER:], sequence

    def status(self):
        data, _ = self._request(STATUS)
        if len(data) != 56:
            raise ValueError("debug bridge status length differs")
        values = struct.unpack("<14I", data)
        if self.protocol_version == PROTOCOL_VERSION_V1:
            if values[0] != PROTOCOL_VERSION_V1 or values[1] != 1 or values[2] != 0:
                raise ValueError("debug bridge endpoint is not read-only protocol v1")
            return {
                "protocol": values[0],
                "read_only": True,
                "write_enabled": False,
                "scope": "read_only_v1",
                "flash_write_enabled": False,
                "nvm_write_enabled": False,
                "firmware_write_enabled": False,
                "arbitrary_memory_write_enabled": False,
                "capabilities": [
                    "registers", "read-memory", "modules", "logs", "menu", "trigger",
                ],
                "enabled": bool(values[3]),
                "attached": bool(values[4]),
                "modules": {"total": values[5], "active": values[6]},
                "logs": {"cached": values[7], "dropped": values[8]},
                "trigger": {
                    "issue_count": values[9],
                    "completed_sequence": values[10],
                    "completed_result": values[11],
                },
                "menu_snapshot_ready": bool(values[12]),
                "preimage_ok": bool(values[13]),
            }
        if values[0] != PROTOCOL_VERSION or values[1] != 0:
            raise ValueError("debug bridge endpoint is not controlled protocol v2")
        return {
            "protocol": values[0],
            "read_only": False,
            "write_enabled": bool(values[2]),
            "scope": "controlled_ram_debug_only",
            "flash_write_enabled": False,
            "nvm_write_enabled": False,
            "firmware_write_enabled": False,
            "arbitrary_memory_write_enabled": False,
            "capabilities": [
                "registers", "read-memory", "modules", "logs", "menu", "trigger",
                "remote-key", "remote-toggle", "remote-test", "debug-config", "debug-probe",
                "card-list", "card-stat", "card-read", "card-write", "card-delete",
                "card-backups", "card-rollback", "card-audit",
            ],
            "enabled": bool(values[3]),
            "attached": bool(values[4]),
            "modules": {"total": values[5], "active": values[6]},
            "logs": {"cached": values[7], "dropped": values[8]},
            "trigger": {
                "issue_count": values[9],
                "completed_sequence": values[10],
                "completed_result": values[11],
            },
            "menu_snapshot_ready": bool(values[12]),
            "preimage_ok": bool(values[13]),
        }

    def registers(self):
        data, _ = self._request(REGISTERS)
        if len(data) != 80:
            raise ValueError("debug bridge register payload length differs")
        values = struct.unpack("<10Q", data)
        return {name: f"0x{value:016x}" for name, value in zip(REGISTER_NAMES, values)}

    def read_memory(self, address, length):
        if type(address) is not int or type(length) is not int:
            raise ValueError("integer address and length required")
        if not 0 <= address < 1 << 64 or length < 1 or length > MAX_CLI_READ or address + length > 1 << 64:
            raise ValueError(f"read requires a bounded range of 1..{MAX_CLI_READ} bytes")
        output = bytearray()
        for offset in range(0, length, 512):
            count = min(512, length - offset)
            data, _ = self._request(
                READ_MEMORY, address=address + offset, arg1=count)
            if len(data) != count:
                raise ValueError("debug bridge short memory read")
            output.extend(data)
        return bytes(output)

    def modules(self, page_size=8):
        if not 1 <= page_size <= 8:
            raise ValueError("module page size must be 1..8")
        cursor = 0
        entries = []
        total = None
        while True:
            data, _ = self._request(MODULES, arg0=cursor, arg1=page_size)
            if len(data) < 8:
                raise ValueError("short module page")
            page_total, count = struct.unpack_from("<II", data, 0)
            if total is None:
                total = page_total
            if total != page_total or count > page_size or len(data) != 8 + count * 64:
                raise ValueError("module page geometry differs")
            for index in range(count):
                record = data[8 + index * 64:8 + (index + 1) * 64]
                name = record[:16].split(b"\0", 1)[0].decode("ascii", "replace")
                digest = record[16:48].hex()
                phase, entered, ui_puts, size = struct.unpack_from("<4I", record, 48)
                entries.append({
                    "index": cursor + index,
                    "file": name,
                    "sha256": digest,
                    "phase": phase,
                    "phase_name": PHASE_NAMES[phase] if phase < len(PHASE_NAMES) else "unknown",
                    "entered": bool(entered),
                    "ui_puts": ui_puts,
                    "bytes": size,
                })
            cursor += count
            if not count or cursor >= total:
                break
        return {"total": total or 0, "modules": entries}

    def logs(self, after=0, count=8, all_records=False):
        if type(after) is not int or not 0 <= after < 1 << 64:
            raise ValueError("log cursor must be uint64")
        if type(count) is not int or not 1 <= count <= 8:
            raise ValueError("log page count must be 1..8")
        remaining = 0 if all_records else count
        records = []
        last = after
        dropped = 0
        while True:
            limit = 8 if all_records else min(8, remaining - len(records))
            if limit <= 0:
                break
            data, _ = self._request(LOGS, address=last, arg1=limit)
            if len(data) < 16:
                raise ValueError("short log page")
            page_last, dropped, page_count = struct.unpack_from("<QII", data, 0)
            if page_count > limit or len(data) != 16 + page_count * 64:
                raise ValueError("log page geometry differs")
            if page_count and page_last <= last:
                raise ValueError("log cursor did not advance")
            for index in range(page_count):
                record = data[16 + index * 64:16 + (index + 1) * 64]
                sequence, time_ms, level, text_bytes = struct.unpack_from("<4I", record, 0)
                if text_bytes >= 48 or sequence <= last:
                    raise ValueError("log record bounds/order differs")
                records.append({
                    "sequence": sequence,
                    "time_ms": time_ms,
                    "level": level,
                    "text": record[16:16 + text_bytes].decode("utf-8", "replace"),
                })
            if page_count:
                last = page_last
            else:
                break
        return {"after": after, "last_sequence": last, "dropped": dropped, "records": records}

    def menu(self):
        data, _ = self._request(MENU)
        if len(data) != 32:
            raise ValueError("debug bridge menu payload length differs")
        installed, rows, catalog, reserved, page, descriptor = struct.unpack("<IIIIQQ", data)
        if reserved:
            raise ValueError("debug bridge menu reserved field differs")
        return {
            "installed": bool(installed),
            "rows": rows,
            "catalog_state": catalog,
            "page_identity": f"0x{page:016x}",
            "descriptor": f"0x{descriptor:016x}",
        }

    def trigger(self, action, wait=True, timeout=5.0):
        if action not in TRIGGER_ACTIONS:
            raise ValueError("action must be selftest or ui-refresh")
        code = TRIGGER_ACTIONS[action]
        data, _ = self._request(TRIGGER, arg0=code)
        if len(data) != 8:
            raise ValueError("debug bridge trigger payload length differs")
        sequence, echoed = struct.unpack("<II", data)
        if not sequence or echoed != code:
            raise ValueError("debug bridge trigger identity differs")
        result = {"sequence": sequence, "action": action, "completed": False, "result": None}
        if not wait:
            return result
        deadline = time.monotonic() + timeout
        while True:
            state = self.status()
            trigger_state = state["trigger"]
            if trigger_state["completed_sequence"] >= sequence:
                result["completed"] = True
                result["result"] = trigger_state["completed_result"]
                return result
            if time.monotonic() >= deadline:
                raise TimeoutError(f"trigger {sequence} not acknowledged; issue state remains queryable")
            time.sleep(0.02)

    def resolve_module(self, target):
        text = str(target).strip()
        if not text:
            raise ValueError("module target is required")
        listing = self.modules()
        matches = [
            entry for entry in listing["modules"]
            if entry["file"].lower() in (text.lower(), f"{text.lower()}.wlm")
        ]
        if not matches:
            raise ValueError(f"module {text!r} is not loaded")
        if len(matches) != 1:
            raise ValueError(f"module {text!r} is ambiguous")
        return matches[0]

    def key(self, code):
        name = str(code).lower()
        if name not in KEY_CODES:
            raise ValueError("key code must be one of up/down/left/right/ok/menu/back")
        data, _ = self._request(REMOTE_KEY, arg0=KEY_CODES[name])
        if len(data) != 16:
            raise ValueError("remote key payload length differs")
        echoed, mask, injected, reserved = struct.unpack("<4I", data)
        if echoed != KEY_CODES[name] or mask != KEY_MASKS[name] or injected != 1 or reserved:
            raise ValueError("remote key acknowledgement differs")
        return {
            "code": name,
            "key_id": echoed,
            "mask": f"0x{mask:08x}",
            "injected": True,
        }

    def toggle(self, module, state):
        if state not in ("on", "off", True, False):
            raise ValueError("state must be on or off")
        enabled = 1 if state in ("on", True) else 0
        entry = self.resolve_module(module)
        data, _ = self._request(REMOTE_TOGGLE, arg0=entry["index"], arg1=enabled)
        if len(data) != 24:
            raise ValueError("remote toggle payload length differs")
        index, readback, applied, phase, entered, reserved = struct.unpack("<6I", data)
        if index != entry["index"] or readback != enabled or applied != 1 or reserved:
            raise ValueError("remote toggle readback differs")
        return {
            "module": entry["file"],
            "index": index,
            "enabled": bool(readback),
            "applied": True,
            "phase": phase,
            "phase_name": PHASE_NAMES[phase] if phase < len(PHASE_NAMES) else "unknown",
            "entered": bool(entered),
        }

    def run_test(self, target="all"):
        listing = self.modules()
        if str(target).lower() == "all":
            selected = TEST_ALL
            expected = [entry["index"] for entry in listing["modules"]]
        else:
            entry = self.resolve_module(target)
            selected = entry["index"]
            expected = [selected]
        data, _ = self._request(REMOTE_TEST, arg0=selected)
        if len(data) < 16:
            raise ValueError("short remote-test header")
        total, passed, failed, kind = struct.unpack_from("<4I", data, 0)
        if kind != 1 or total != len(expected) or total > TEST_PAGE or \
                len(data) != 16 + total * 24 or passed + failed != total:
            raise ValueError("remote-test geometry differs")
        by_index = {entry["index"]: entry["file"] for entry in listing["modules"]}
        checks = []
        for at in range(total):
            record = data[16 + at * 24:16 + (at + 1) * 24]
            index, result, phase, entered, runtime_enabled, reserved = struct.unpack("<6I", record)
            if index != expected[at] or reserved:
                raise ValueError("remote-test record identity differs")
            checks.append({
                "index": index,
                "module": by_index.get(index, "unknown"),
                "pass": result == 0,
                "result": result,
                "result_name": STATUS_NAMES.get(result, f"unknown_{result}"),
                "phase": phase,
                "phase_name": PHASE_NAMES[phase] if phase < len(PHASE_NAMES) else "unknown",
                "entered": bool(entered),
                "runtime_enabled": bool(runtime_enabled),
            })
        return {
            "target": "all" if selected == TEST_ALL else str(target),
            "kind": "module_health_smoke",
            "total": total,
            "passed": passed,
            "failed": failed,
            "all_passed": failed == 0,
            "checks": checks,
        }

    def _config(self, operation, key, value=0):
        if type(key) is not int or not 0 <= key < CONFIG_SLOTS:
            raise ValueError(f"config key must be 0..{CONFIG_SLOTS - 1}")
        if not 0 <= value < 1 << 32:
            raise ValueError("config value must be uint32")
        data, _ = self._request(operation, arg0=key, arg1=value)
        if len(data) != 16:
            raise ValueError("debug config payload length differs")
        echoed, readback, flags, reserved = struct.unpack("<4I", data)
        if echoed != key or flags != 3 or reserved:
            raise ValueError("debug config identity/readback differs")
        return {"key": echoed, "value": readback, "writable": True, "volatile": True}

    def config_get(self, key):
        return self._config(CONFIG_GET, key)

    def config_set(self, key, value):
        return self._config(CONFIG_SET, key, value)

    def probe_read(self, offset, length):
        if type(offset) is not int or type(length) is not int or \
                offset < 0 or length < 0 or offset + length > PROBE_BYTES:
            raise ValueError(f"probe range must be within 0..{PROBE_BYTES}")
        output = bytearray()
        for at in range(offset, offset + length, MAX_PAYLOAD):
            count = min(MAX_PAYLOAD, offset + length - at)
            data, _ = self._request(PROBE_READ, arg0=at, arg1=count)
            if len(data) != count:
                raise ValueError("debug probe short read")
            output.extend(data)
        return bytes(output)

    def gate_get(self, feature_id=GATE_MASTER):
        if type(feature_id) is not int or (feature_id != GATE_MASTER and
                                           not 1 <= feature_id <= 26):
            raise ValueError("gate feature_id must be 1..26 or master (0xffffffff)")
        data, _ = self._request(GATE_GET, arg0=feature_id)
        if len(data) != 24:
            raise ValueError("debug gate reply length differs")
        fid, master_on, armed, visible, persisted, reserved = struct.unpack("<6I", data)
        if reserved:
            raise ValueError("debug gate reply reserved non-zero")
        return {
            "feature_id": fid,
            "master_on": bool(master_on),
            "armed": armed if fid == GATE_MASTER else bool(armed),
            "visible": visible if fid == GATE_MASTER else bool(visible),
            "persisted": persisted if fid == GATE_MASTER else bool(persisted),
        }

    def gate_set(self, feature_id, enabled, persist=False):
        if type(feature_id) is not int or (feature_id != GATE_MASTER and
                                           not 1 <= feature_id <= 23):
            raise ValueError("host gate_set is limited to feature_id 1..23 or master")
        flags = (GATE_FLAG_ENABLE if enabled else 0) | (GATE_FLAG_PERSIST if persist else 0)
        data, _ = self._request(GATE_SET, arg0=feature_id, arg1=flags)
        if len(data) != 24:
            raise ValueError("debug gate reply length differs")
        fid, master_on, armed, visible, persisted, reserved = struct.unpack("<6I", data)
        if reserved:
            raise ValueError("debug gate reply reserved non-zero")
        return {
            "feature_id": fid,
            "master_on": bool(master_on),
            "armed": armed if fid == GATE_MASTER else bool(armed),
            "visible": visible if fid == GATE_MASTER else bool(visible),
            "persisted": bool(persisted) if fid != GATE_MASTER else persisted,
        }

    def diag_dump(self):
        data, _ = self._request(DIAG_DUMP)
        if len(data) != 16:
            raise ValueError("debug diag dump reply length differs")
        total, crc, dumped, reserved = struct.unpack("<4I", data)
        if reserved:
            raise ValueError("debug diag dump reserved non-zero")
        return {"total_bytes": total, "crc32": f"0x{crc:08x}", "dumped": bool(dumped)}

    def diag_read(self, dump=False, max_bytes=65536):
        dump_info = self.diag_dump() if dump else None
        out = bytearray()
        offset = 0
        total = None
        crc = 0
        while offset < max_bytes:
            want = min(FS_CHUNK, max_bytes - offset)
            data, _ = self._request(DIAG_READ, arg0=offset, arg1=want)
            if len(data) < 16:
                raise ValueError("short diag read reply")
            r_off, r_len, r_total, r_crc = struct.unpack_from("<4I", data)
            chunk = data[16:]
            if r_off != offset or r_len != len(chunk):
                raise ValueError("diag read chunk bounds differ")
            total = r_total
            crc = r_crc
            out.extend(chunk)
            offset += r_len
            if r_len == 0 or offset >= r_total:
                break
        return {
            "dumped": dump_info,
            "total_bytes": total if total is not None else len(out),
            "bytes": len(out),
            "crc32": f"0x{crc:08x}",
            "sha256": hashlib.sha256(out).hexdigest(),
            "text": out.decode("utf-8", errors="replace"),
        }

    def flag_clear(self, backup=False):
        flags = FLAG_CLEAR_BACKUP if backup else 0
        data, _ = self._request(FLAG_CLEAR, arg0=flags)
        if len(data) != 16:
            raise ValueError("debug flag clear reply length differs")
        existed, backed_up, cleared, reserved = struct.unpack("<4I", data)
        if reserved:
            raise ValueError("debug flag clear reserved non-zero")
        return {"existed": bool(existed), "backed_up": bool(backed_up), "cleared": bool(cleared)}

    def card_stat(self, name):
        raw_name = validate_card_read_path(name)
        data, _ = self._request(FS_STAT, arg1=len(raw_name), data=raw_name)
        if len(data) != 56:
            raise ValueError("debug fs stat reply length differs")
        size, exists, flags, crc, reserved = struct.unpack_from("<QIIII", data)
        sha = data[24:56].hex()
        if reserved:
            raise ValueError("debug fs stat reserved non-zero")
        return {
            "name": name,
            "path": f"A:\\FENESTRA\\{name}",
            "exists": bool(exists),
            "size": size,
            "flags": flags,
            "crc32": f"0x{crc:08x}",
            "sha256": sha,
        }

    def card_read_range(self, name, offset=0, max_bytes=FS_MAX_FILE_BYTES):
        raw_name = validate_card_read_path(name)
        if type(offset) is not int or offset < 0 or offset > FS_MAX_FILE_BYTES:
            raise ValueError("card read offset out of bounds")
        if max_bytes < 0 or max_bytes > FS_MAX_FILE_BYTES:
            raise ValueError("card read max_bytes out of bounds")
        out = bytearray()
        end = offset + max_bytes
        total = None
        while offset < end:
            want = min(FS_CHUNK, end - offset)
            data, _ = self._request(
                FS_READ_CHUNK, arg0=want, address=offset, arg1=len(raw_name), data=raw_name)
            if len(data) < 16:
                raise ValueError("short fs read chunk reply")
            r_off, r_len, r_total, r_crc = struct.unpack_from("<4I", data)
            chunk = data[16:]
            if r_off != (offset & 0xFFFFFFFF) or r_len != len(chunk):
                raise ValueError("fs read chunk bounds differ")
            if (zlib.crc32(chunk) & 0xFFFFFFFF) != r_crc:
                raise ValueError("fs read chunk crc32 mismatch")
            total = r_total
            out.extend(chunk)
            offset += r_len
            if r_len == 0 or offset >= r_total:
                break
        return bytes(out), total if total is not None else len(out)

    def card_read(self, name, max_bytes=FS_MAX_FILE_BYTES):
        return self.card_read_range(name, 0, max_bytes)

    def card_list(self, dir_name=""):
        if dir_name:
            if "/" in dir_name or "\\" in dir_name or dir_name.upper() not in (
                    *CARD_ALLOWED_DIRS, "BACKUP"):
                raise ValueError(f"invalid card directory: {dir_name!r}")
        raw_dir = dir_name.encode("ascii")
        cursor = 0
        entries = []
        total = None
        while True:
            data, _ = self._request(FS_LIST, arg0=cursor, arg1=len(raw_dir), data=raw_dir)
            if len(data) < 8:
                raise ValueError("short fs list page")
            page_total, count = struct.unpack_from("<II", data, 0)
            if total is None:
                total = page_total
            if (page_total != total or count > FS_LIST_PAGE or
                    len(data) != 8 + count * 64):
                raise ValueError("fs list page geometry differs")
            for index in range(count):
                record = data[8 + index * 64:8 + (index + 1) * 64]
                name = record[:48].split(b"\0", 1)[0].decode("ascii", "replace")
                size, flags, reserved = struct.unpack_from("<QII", record, 48)
                if reserved:
                    raise ValueError("fs list record reserved non-zero")
                entries.append({
                    "name": name,
                    "size": size,
                    "is_dir": bool(flags & 1),
                    "is_backup": bool(flags & 2),
                })
            cursor += count
            if not count or cursor >= total:
                break
        return {"dir": dir_name, "total": total or 0, "entries": entries}

    def card_backups(self, name=None):
        raw_filter = validate_card_name(name) if name else b""
        cursor = 0
        entries = []
        total = None
        while True:
            data, _ = self._request(FS_BACKUPS, arg0=cursor, arg1=len(raw_filter), data=raw_filter)
            if len(data) < 8:
                raise ValueError("short fs backups page")
            page_total, count = struct.unpack_from("<II", data, 0)
            if total is None:
                total = page_total
            if page_total != total or count > FS_LIST_PAGE or len(data) != 8 + count * 64:
                raise ValueError("fs backups page geometry differs")
            for index in range(count):
                record = data[8 + index * 64:8 + (index + 1) * 64]
                target = record[:48].split(b"\0", 1)[0].decode("ascii", "replace")
                sequence, flags = struct.unpack_from("<II", record, 48)
                size = struct.unpack_from("<Q", record, 56)[0]
                entries.append({
                    "target": target,
                    "sequence": sequence,
                    "flags": flags,
                    "size": size,
                })
            cursor += count
            if not count or cursor >= total:
                break
        return {"filter": name or "", "total": total or 0, "backups": entries}

    def card_delete(self, name):
        raw_name = validate_card_name(name)
        data, _ = self._request(FS_DELETE, arg1=len(raw_name), data=raw_name)
        if len(data) != 16:
            raise ValueError("debug fs delete reply length differs")
        existed, backed_up, removed, reserved = struct.unpack("<4I", data)
        if reserved:
            raise ValueError("debug fs delete reserved non-zero")
        return {
            "name": name,
            "existed": bool(existed),
            "backed_up": bool(backed_up),
            "removed": bool(removed),
        }

    def card_rollback(self, name):
        raw_name = validate_card_name(name)
        data, _ = self._request(FS_ROLLBACK, arg1=len(raw_name), data=raw_name)
        if len(data) != 56:
            raise ValueError("debug fs rollback reply length differs")
        size, exists, flags, crc, reserved = struct.unpack_from("<QIIII", data)
        if reserved:
            raise ValueError("debug fs rollback reserved non-zero")
        return {
            "name": name,
            "exists": bool(exists),
            "size": size,
            "flags": flags,
            "crc32": f"0x{crc:08x}",
            "sha256": data[24:56].hex(),
        }

    def card_audit(self, max_bytes=65536):
        if max_bytes < 0 or max_bytes > FS_MAX_FILE_BYTES:
            raise ValueError("audit read bounds differ")
        out = bytearray()
        offset = 0
        total = None
        while offset < max_bytes:
            want = min(FS_CHUNK, max_bytes - offset)
            data, _ = self._request(FS_AUDIT, address=offset, arg1=want)
            if len(data) < 16:
                raise ValueError("short fs audit reply")
            r_off, r_len, r_total, r_crc = struct.unpack_from("<4I", data)
            chunk = data[16:]
            if r_off != (offset & 0xFFFFFFFF) or r_len != len(chunk):
                raise ValueError("fs audit chunk bounds differ")
            if (zlib.crc32(chunk) & 0xFFFFFFFF) != r_crc:
                raise ValueError("fs audit chunk crc32 mismatch")
            total = r_total
            out.extend(chunk)
            offset += r_len
            if r_len == 0 or offset >= r_total:
                break
        return {
            "total_bytes": total if total is not None else len(out),
            "bytes": len(out),
            "sha256": hashlib.sha256(out).hexdigest(),
            "text": out.decode("utf-8", errors="replace"),
        }

    def card_abort(self, session_id):
        data, _ = self._request(FS_WRITE_ABORT, arg0=session_id)
        if len(data) != 16:
            raise ValueError("debug fs abort reply length differs")
        sid, max_chunk, active, cleaned = struct.unpack("<4I", data)
        if sid != session_id or max_chunk or active or cleaned != 1:
            raise ValueError("debug fs abort readback differs")
        return {"session_id": sid, "active": bool(active), "cleaned": bool(cleaned)}

    def card_write(self, name, payload, *, check_mode=FS_CHECK_CRC32 | FS_CHECK_SHA256,
                   retries=0):
        raw_name = validate_card_name(name)
        payload = bytes(payload)
        if len(payload) > FS_MAX_FILE_BYTES:
            raise ValueError("card write payload exceeds 16 MiB limit")
        if type(check_mode) is not int or not check_mode & FS_CHECK_SHA256 or \
                check_mode & ~(FS_CHECK_CRC32 | FS_CHECK_SHA256):
            raise ValueError("card write requires SHA-256 and no unknown check modes")
        if type(retries) is not int or not 0 <= retries <= 10:
            raise ValueError("card write retries must be 0..10")
        expected_crc = zlib.crc32(payload) & 0xFFFFFFFF
        expected_sha = hashlib.sha256(payload).digest()
        desc = struct.pack(
            "<QIIII32s48s",
            len(payload), expected_crc, check_mode, len(raw_name), 0,
            expected_sha, raw_name.ljust(FS_MAX_NAME, b"\0"),
        )
        last_error = None
        for attempt in range(retries + 1):
            sid = None
            try:
                data, _ = self._request(FS_WRITE_BEGIN, arg1=len(desc), data=desc)
                if len(data) != 16:
                    raise ValueError("debug fs begin reply length differs")
                sid, max_chunk, active, _ = struct.unpack("<4I", data)
                if not sid or active != 1 or max_chunk == 0 or max_chunk > FS_CHUNK:
                    raise ValueError("invalid fs write session")
                offset = 0
                while offset < len(payload):
                    chunk = payload[offset:offset + max_chunk]
                    resp, _ = self._request(
                        FS_WRITE_CHUNK, arg0=sid, address=offset, arg1=len(chunk),
                        data=chunk)
                    if len(resp) != 16:
                        raise ValueError("debug fs chunk reply length differs")
                    r_sid, received_lo, received_hi, progress_crc = struct.unpack("<4I", resp)
                    new_offset = offset + len(chunk)
                    if r_sid != sid or received_hi or received_lo != new_offset or \
                            progress_crc != (zlib.crc32(payload[:new_offset]) & 0xFFFFFFFF):
                        raise ValueError("debug fs chunk progress differs")
                    offset += len(chunk)
                commit, _ = self._request(FS_WRITE_COMMIT, arg0=sid)
                if len(commit) != 56:
                    raise ValueError("debug fs commit reply length differs")
                size, exists, flags, crc, reserved = struct.unpack_from("<QIIII", commit)
                if size != len(payload) or exists != 1 or flags or reserved or \
                        crc != expected_crc or commit[24:56] != expected_sha:
                    try:
                        self.card_rollback(name)
                    except Exception:
                        pass
                    raise ValueError("debug fs commit readback differs")
                return {
                    "name": name,
                    "path": f"A:\\FENESTRA\\{name}",
                    "session_id": sid,
                    "exists": bool(exists),
                    "size": size,
                    "crc32": f"0x{crc:08x}",
                    "sha256": commit[24:56].hex(),
                    "attempts": attempt + 1,
                    "retried": attempt > 0,
                }
            except OSError:
                raise
            except Exception as error:
                last_error = error
                if sid is not None:
                    try:
                        self.card_abort(sid)
                    except Exception:
                        pass
                if attempt >= retries:
                    raise
        raise last_error

    def _card_snapshot(self, names, baseline=None):
        snapshot = {} if baseline is None else baseline
        for name in names:
            validate_card_name(name)
            if name in snapshot:
                continue
            prior = self.card_stat(name)
            payload = None
            if prior["exists"]:
                payload, total = self.card_read(name)
                if total != prior["size"] or len(payload) != prior["size"] or \
                        hashlib.sha256(payload).hexdigest() != prior["sha256"]:
                    raise ValueError(f"existing card file backup readback differs: {name}")
            snapshot[name] = {
                "exists": bool(prior["exists"]),
                "size": prior["size"],
                "sha256": prior["sha256"],
                "payload": payload,
            }
        return snapshot

    def _card_restore_one(self, name, snapshot, *, retries=0):
        rollback = {
            "attempted": False,
            "restored": False,
            "previous_existed": bool(snapshot["exists"]),
        }
        try:
            current = self.card_stat(name)
        except OSError:
            raise
        except Exception:
            current = None
        try:
            if snapshot["exists"]:
                unchanged = (
                    current is not None and current["exists"] and
                    current["size"] == snapshot["size"] and
                    current["sha256"] == snapshot["sha256"]
                )
                if unchanged:
                    rollback["restored"] = True
                else:
                    rollback["attempted"] = True
                    self.card_write(name, snapshot["payload"], retries=retries)
                    restored = self.card_stat(name)
                    data, total = self.card_read(name)
                    if restored["exists"] and restored["size"] == snapshot["size"] and \
                            restored["sha256"] == snapshot["sha256"] and \
                            total == snapshot["size"] and data == snapshot["payload"]:
                        rollback["restored"] = True
                    else:
                        rollback["error"] = "rollback readback differs"
            elif current is not None and not current["exists"]:
                rollback["restored"] = True
            else:
                rollback["attempted"] = True
                self.card_delete(name)
                after = self.card_stat(name)
                if not after["exists"]:
                    rollback["restored"] = True
                else:
                    rollback["error"] = "rollback delete readback differs"
        except OSError:
            raise
        except Exception as error:
            rollback["error"] = f"{type(error).__name__}: {error}"
        return rollback

    def card_deploy(self, name, payload, *, backup_flag=False, retries=0, baseline=None):
        """Upload one file, read it back, clear the residual flag, and dump DIAG.TXT."""
        validate_card_name(name)
        if type(retries) is not int or not 0 <= retries <= 10:
            raise ValueError("card deploy retries must be 0..10")
        payload = bytes(payload)
        if len(payload) > FS_MAX_FILE_BYTES:
            raise ValueError("card write payload exceeds 16 MiB limit")
        expected_crc = f"0x{(zlib.crc32(payload) & 0xFFFFFFFF):08x}"
        expected_sha = hashlib.sha256(payload).hexdigest()
        report = {
            "deploy": "z63-c201-card-deploy/v1",
            "ok": False,
            "name": name,
            "path": f"A:\\FENESTRA\\{name}",
            "steps": [],
            "rollback": {
                "attempted": False,
                "restored": False,
                "previous_existed": False,
            },
        }

        snapshot = self._card_snapshot([name], baseline)[name]
        if snapshot["exists"]:
            report["previous"] = {
                "size": snapshot["size"],
                "sha256": snapshot["sha256"],
            }
        report["rollback"]["previous_existed"] = bool(snapshot["exists"])

        def record(step_name, action):
            try:
                detail = action()
            except Exception as error:
                report["steps"].append({
                    "name": step_name,
                    "passed": False,
                    "error": {"type": type(error).__name__, "message": str(error)},
                })
                raise
            report["steps"].append({"name": step_name, "passed": True, "detail": detail})
            return detail

        def readback():
            stat = self.card_stat(name)
            data, total = self.card_read(name)
            if not stat["exists"] or stat["size"] != len(payload) or \
                    stat["crc32"] != expected_crc or stat["sha256"] != expected_sha or \
                    total != len(payload) or data != payload:
                raise ValueError("card readback content or digest differs")
            return {
                "name": name,
                "path": report["path"],
                "size": len(data),
                "crc32": expected_crc,
                "sha256": expected_sha,
                "verified": True,
            }

        try:
            record("upload", lambda: self.card_write(name, payload, retries=retries))
            record("readback", readback)
            record("flag-clear", lambda: self.flag_clear(backup=backup_flag))
            record("diag-read", lambda: self.diag_read(dump=True))
            report["ok"] = True
            return report
        except OSError:
            raise
        except Exception as error:
            report["error"] = {"type": type(error).__name__, "message": str(error)}
            report["rollback"] = self._card_restore_one(
                name, snapshot, retries=retries)
            return report

    def card_deploy_batch(self, pairs, *, backup_flag=False, retries=0, baseline=None):
        """Snapshot WLM/JSN pairs, upload with readback, then roll back as a group."""
        if not pairs:
            raise ValueError("batch deploy requires at least one WLM/JSN pair")
        if type(retries) is not int or not 0 <= retries <= 10:
            raise ValueError("batch deploy retries must be 0..10")
        uploads = []
        pair_report = []
        seen = set()
        for pair in pairs:
            wlm_name = pair["wlm_name"]
            jsn_name = pair["jsn_name"]
            wlm = bytes(pair["wlm"])
            jsn = bytes(pair["jsn"])
            folded = {wlm_name.casefold(), jsn_name.casefold()}
            if len(folded) != 2 or seen & folded:
                raise ValueError("duplicate card filename in batch deploy")
            seen.update(folded)
            validate_card_name(wlm_name)
            validate_card_name(jsn_name)
            if len(wlm) > FS_MAX_FILE_BYTES or len(jsn) > FS_MAX_FILE_BYTES:
                raise ValueError("card write payload exceeds 16 MiB limit")
            uploads.extend(((wlm_name, wlm, "wlm"), (jsn_name, jsn, "jsn")))
            pair_report.append({
                "package_id": pair["package_id"],
                "wlm": wlm_name,
                "jsn": jsn_name,
                "wlm_sha256": pair["wlm_sha256"],
                "jsn_sha256": pair["jsn_sha256"],
            })

        report = {
            "deploy": "z63-c201-card-deploy-batch/v1",
            "ok": False,
            "pairs": pair_report,
            "steps": [],
            "rollback": {
                "attempted": False,
                "restored": False,
                "all_restored": False,
                "items": {},
            },
        }

        def record(step_name, action):
            try:
                detail = action()
            except Exception as error:
                report["steps"].append({
                    "name": step_name,
                    "passed": False,
                    "error": {"type": type(error).__name__, "message": str(error)},
                })
                raise
            report["steps"].append({"name": step_name, "passed": True, "detail": detail})
            return detail

        try:
            snapshots = self._card_snapshot(
                [name for name, _, _ in uploads], baseline)
        except OSError:
            raise
        except Exception as error:
            report["error"] = {"type": type(error).__name__, "message": str(error)}
            report["steps"].append({
                "name": "preflight",
                "passed": False,
                "error": {"type": type(error).__name__, "message": str(error)},
            })
            return report

        report["rollback"]["previous_existed"] = sorted(
            name for name in snapshots if snapshots[name]["exists"])

        def upload_one(name, payload, kind, expected_sha, expected_crc):
            result = self.card_write(name, payload, retries=retries)
            stat = self.card_stat(name)
            data, total = self.card_read(name)
            if not stat["exists"] or stat["size"] != len(payload) or \
                    stat["crc32"] != expected_crc or stat["sha256"] != expected_sha or \
                    total != len(payload) or data != payload:
                raise ValueError(f"card readback differs: {name}")
            result["kind"] = kind
            result["verified"] = True
            result["readback_sha256"] = expected_sha
            return result

        try:
            for name, payload, kind in uploads:
                expected_sha = hashlib.sha256(payload).hexdigest()
                expected_crc = f"0x{(zlib.crc32(payload) & 0xFFFFFFFF):08x}"
                record(
                    f"upload-readback:{name}",
                    lambda name=name, payload=payload, kind=kind, \
                        expected_sha=expected_sha, expected_crc=expected_crc:
                    upload_one(name, payload, kind, expected_sha, expected_crc),
                )
            record("flag-clear", lambda: self.flag_clear(backup=backup_flag))
            record("diag-read", lambda: self.diag_read(dump=True))
            report["ok"] = True
            return report
        except OSError:
            raise
        except Exception as error:
            report["error"] = {"type": type(error).__name__, "message": str(error)}
            rollback = report["rollback"]
            for name in reversed([name for name, _, _ in uploads]):
                item = self._card_restore_one(name, snapshots[name], retries=retries)
                rollback["items"][name] = item
                if item["attempted"]:
                    rollback["attempted"] = True
            rollback["all_restored"] = all(
                item["restored"] for item in rollback["items"].values())
            rollback["restored"] = rollback["all_restored"]
            return report

    def ui_key(self, code):
        return self.key(code)

    def ui_tap(self, norm_x, norm_y, action="tap"):
        if not (0 <= norm_x <= UI_NORM_MAX and 0 <= norm_y <= UI_NORM_MAX):
            raise ValueError(f"normalized coordinates must be 0..{UI_NORM_MAX}")
        if action not in UI_ACTIONS:
            raise ValueError(f"unknown ui tap action: {action!r}")
        packed = (norm_y << 16) | norm_x
        data, _ = self._request(UI_TAP, arg0=packed, arg1=UI_ACTIONS[action])
        if len(data) != 20:
            raise ValueError("debug ui tap reply length differs")
        rx, ry, act, injected, preimage_ok = struct.unpack("<5I", data)
        return {
            "norm_x": rx, "norm_y": ry, "action": action,
            "injected": bool(injected), "preimage_ok": bool(preimage_ok),
        }

    def ui_goto(self, page):
        page_id = parse_ui_page(page) if isinstance(page, str) else int(page)
        if page_id <= 0 or page_id > 0xFFFFFFFF:
            raise ValueError("ui page id must be positive uint32")
        data, _ = self._request(UI_GOTO, arg0=page_id)
        if len(data) != 16:
            raise ValueError("debug ui goto reply length differs")
        pid, accepted, preimage_ok, reserved = struct.unpack("<4I", data)
        if reserved:
            raise ValueError("debug ui goto reserved non-zero")
        return {
            "page_id": pid, "page_hex": f"0x{pid:x}",
            "accepted": bool(accepted), "preimage_ok": bool(preimage_ok),
        }

    def ui_state(self):
        data, _ = self._request(UI_STATE)
        if len(data) != 32:
            raise ValueError("debug ui state reply length differs")
        page_id, selected_row, rows, master_on, armed_mask, flags, preimage_ok, reserved = \
            struct.unpack("<8I", data)
        if reserved:
            raise ValueError("debug ui state reserved non-zero")
        return {
            "page_id": page_id,
            "page_hex": f"0x{page_id:x}",
            "selected_row": selected_row,
            "rows": rows,
            "master_on": bool(master_on),
            "armed_mask": f"0x{armed_mask:08x}",
            "menu_installed": bool(flags & 1),
            "ui_tap_confirmed": bool(flags & 2),
            "ui_goto_confirmed": bool(flags & 4),
            "ui_key_confirmed": bool(flags & 8),
            "preimage_ok": bool(preimage_ok),
        }

    def probe_write(self, offset, data):
        data = bytes(data)
        if type(offset) is not int or offset < 0 or not data or offset + len(data) > PROBE_BYTES:
            raise ValueError(f"probe write must be non-empty within 0..{PROBE_BYTES}")
        for at in range(0, len(data), MAX_PAYLOAD):
            chunk = data[at:at + MAX_PAYLOAD]
            echoed, written = struct.unpack(
                "<II", self._request(
                    PROBE_WRITE, arg0=offset + at, arg1=len(chunk), data=chunk)[0])
            if echoed != offset + at or written != len(chunk):
                raise ValueError("debug probe write acknowledgement differs")
        return {
            "offset": offset,
            "bytes": len(data),
            "sha256": hashlib.sha256(data).hexdigest(),
        }


def _open_transport(args):
    from ptp_transport import open_transport
    return open_transport(
        serial=args.serial,
        device_index=args.device_index,
        detach_kernel_driver=args.detach_kernel_driver,
    )


def _print_upload_error(args, error, reconnects_used):
    summary = {
        "command": args.command,
        "ok": False,
        "read_only": False,
        "protocol": None,
        "command_is_read_only": False,
        "flash_write": False,
        "nvm_write": False,
        "firmware_write": False,
        "arbitrary_memory_write": False,
        "transport_reconnects": reconnects_used,
        "error": {"type": type(error).__name__, "message": str(error)},
    }
    print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 2


def _run_upload_command(args):
    try:
        payload = None
        batch_items = None
        if args.command in ("card-put", "deploy"):
            validate_card_name(args.name)
            payload = args.input_path.read_bytes()
            if len(payload) > FS_MAX_FILE_BYTES:
                raise ValueError("card write payload exceeds 16 MiB limit")
        else:
            batch_items = []
            seen_names = set()
            for wlm_path, jsn_path in args.pair:
                item = load_wlm_jsn_pair(wlm_path, jsn_path)
                folded = {item["wlm_name"].casefold(), item["jsn_name"].casefold()}
                if len(folded) != 2 or seen_names & folded:
                    raise ValueError("duplicate card filename in batch deploy")
                seen_names.update(folded)
                batch_items.append(item)
    except Exception as error:
        return _print_upload_error(args, error, 0)

    baseline = {}
    reconnects_used = 0
    for attempt in range(args.reconnects + 1):
        try:
            with _open_transport(args) as transport:
                client = Client(transport, timeout=min(30.0, max(3.0, args.timeout)))
                bridge = DebugBridgeClient(client)
                hello = bridge.hello()
                if args.command == "card-put":
                    result = bridge.card_write(
                        args.name, payload, retries=args.retries)
                elif args.command == "deploy":
                    result = bridge.card_deploy(
                        args.name, payload, backup_flag=args.backup,
                        retries=args.retries, baseline=baseline)
                else:
                    result = bridge.card_deploy_batch(
                        batch_items, backup_flag=args.backup,
                        retries=args.retries, baseline=baseline)
                summary = {
                    "command": args.command,
                    "ok": (bool(result.get("ok", True))
                           if args.command in ("deploy", "deploy-batch") else True),
                    "read_only": bridge.protocol_version == PROTOCOL_VERSION_V1,
                    "protocol": bridge.protocol_version,
                    "command_is_read_only": False,
                    "flash_write": False,
                    "nvm_write": False,
                    "firmware_write": False,
                    "arbitrary_memory_write": False,
                    "firmware": hello.get("firmware"),
                    "payload_limit": hello.get("payload_limit"),
                    "transport_reconnects": reconnects_used,
                    "result": result,
                }
                if hello.get("model"):
                    summary["model"] = hello["model"]
                print(json.dumps(summary, indent=2, ensure_ascii=False))
                if args.command in ("deploy", "deploy-batch") and not summary["ok"]:
                    return 2
                return 0
        except OSError as error:
            if attempt >= args.reconnects:
                return _print_upload_error(args, error, reconnects_used)
            reconnects_used += 1
            time.sleep(min(0.1 * (attempt + 1), 0.5))
        except Exception as error:
            return _print_upload_error(args, error, reconnects_used)


READ_ONLY_COMMANDS = {
    "status", "registers", "read", "modules", "logs", "menu",
    "gate-get", "card-stat", "card-get", "ui-state",
    "config-get", "probe-read", "card-list", "card-backups", "card-audit",
}


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=(
        "status", "registers", "read", "modules", "logs", "menu", "trigger",
        "key", "toggle", "run-test", "config-get", "config-set",
        "probe-read", "probe-write",
        "gate-get", "gate-set", "diag-read", "flag-clear",
        "card-stat", "card-get", "card-put", "deploy", "deploy-batch",
        "card-list", "card-delete",
        "card-backups", "card-rollback", "card-audit",
        "ui-key", "ui-tap", "ui-goto", "ui-state"))
    parser.add_argument("--address", type=lambda value: int(value, 0))
    parser.add_argument("--length", type=lambda value: int(value, 0), default=256)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--page-size", type=int, default=8)
    parser.add_argument("--after", type=lambda value: int(value, 0), default=0)
    parser.add_argument("--count", type=int, default=8)
    parser.add_argument("--all", action="store_true", dest="all_records")
    parser.add_argument("--action", choices=sorted(TRIGGER_ACTIONS), default="selftest")
    parser.add_argument("--no-wait", action="store_true")
    parser.add_argument("--timeout", type=float, default=5.0)
    parser.add_argument("--code", choices=sorted(KEY_CODES))
    parser.add_argument("--module")
    parser.add_argument("--state", choices=("on", "off"))
    parser.add_argument("--target", default="all")
    parser.add_argument("--key", type=lambda value: int(value, 0))
    parser.add_argument("--value", type=lambda value: int(value, 0))
    parser.add_argument("--offset", type=lambda value: int(value, 0))
    parser.add_argument("--hex", dest="hex_text")
    parser.add_argument("--feature", default="master",
                        help="gate-get/gate-set: feature id 0..23 or master")
    parser.add_argument("--persist", action="store_true",
                        help="gate-set: persist change to GATE.CFG")
    parser.add_argument("--dump", action="store_true",
                        help="diag-read: trigger DIAG.TXT export before reading")
    parser.add_argument("--backup", action="store_true",
                        help="flag-clear/deploy/deploy-batch: back up B_236BBD.FLG to .BAK")
    parser.add_argument("--name",
                        help="card command: filename inside A:\\FENESTRA\\")
    parser.add_argument("--input", dest="input_path", type=Path,
                        help="card-put/deploy: local source file path")
    parser.add_argument("--pair", nargs=2, action="append", type=Path,
                        metavar=("WLM", "JSN"),
                        help="deploy-batch: local WLM and matching JSN manifest pair")
    parser.add_argument("--retries", type=int, default=None,
                        help="card-put/deploy/deploy-batch: idempotent transfer retries")
    parser.add_argument("--reconnects", type=int, default=None,
                        help="card-put/deploy/deploy-batch: transport reconnect retries")
    parser.add_argument("--x", type=int, help="ui-tap: normalized X (0..10000)")
    parser.add_argument("--y", type=int, help="ui-tap: normalized Y (0..10000)")
    parser.add_argument("--tap-action", choices=sorted(UI_ACTIONS), default="tap",
                        help="ui-tap: tap/press/release")
    parser.add_argument("--page", help="ui-goto: setup/fenestra/h265/nraw/desqueeze or page id")
    parser.add_argument("--serial")
    parser.add_argument("--device-index", type=int)
    parser.add_argument("--detach-kernel-driver", action="store_true")
    args = parser.parse_args(argv)

    if args.command == "read":
        if args.address is None or not 0 <= args.address < 1 << 64:
            parser.error("read requires a uint64 --address")
        if not 1 <= args.length <= MAX_CLI_READ or args.address + args.length > 1 << 64:
            parser.error(f"read requires --length 1..{MAX_CLI_READ} within uint64")
        if args.output is not None and (args.output.exists() or args.output.is_symlink()):
            parser.error("--output must not already exist")
    elif args.command == "card-get":
        if not args.name:
            parser.error("card-get requires --name")
        if args.output is not None and (args.output.exists() or args.output.is_symlink()):
            parser.error("--output must not already exist")
    elif args.command == "card-list":
        if args.name is not None and ("/" in args.name or "\\" in args.name):
            parser.error("card-list --name is a single directory name")
    elif args.command == "card-delete":
        if not args.name:
            parser.error("card-delete requires --name")
    elif args.command == "card-backups":
        if args.output is not None:
            parser.error("--output is not valid with card-backups")
    elif args.command == "card-rollback":
        if not args.name:
            parser.error("card-rollback requires --name")
    elif args.address is not None or args.output is not None:
        parser.error("--address/--output are only valid with read (or --output with card-get)")
    if args.command != "modules" and args.page_size != 8:
        parser.error("--page-size is only valid with modules")
    if args.command != "logs" and (args.after or args.count != 8 or args.all_records):
        parser.error("--after/--count/--all are only valid with logs")
    if args.command == "logs" and (args.after < 0 or args.after >= 1 << 64 or not 1 <= args.count <= 8):
        parser.error("invalid log cursor/count")
    if args.command == "modules" and not 1 <= args.page_size <= 8:
        parser.error("--page-size must be 1..8")
    if args.command != "trigger" and (args.action != "selftest" or args.no_wait):
        parser.error("--action/--no-wait are only valid with trigger")
    if args.command in ("key", "ui-key") and args.code is None:
        parser.error(f"{args.command} requires --code")
    if args.command not in ("key", "ui-key") and args.code is not None:
        parser.error("--code is only valid with key/ui-key")
    if args.command == "toggle":
        if not args.module or args.state is None:
            parser.error("toggle requires --module and --state")
    elif args.command == "gate-set":
        if args.state is None:
            parser.error("gate-set requires --state on|off")
    elif args.command == "pipeline":
        if args.state is not None:
            parser.error("--state is only valid with toggle/gate-set")
    elif args.module is not None or args.state is not None:
        parser.error("--module/--state are only valid with toggle/gate-set")
    if args.command in ("card-stat", "card-get", "card-put", "deploy") and not args.name:
        parser.error(f"{args.command} requires --name")
    if args.command in ("card-put", "deploy") and (
            args.input_path is None or not args.input_path.is_file()):
        parser.error(f"{args.command} requires an existing --input file")
    if args.command not in ("card-put", "deploy") and args.input_path is not None:
        parser.error("--input is only valid with card-put or deploy")
    if args.command == "deploy-batch":
        if not args.pair:
            parser.error("deploy-batch requires at least one --pair WLM JSN")
        for wlm_path, jsn_path in args.pair:
            if not wlm_path.is_file() or not jsn_path.is_file():
                parser.error("deploy-batch --pair requires existing WLM and JSN files")
    elif args.pair is not None:
        parser.error("--pair is only valid with deploy-batch")
    if args.name is not None and args.command not in (
            "card-stat", "card-get", "card-put", "deploy",
            "card-list", "card-delete", "card-backups", "card-rollback"):
        parser.error("--name is not valid with this command")
    if args.backup and args.command not in ("flag-clear", "deploy", "deploy-batch"):
        parser.error("--backup is only valid with flag-clear/deploy/deploy-batch")
    upload_commands = ("card-put", "deploy", "deploy-batch")
    if args.command not in upload_commands:
        if args.retries is not None:
            parser.error("--retries is only valid with card-put/deploy/deploy-batch")
        if args.reconnects is not None:
            parser.error("--reconnects is only valid with card-put/deploy/deploy-batch")
    else:
        args.retries = 2 if args.retries is None else args.retries
        args.reconnects = 2 if args.reconnects is None else args.reconnects
        if not 0 <= args.retries <= 10 or not 0 <= args.reconnects <= 10:
            parser.error("--retries/--reconnects must be 0..10")
    if args.command == "ui-tap" and (args.x is None or args.y is None):
        parser.error("ui-tap requires --x and --y")
    if args.command == "ui-goto" and not args.page:
        parser.error("ui-goto requires --page")
    if args.command == "run-test" and not args.target:
        parser.error("run-test --target cannot be empty")
    if args.command != "run-test" and args.target != "all":
        parser.error("--target is only valid with run-test")
    if args.command in ("config-get", "config-set"):
        if args.key is None:
            parser.error(f"{args.command} requires --key")
        if args.command == "config-set" and args.value is None:
            parser.error("config-set requires --value")
    elif args.key is not None or args.value is not None:
        parser.error("--key/--value are only valid with config-get/config-set")
    if args.command in ("probe-read", "probe-write"):
        if args.offset is None:
            parser.error(f"{args.command} requires --offset")
    elif args.offset is not None:
        parser.error("--offset is only valid with probe-read/probe-write")
    if args.command == "probe-write":
        if args.hex_text is None:
            parser.error("probe-write requires --hex")
        try:
            probe_data = bytes.fromhex(args.hex_text)
        except ValueError as error:
            parser.error(f"invalid --hex: {error}")
    elif args.hex_text is not None:
        parser.error("--hex is only valid with probe-write")
    else:
        probe_data = b""
    if not 0 < args.timeout <= 300:
        parser.error("--timeout must be 0..300 seconds")

    if args.command in upload_commands:
        return _run_upload_command(args)

    with _open_transport(args) as transport:
        client = Client(transport, timeout=min(30.0, max(3.0, args.timeout)))
        bridge = DebugBridgeClient(client)
        hello = bridge.hello()
        if args.command == "status":
            result = bridge.status()
        elif args.command == "registers":
            result = bridge.registers()
        elif args.command == "read":
            data = bridge.read_memory(args.address, args.length)
            result = {
                "address": f"0x{args.address:016x}",
                "bytes": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
                "atomic_snapshot": False,
            }
            if args.output is not None:
                with args.output.open("xb") as stream:
                    stream.write(data)
                result["output"] = str(args.output.resolve())
            else:
                result["hex"] = data.hex()
        elif args.command == "modules":
            result = bridge.modules(args.page_size)
        elif args.command == "logs":
            result = bridge.logs(args.after, args.count, args.all_records)
        elif args.command == "menu":
            result = bridge.menu()
        elif args.command == "trigger":
            result = bridge.trigger(args.action, not args.no_wait, args.timeout)
        elif args.command == "key":
            result = bridge.key(args.code)
        elif args.command == "toggle":
            result = bridge.toggle(args.module, args.state)
        elif args.command == "run-test":
            result = bridge.run_test(args.target)
        elif args.command == "config-get":
            result = bridge.config_get(args.key)
        elif args.command == "config-set":
            result = bridge.config_set(args.key, args.value)
        elif args.command == "probe-read":
            data = bridge.probe_read(args.offset, args.length)
            result = {
                "offset": args.offset,
                "bytes": len(data),
                "sha256": hashlib.sha256(data).hexdigest(),
                "hex": data.hex(),
            }
        elif args.command == "probe-write":
            result = bridge.probe_write(args.offset, probe_data)
        elif args.command == "gate-get":
            fid = GATE_MASTER if args.feature.lower() == "master" else int(args.feature, 0)
            result = bridge.gate_get(fid)
        elif args.command == "gate-set":
            fid = GATE_MASTER if args.feature.lower() == "master" else int(args.feature, 0)
            result = bridge.gate_set(fid, args.state == "on", persist=args.persist)
        elif args.command == "diag-read":
            result = bridge.diag_read(dump=args.dump)
        elif args.command == "flag-clear":
            result = bridge.flag_clear(backup=args.backup)
        elif args.command == "card-stat":
            result = bridge.card_stat(args.name)
        elif args.command == "card-get":
            data, total = bridge.card_read(args.name)
            result = {
                "name": args.name,
                "path": f"A:\\FENESTRA\\{args.name}",
                "total_bytes": total,
                "bytes": len(data),
                "crc32": f"0x{(zlib.crc32(data) & 0xFFFFFFFF):08x}",
                "sha256": hashlib.sha256(data).hexdigest(),
            }
            if args.output is not None:
                with args.output.open("xb") as stream:
                    stream.write(data)
                result["output"] = str(args.output.resolve())
            else:
                result["hex"] = data.hex()
        elif args.command == "card-list":
            result = bridge.card_list(args.name or "")
        elif args.command == "card-delete":
            result = bridge.card_delete(args.name)
        elif args.command == "card-backups":
            result = bridge.card_backups(args.name)
        elif args.command == "card-rollback":
            result = bridge.card_rollback(args.name)
        elif args.command == "card-audit":
            result = bridge.card_audit()
        elif args.command == "ui-key":
            result = bridge.ui_key(args.code)
        elif args.command == "ui-tap":
            result = bridge.ui_tap(args.x, args.y, args.tap_action)
        elif args.command == "ui-goto":
            result = bridge.ui_goto(args.page)
        elif args.command == "ui-state":
            result = bridge.ui_state()
        summary = {
            "command": args.command,
            "read_only": bridge.protocol_version == PROTOCOL_VERSION_V1,
            "protocol": bridge.protocol_version,
            "command_is_read_only": args.command in READ_ONLY_COMMANDS,
            "flash_write": False,
            "nvm_write": False,
            "firmware_write": False,
            "arbitrary_memory_write": False,
            "firmware": hello.get("firmware"),
            "payload_limit": hello.get("payload_limit"),
            "result": result,
        }
        if hello.get("model"):
            summary["model"] = hello["model"]
        print(json.dumps(summary, indent=2, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
