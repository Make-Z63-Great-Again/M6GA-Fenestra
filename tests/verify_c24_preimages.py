"""Independently verify the C2.01 pixel-shift preimages and menu/event evidence."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_c24_preimages as c24  # noqa: E402

try:
    from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
except ImportError:
    Cs = None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original", type=Path, required=True)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    original = args.original.read_bytes()
    errors = []
    rows = []
    try:
        rows = c24.validate(original)
    except ValueError as error:
        errors.append(str(error))
    if not errors and Cs is not None:
        md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)

        def disasm(address, size):
            start = c24.offset(address)
            return list(md.disasm(original[start:start + size], address))

        read = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x4062652C, 0x170))
        if "0x6000600" not in read or "0x601" not in read:
            errors.append("pixel-shift menu reader lost a setting key")
        complete = " ; ".join(
            f"{i.mnemonic} {i.op_str}" for i in disasm(0x40E831F4, 0x20))
        if "mov w0, #9" not in complete or "0x40e" not in complete or "br x2" not in complete:
            errors.append("0x040e0009 completion sequence changed")
        page = struct.unpack_from("<12Q", original, c24.offset(0xA02916170))
        if page[0] != 0x33B0002:
            errors.append("retouch page did not decode to 0x033b0002")
        if c24.english_text(original, 2501) != "Retouch" or \
                c24.english_text(original, 2195) != "Pixel shift shooting":
            errors.append("native resource labels do not identify Retouch/pixel shift")
    elif Cs is None:
        errors.append("Capstone is required for independent disassembly")
    report = {
        "schema": "fenestra.z63-c24-preimages/v1",
        "original": str(args.original),
        "bytes": len(original),
        "sha256": hashlib.sha256(original).hexdigest().upper(),
        "base": c24.BASE,
        "windows": [
            {"name": name, "address": f"{address:#x}", "bytes": size,
             "flags": c24.window_flags(address, size),
             "sha256": digest.hex().upper()}
            for name, address, size, digest in rows
        ],
        "audit": c24.audit_ranges(),
        "sites": [
            {"name": name, "site": f"{site:#x}", "word": f"{expected:#010x}",
             "target": f"{target:#x}" if target is not None else None, "link": link}
            for name, site, expected, target, link in c24.SITES
        ],
        "errors": errors,
        "passed": not errors,
    }
    text = json.dumps(report, indent=2)
    if args.json:
        args.json.write_text(text + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "windows": len(rows),
                      "sites": len(c24.SITES), "errors": errors[:8],
                      "sha256": report["sha256"]}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
