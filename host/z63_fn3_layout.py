"""Pin the C2.01 switch-report route and emit matching input-only headers.

The registered PIE route owns the filter. No menu data or code is exported
into the portable module and no runtime code-cave writes are authorized.
"""
import argparse
import binascii
import hashlib
from pathlib import Path
import struct

from platform_profiles import BASE, PROFILES

HOOK, HOOK_STOCK = 0x40D2BD94, 0x17FFFE31
CONSUME = 0x40D2B658
KEYS = (0x020015BF, 0x0200182D, 0x020015CA)


def input_route(original):
    profile = PROFILES["z63-c201"]
    data = original
    if len(data) == profile["bytes"] - 2:
        data = data + binascii.crc_hqx(data, 0).to_bytes(2, "big")
    if len(data) != profile["bytes"] or hashlib.sha256(data).hexdigest() != profile["sha256"]:
        raise ValueError("expected stock Z6III C2.01 application")
    checks = (
        (HOOK - 4, (0xF9400400, HOOK_STOCK)),
        (0x45218570, (0x2000, 1, KEYS[0])),
        (0x42BE2D38, (KEYS[1],)),
        (0x4521A7D8, (0x2000, 1, KEYS[2])),
        (0x403FFCD0, (0x14337CFB,)),
        (0x410DF3D0, (0xF81D0FFE,)),
    )
    for at, expected in checks:
        if struct.unpack_from(f"<{len(expected)}I", data, at - BASE) != expected:
            raise ValueError("C2.01 Fn3 input preimage mismatch")
    if HOOK_STOCK != 0x14000000 | (((CONSUME - HOOK) >> 2) & 0x03FFFFFF):
        raise ValueError("unexpected Fn3 report consumer")
    return dict(site=HOOK, before=struct.pack("<I", HOOK_STOCK).hex(),
                link=False, symbol="fx_z63_fn3_report")


def write_header(path, route, *, port=False):
    # This identifier pairs two generated interfaces. The profile and the live
    # veneer are checked independently and are never trusted based on the ID.
    site = route["site"]
    stock = int.from_bytes(bytes.fromhex(route["before"]), "little")
    if (site, stock, route["link"], route["symbol"]) != (HOOK, HOOK_STOCK, False, "fx_z63_fn3_report"):
        raise ValueError("wrong Fn3 input route")
    layout_id = binascii.crc32(struct.pack("<6I", site, stock, CONSUME, *KEYS))
    lines = ["/* Generated for the checked C2.01 Fn3 input route only. */",
             f"#define FN3_INPUT_ROUTE_ID 0x{layout_id:08x}u",
             "#define FN3_INPUT_KEY_COUNT 3u",
             *(f"#define FN3_INPUT_KEY_{i} 0x{key:08x}u" for i, key in enumerate(KEYS))]
    if port:
        lines += [f"#define FN3_INPUT_SITE 0x{site:08x}u",
                  f"#define FN3_INPUT_STOCK 0x{stock:08x}u",
                  f"#define FN3_INPUT_CONSUME 0x{CONSUME:08x}u"]
    path.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("eg", type=Path)
    parser.add_argument("header", type=Path)
    parser.add_argument("--sites", type=Path)
    args = parser.parse_args()
    route = input_route(args.eg.read_bytes())
    write_header(args.header, route)
    if args.sites:
        write_header(args.sites, route, port=True)
