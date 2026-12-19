#!/usr/bin/env python3
"""Offline check, generation and corruption-recovery tool for PHOTOENH.CFG."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import struct
import sys
import zlib

MAGIC = b"FXPH1\0\0\0"
RECORD_SIZE = 16
FLICKER_LEVELS = {"off": 0, "low": 1, "high": 2}
DARK_CURRENT_LEVELS = {"stock": 0, "extended": 1}
FLICKER_NAMES = {value: name for name, value in FLICKER_LEVELS.items()}
DARK_CURRENT_NAMES = {value: name for name, value in DARK_CURRENT_LEVELS.items()}
CORRUPTION_MODES = ("truncate", "extra", "magic", "crc", "reserved", "flicker", "dark")


class CfgError(ValueError):
    pass


def crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def encode_record(flicker: int, dark: int) -> bytes:
    if flicker not in FLICKER_NAMES:
        raise CfgError(f"flicker_smooth out of range: {flicker}")
    if dark not in DARK_CURRENT_NAMES:
        raise CfgError(f"dark_current out of range: {dark}")
    body = MAGIC + bytes((flicker, dark, 0, 0))
    return body + struct.pack("<I", crc32(body))


def check_record(raw: bytes) -> dict:
    errors: list[str] = []
    result: dict = {"ok": False, "bytes": len(raw), "errors": errors}
    if len(raw) != RECORD_SIZE:
        errors.append(f"length {len(raw)} != {RECORD_SIZE}")
        return result
    magic = raw[:8]
    flicker = raw[8]
    dark = raw[9]
    reserved = list(raw[10:12])
    stored_crc = struct.unpack_from("<I", raw, 12)[0]
    actual_crc = crc32(raw[:12])
    if magic != MAGIC:
        errors.append(f"bad magic {magic.hex()}")
    if stored_crc != actual_crc:
        errors.append(f"bad crc 0x{stored_crc:08x} != 0x{actual_crc:08x}")
    if reserved != [0, 0]:
        errors.append(f"reserved bytes nonzero: {reserved}")
    if flicker not in FLICKER_NAMES:
        errors.append(f"flicker_smooth out of range: {flicker}")
    if dark not in DARK_CURRENT_NAMES:
        errors.append(f"dark_current out of range: {dark}")
    result.update({
        "magic": magic.hex(),
        "crc32": f"0x{stored_crc:08x}",
        "crc32_computed": f"0x{actual_crc:08x}",
        "flicker_smooth": flicker,
        "dark_current": dark,
        "reserved": reserved,
    })
    if not errors:
        result.update({
            "ok": True,
            "flicker_name": FLICKER_NAMES[flicker],
            "dark_current_name": DARK_CURRENT_NAMES[dark],
        })
    return result


def corrupt_record(raw: bytes, mode: str) -> bytes:
    if mode not in CORRUPTION_MODES:
        raise CfgError(f"unknown corruption mode: {mode}")
    if mode == "truncate":
        return raw[:-1]
    if mode == "extra":
        return raw + b"\0"
    if len(raw) != RECORD_SIZE:
        raise CfgError(f"base record must be {RECORD_SIZE} bytes")
    data = bytearray(raw)
    if mode == "crc":
        data[15] ^= 0xFF
        return bytes(data)
    if mode == "magic":
        data[0] ^= 0xFF
    elif mode == "reserved":
        data[10] = 1
    elif mode == "flicker":
        data[8] = max(FLICKER_NAMES) + 1
    elif mode == "dark":
        data[9] = max(DARK_CURRENT_NAMES) + 1
    data[12:16] = struct.pack("<I", crc32(bytes(data[:12])))
    return bytes(data)


def corruption_selftest() -> dict:
    base = encode_record(FLICKER_LEVELS["high"], DARK_CURRENT_LEVELS["extended"])
    cases = {}
    for mode in CORRUPTION_MODES:
        report = check_record(corrupt_record(base, mode))
        cases[mode] = {"rejected": not report["ok"], "errors": report["errors"]}
    repaired = encode_record(FLICKER_LEVELS["off"], DARK_CURRENT_LEVELS["stock"])
    repaired_ok = check_record(repaired)["ok"]
    return {
        "ok": all(case["rejected"] for case in cases.values()) and repaired_ok,
        "cases": cases,
        "recovery_valid": repaired_ok,
    }


def _write_output(path: Path, data: bytes, force: bool) -> None:
    if path.exists() and not force:
        raise CfgError(f"{path} exists; pass --force to overwrite")
    path.write_bytes(data)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    generate = commands.add_parser("generate", help="write a valid PHOTOENH.CFG")
    generate.add_argument("path", type=Path)
    generate.add_argument("--flicker", choices=FLICKER_LEVELS, default="off")
    generate.add_argument("--dark", choices=DARK_CURRENT_LEVELS, default="stock")
    generate.add_argument("--force", action="store_true")
    check = commands.add_parser("check", help="validate a PHOTOENH.CFG")
    check.add_argument("path", type=Path)
    corrupt = commands.add_parser("corrupt", help="write a corrupted test record")
    corrupt.add_argument("input", type=Path)
    corrupt.add_argument("output", type=Path)
    corrupt.add_argument("--mode", choices=CORRUPTION_MODES, required=True)
    corrupt.add_argument("--force", action="store_true")
    repair = commands.add_parser("repair", help="write a sealed valid replacement record")
    repair.add_argument("input", type=Path)
    repair.add_argument("output", type=Path)
    repair.add_argument("--flicker", choices=FLICKER_LEVELS, default="off")
    repair.add_argument("--dark", choices=DARK_CURRENT_LEVELS, default="stock")
    repair.add_argument("--force", action="store_true")
    commands.add_parser("selftest", help="run the built-in corruption matrix")
    args = parser.parse_args(argv)
    try:
        if args.command == "generate":
            record = encode_record(FLICKER_LEVELS[args.flicker], DARK_CURRENT_LEVELS[args.dark])
            _write_output(args.path, record, args.force)
            print(json.dumps({"ok": True, "path": str(args.path),
                              "record": check_record(record)}, indent=2))
            return 0
        if args.command == "check":
            report = check_record(args.path.read_bytes())
            report["path"] = str(args.path)
            print(json.dumps(report, indent=2))
            return 0 if report["ok"] else 1
        if args.command == "corrupt":
            raw = args.input.read_bytes()
            broken = corrupt_record(raw, args.mode)
            _write_output(args.output, broken, args.force)
            report = check_record(broken)
            print(json.dumps({"ok": not report["ok"], "mode": args.mode,
                              "path": str(args.output), "record": report}, indent=2))
            return 0 if not report["ok"] else 1
        if args.command == "repair":
            before = check_record(args.input.read_bytes())
            record = encode_record(FLICKER_LEVELS[args.flicker], DARK_CURRENT_LEVELS[args.dark])
            _write_output(args.output, record, args.force)
            after = check_record(args.output.read_bytes())
            print(json.dumps({"ok": after["ok"], "path": str(args.output),
                              "input_was_valid": before["ok"],
                              "input_errors": before["errors"], "record": after}, indent=2))
            return 0 if after["ok"] else 1
        report = corruption_selftest()
        print(json.dumps(report, indent=2))
        return 0 if report["ok"] else 1
    except (CfgError, OSError) as error:
        print(json.dumps({"ok": False, "error": str(error)}, indent=2))
        return 2


if __name__ == "__main__":
    sys.exit(main())
