"""Independently verify card-WAV shutter hooks and native menu data."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_wav_shutter_preimages as preimages  # noqa: E402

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
        rows = preimages.validate(original)
    except ValueError as error:
        errors.append(str(error))

    if not errors:
        if Cs is None:
            errors.append("Capstone is required for disassembly")
        else:
            md = Cs(CS_ARCH_ARM64, CS_MODE_ARM)

            def disasm(address, size):
                start = preimages.offset(address)
                return list(md.disasm(original[start:start + size], address))

            def text(address, size):
                return " ; ".join(f"{item.mnemonic} {item.op_str}"
                                  for item in disasm(address, size))

            for name, site, _word, target, link in preimages.SITES:
                items = disasm(site, 4)
                actual = struct.unpack_from("<I", original,
                                            preimages.offset(site))[0]
                if (not items or items[0].mnemonic != ("bl" if link else "b") or
                        preimages.branch_target(actual, site) != target):
                    errors.append(f"{name}: unexpected branch at {site:#x}")
            beep = text(0x40384700, 0xB0)
            for needle in ("#0x40e40b2c", "#0x1388"):
                if needle not in beep:
                    errors.append(f"Beep command lost {needle}")
            shutter = text(0x40FC8CB4, 0xA0)
            for needle in ("mov w0, #7", "#0x40e40b2c", "#0xf180", "#0x40fc"):
                if needle not in shutter:
                    errors.append(f"shutter playback site lost {needle}")
            settings = text(0x403FF308, 0x34)
            for needle in ("#0x1b64", "#0x200", "orr w0, w19, #1"):
                if needle not in settings:
                    errors.append(f"native shutter settings lost {needle}")

    report = {
        "schema": "fenestra.z63-wav-shutter-preimages/v1",
        "original": str(args.original),
        "bytes": len(original),
        "sha256": hashlib.sha256(original).hexdigest().upper(),
        "windows": [
            {"name": name, "address": f"{address:#x}", "bytes": size,
             "flags": preimages.window_flags(address, size),
             "sha256": digest.hex().upper()}
            for name, address, size, digest in rows
        ],
        "audit": preimages.audit_ranges(),
        "sites": [
            {"name": name, "site": f"{site:#x}", "word": f"{word:#010x}",
             "target": f"{target:#x}", "link": link}
            for name, site, word, target, link in preimages.SITES
        ],
        "errors": errors,
        "passed": not errors,
    }
    output = json.dumps(report, indent=2)
    if args.json:
        args.json.write_text(output + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "windows": len(rows),
                      "sites": len(preimages.SITES), "errors": errors[:8],
                      "sha256": report["sha256"]}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
