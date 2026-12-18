"""Verify the C2.01 H.265 five-tier rows against an unmodified EG image."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

TABLE = 0x42AC02FC
ROW_BYTES = 36
ROWS = 61
FIRST = 13
LAST = 60
SELECTOR_SITE = 0x402FBFCC
SELECTOR_TARGET = 0x4163B5C0
RATE_SITE = 0x402FF284
RATE_TARGET = 0x402FFA48
SHARES = (100, 60, 45, 30, 20)

G10_SITES = (
    (0x40E705BC, 0x41046A6C, "id 0x50 reservation"),
    (0x40E709F0, 0x41046BA0, "id 0x50 release"),
    (0x40E7EB10, 0x4105A6EC, "class pair"),
    (0x4104452C, 0x4105A6EC, "class pair"),
    (0x41058BCC, 0x4105A6EC, "class pair"),
    (0x41058E20, 0x4105A6EC, "class pair"),
    (0x4105A338, 0x4105A6EC, "class pair"),
    (0x4105EE5C, 0x4105A6EC, "class pair"),
    (0x4105F1E4, 0x4105A6EC, "class pair"),
    (0x40CC56A0, 0x40C71E68, "encoder table registration"),
    (0x40CC4E60, 0x40C71E68, "encoder table builder"),
    (0x40E5AD54, 0x40CC493C, "stop builder"),
    (0x41054498, 0x4105EAD0, "readout pair 0x790A/0x7962"),
    (0x41054E68, 0x4105EAD0, "readout pair 0x790A/0x7962"),
    (0x41054F50, 0x4105EAD0, "readout pair 0x790A/0x7962"),
    (0x41055374, 0x4105EAD0, "readout pair 0x790A/0x7962"),
    (0x410555F8, 0x4105EAD0, "readout pair 0x790A/0x7962"),
    (0x41054D38, 0x4105EB14, "readout pair 0x7936"),
    (0x41054E20, 0x4105EB14, "readout pair 0x7936"),
    (0x402FCD78, 0x402FBE64, "rate-row selector"),
    (0x402FD5AC, 0x402FBE64, "rate-row selector"),
    (0x402FFE0C, 0x402FBE64, "rate-row selector"),
    (0x402FB934, 0x402FBE64, "rate-row selector"),
)


def branch_target(word, site):
    immediate = word & 0x03FFFFFF
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return (site + (immediate << 2)) & 0xFFFFFFFFFFFFFFFF


def row_shape(local):
    if local < 5:
        return 5376, 3024
    if local < 15:
        return 3840, 2160
    return 1920, 1080


def expected_rate(local):
    if local < 5:
        return ((60000, 1001), (50000, 1000), (30000, 1001),
                (25000, 1000), (24000, 1001))[local]
    if local < 8:
        return ((30000, 1001), (25000, 1000), (24000, 1001))[local - 5]
    if local < 15:
        return ((120000, 1001), (100000, 1000), (60000, 1001), (50000, 1000),
                (30000, 1001), (25000, 1000), (24000, 1001))[local - 8]
    return ((240000, 1001), (200000, 1000), (120000, 1001), (100000, 1000),
            (60000, 1001), (50000, 1000), (30000, 1001), (25000, 1000),
            (24000, 1001))[local - 15]


def menu_index(kind, size, rate):
    if kind not in (2, 3):
        return 0
    base = FIRST + (kind - 2) * 24
    if size == 7 and 4 <= rate <= 8:
        return base + rate - 4
    if size == 2 and 2 <= rate <= 8:
        return base + 8 + rate - 2
    if size == 1 and 0 <= rate <= 8:
        return base + 15 + rate
    return 0


def menu_shape(size, rate):
    if size == 7:
        return 5376, 3024, rate - 4
    if size == 2:
        return 3840, 2160, 6 + rate
    return 1920, 1080, 15 + rate


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original", type=Path, required=True)
    parser.add_argument("--base", type=lambda value: int(value, 0), default=0x40160000)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--no-g10", action="store_true")
    args = parser.parse_args()

    data = args.original.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    errors = []

    def word(address):
        offset = address - args.base
        if offset < 0 or offset + 4 > len(data):
            errors.append(f"address {address:#x} outside image")
            return 0
        return struct.unpack_from("<I", data, offset)[0]

    selector_word = word(SELECTOR_SITE)
    selector_ok = selector_word == 0x144CFD7D and branch_target(selector_word, SELECTOR_SITE) == SELECTOR_TARGET
    if not selector_ok:
        errors.append(f"selector site {SELECTOR_SITE:#x}: {selector_word:#010x} does not branch to {SELECTOR_TARGET:#x}")

    rate_word = word(RATE_SITE)
    rate_ok = rate_word == 0x940001F1 and branch_target(rate_word, RATE_SITE) == RATE_TARGET
    if not rate_ok:
        errors.append(f"rate site {RATE_SITE:#x}: {rate_word:#010x} does not call {RATE_TARGET:#x}")

    rows = []
    scaled = []
    eight_k = []
    for index in range(ROWS):
        raw = struct.unpack_from("<9I", data, TABLE - args.base + ROW_BYTES * index)
        flags, shape, height, rate_num, rate_den, _, _, bps, _ = raw
        width = shape >> 16
        depth = shape & 0xFFFF
        valid = flags == 1
        local = (index - FIRST) % 24
        row_error = None
        if index < FIRST:
            if flags != 0 or (width, height, depth) != (1920, 1080, 8):
                row_error = "stock FHD header row changed"
        else:
            if not valid:
                row_error = "valid flag missing"
            elif 5 <= local <= 7:
                eight_k.append(index)
                if (width, height, depth) != (7680, 4320, 8 if index < 37 else 10):
                    row_error = "8K row shape changed"
            else:
                expected_width, expected_height = row_shape(local)
                expected_depth = 8 if index < 37 else 10
                if (width, height, depth) != (expected_width, expected_height, expected_depth):
                    row_error = f"shape {width}x{height}/{depth} != {expected_width}x{expected_height}/{expected_depth}"
                if (rate_num, rate_den) != expected_rate(local):
                    row_error = f"rate {rate_num}/{rate_den} != {expected_rate(local)}"
                if not bps:
                    row_error = "zero bitrate"
        if row_error:
            errors.append(f"row {index}: {row_error}")
        rows.append({"index": index, "flags": flags, "width": width, "height": height,
                     "depth": depth, "rate": [rate_num, rate_den], "bps": bps,
                     "eligible": bool(valid and index >= FIRST and not 5 <= local <= 7)})
        if valid and index >= FIRST and not 5 <= local <= 7:
            scaled.append({"index": index, "bps": bps,
                           "tiers": {str(share): bps * share // 100 for share in SHARES}})

    if eight_k != [18, 19, 20, 42, 43, 44]:
        errors.append(f"8K rows changed: {eight_k}")

    menu = []
    for kind in (2, 3):
        for size in (7, 2, 1):
            rates = range(4, 9) if size == 7 else range(2, 9) if size == 2 else range(0, 9)
            for rate in rates:
                index = menu_index(kind, size, rate)
                expected_width, expected_height, local = menu_shape(size, rate)
                row = rows[index]
                expected_depth = 8 if kind == 2 else 10
                ok = (row["width"], row["height"], row["depth"]) == (expected_width, expected_height, expected_depth)
                if not ok:
                    errors.append(f"menu {kind}/{size}/{rate} -> row {index} shape mismatch")
                menu.append({"type": kind, "size": size, "rate": rate, "index": index,
                             "width": row["width"], "height": row["height"],
                             "depth": row["depth"], "local": local, "ok": ok})
    for kind, size, rate in ((1, 7, 4), (4, 7, 4), (2, 7, 3), (2, 7, 9), (2, 2, 1),
                             (2, 1, 9), (2, 3, 4), (2, 0, 4)):
        if menu_index(kind, size, rate) != 0:
            errors.append(f"invalid menu pair {kind}/{size}/{rate} mapped")

    g10 = []
    if not args.no_g10:
        for site, target, role in G10_SITES:
            current = word(site)
            actual = branch_target(current, site)
            ok = actual == target and current >> 26 in (0x05, 0x25)
            if not ok:
                errors.append(f"G10 site {site:#x} -> {actual:#x}, expected {target:#x}")
            g10.append({"site": site, "word": current, "target": actual,
                        "expected": target, "role": role, "ok": ok})

    report = {
        "schema": "fenestra.z63-h265-quality/v1",
        "original": str(args.original),
        "bytes": len(data),
        "sha256": digest.upper(),
        "base": args.base,
        "selector": {"site": SELECTOR_SITE, "word": selector_word,
                     "target": SELECTOR_TARGET, "ok": selector_ok},
        "rate": {"site": RATE_SITE, "word": rate_word, "target": RATE_TARGET, "ok": rate_ok},
        "table": {"address": TABLE, "rows": ROWS, "eligible": len(scaled),
                  "eight_k": eight_k, "detail": rows},
        "tiers": {"shares": list(SHARES), "scaled": scaled},
        "menu": menu,
        "g10": g10,
        "errors": errors,
        "passed": not errors,
    }
    text = json.dumps(report, indent=2)
    if args.json:
        args.json.write_text(text + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "errors": errors[:8],
                      "eligible": len(scaled), "menu": len(menu),
                      "g10": len(g10), "sha256": digest.upper()}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
