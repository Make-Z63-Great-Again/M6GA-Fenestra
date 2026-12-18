"""Independently verify the C6 YCX81 IPU / AF menus against a C2.01 EG."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_c6_preimages as c6  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original", type=Path, required=True)
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    original = args.original.read_bytes()
    errors = []
    rows = []
    try:
        rows = c6.validate(original)
    except ValueError as error:
        errors.append(str(error))
    report = {
        "schema": "fenestra.z63-c6-preimages/v1",
        "original": str(args.original),
        "bytes": len(original),
        "sha256": hashlib.sha256(original).hexdigest().upper(),
        "base": c6.BASE,
        "windows": [
            {"name": name, "address": f"{address:#x}", "bytes": size,
             "flags": c6.window_flags(address, size),
             "sha256": digest.hex().upper()}
            for name, address, size, digest in rows
        ],
        "words": [
            {"name": name, "address": f"{address:#x}", "word": f"{word:#010x}"}
            for name, address, word in c6.WORDS
        ],
        "stock_models": [
            {"slot": slot, "model_id": mid, "hoff": f"{hoff:#x}",
             "plen": f"{plen:#x}", "stock_crc32": f"{crc:#010x}",
             "rom": f"{va:#x}"}
            for slot, mid, hoff, plen, crc, va in c6.STOCK_MODELS
        ],
        "ycx81_models": [
            {"slot": slot, "variant": variant, "version": version,
             "payload_crc32": f"{crc:#010x}", "file": name,
             "sha256": digest}
            for slot, variant, version, crc, name, digest in c6.YCX81_MODELS
        ],
        "errors": errors,
        "passed": not errors,
    }
    text = json.dumps(report, indent=2)
    if args.json:
        args.json.write_text(text + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "windows": len(rows),
                      "errors": errors[:8], "sha256": report["sha256"]}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
