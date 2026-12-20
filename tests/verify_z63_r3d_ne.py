#!/usr/bin/env python3
"""Read-only C2.01 R3D NE site check against the stock EG.

The R3D NE feature is native Z63-Ultra work (baseline 73f9c74,
core/r3d_ne/r3d_ne.c, FEATURES.md item 12). It is not z63patch-derived and no
code is copied here: this verifier encodes only the address/stock-word facts so
the preimages, the zero cave, the rollback contract and the N-RAW combination
can be checked before any runtime route is enabled.
"""
import argparse
import hashlib
import json
import os
import struct
from pathlib import Path

BASE = 0x40160000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
DATA_EXTENT = 0x3D9028
STOCK_SHA = os.environ.get("FENESTRA_C201_IMAGE_SHA256", "").strip().lower()

CAVE_BASE, CAVE_SIZE = 0x416F0000, 0x400
NAME_TABLE, NAME_TABLE_LEN = 0x4408A060, 7 * 16
NRAW_TEMPLATE, NRAW_TEMPLATE_LEN = 0x42B71590, 0x56
TENC_NRAW_CONT = 0x40E99374
NRAW_TIERS_HOOK = 0x40E99378
NRAW_CROP_HOOK = 0x40D22258

# (va, stock word, role) from Z63-Ultra 73f9c74 core/r3d_ne/r3d_ne.c fill_r3d_slots().
SLOTS = (
    (0x40519A20, 0xD2940C15, "name pointer block +0"),
    (0x40519A28, 0xF2A88115, "name pointer block +8"),
    (0x40519A30, 0xF2C00015, "name pointer block +16"),
    (0x40519A38, 0xF2E00015, "name pointer block +24"),
    (0x40519A44, 0x528000E1, "name count 7 -> 8"),
    (0x403B3D0C, 0x7100091F, "menu condition"),
    (0x406DDC14, 0x7100181F, "setter compare 1"),
    (0x406DDC38, 0x71001C1F, "setter compare 2"),
    (0x40E99364, 0xF9452C08, "TENC entry"),
    (0x40761CD0, 0x71001ADF, "APP1 bound"),
    (0x40761D14, 0xB876D908, "APP1 load"),
    (0x407618EC, 0x71001D1F, "APP2 bound"),
    (0x40761944, 0xB8687939, "APP2 load"),
    (0x40762658, 0x7100191F, "APPD bound"),
    (0x40762674, 0x3868692B, "APPD load byte"),
    (0x40D1B764, 0x350015C8, "service patch"),
    (0x40CF003C, 0x7100093F, "writer gate"),
    (0x40CF007C, 0xD282B201, "writer template block"),
    (0x40CF0080, 0xF2A856E1, "writer template block +4"),
    (0x40CF0084, 0xF2C00001, "writer template block +8"),
    (0x40CF0088, 0xF2E00001, "writer template block +12"),
    (0x4035268C, 0x7100111F, "container bound"),
    (0x403526A8, 0x3868692B, "container load byte"),
    (0x408BC518, 0x7100301F, "DCF entry"),
    (0x40CEB32C, 0x54000220, "FourCC compare"),
    (0x408BC4B0, 0x7100329F, "DCF filename type upper bound"),
)


def off(va):
    if BASE <= va < BASE + DATA_OFFSET:
        return va - BASE
    if DATA_VA <= va < DATA_VA + DATA_EXTENT:
        return va - DATA_VA + DATA_OFFSET
    raise ValueError(f"unmapped VA {va:#x}")


def u32(data, va):
    return struct.unpack_from("<I", data, off(va))[0]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--firmware", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    data = args.firmware.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if STOCK_SHA and digest != STOCK_SHA:
        raise SystemExit(f"stock EG SHA-256 {digest} != {STOCK_SHA}")

    sites = []
    for index, (va, stock, role) in enumerate(SLOTS):
        current = u32(data, va)
        if current != stock:
            raise SystemExit(f"slot {index} {va:#x}: {current:#x} != {stock:#x} ({role})")
        sites.append(dict(index=index, va=f"{va:#x}", stock=f"{stock:#x}", role=role))

    if len({va for va, _, _ in SLOTS}) != len(SLOTS):
        raise SystemExit("duplicate site address")
    if any(CAVE_BASE <= va < CAVE_BASE + CAVE_SIZE for va, _, _ in SLOTS):
        raise SystemExit("site inside the W2 cave")
    for va in (TENC_NRAW_CONT, NRAW_TIERS_HOOK, NRAW_CROP_HOOK):
        if any(va == site for site, _, _ in SLOTS):
            raise SystemExit(f"N-RAW hook {va:#x} collides with an R3D site")

    cave = data[off(CAVE_BASE):off(CAVE_BASE) + CAVE_SIZE]
    if any(cave):
        raise SystemExit("W2 cave is not zero")
    magic = data[off(NRAW_TEMPLATE) + 4:off(NRAW_TEMPLATE) + 8]
    if magic != b"NRAW":
        raise SystemExit(f"N-RAW template magic {magic!r}")
    name_table = data[off(NAME_TABLE):off(NAME_TABLE) + NAME_TABLE_LEN]
    if len(name_table) != NAME_TABLE_LEN:
        raise SystemExit("name table truncated")

    report = dict(
        schema="z63.fenestra-r3d-ne-sites/v1",
        firmware_sha256=digest,
        source=dict(repo="Z63-Ultra", baseline="73f9c74", path="core/r3d_ne/r3d_ne.c",
                    features="FEATURES.md item 12",
                    license="project-own source with no general OSS license declared "
                            "(README 版权与开源许可边界); only address/stock-word facts "
                            "are encoded here, no code is copied"),
        slots=dict(count=len(SLOTS), total=26, entries=sites),
        cave=dict(base=f"{CAVE_BASE:#x}", size=CAVE_SIZE, all_zero=True),
        nraw_combination=dict(
            tenc_fmt6_resume=f"{TENC_NRAW_CONT:#x}",
            tenc_fmt6_word=f"{u32(data, TENC_NRAW_CONT):#x}",
            tiers_hook=f"{NRAW_TIERS_HOOK:#x}",
            tiers_hook_word=f"{u32(data, NRAW_TIERS_HOOK):#x}",
            crop_hook=f"{NRAW_CROP_HOOK:#x}",
            crop_hook_word=f"{u32(data, NRAW_CROP_HOOK):#x}",
            overlap="none"),
        rollback=dict(
            write_set="26 words plus the 0x400-byte W2 cave",
            stock_words_captured=True,
            cave_all_zero=True,
            revert="write every stock word back, then zero the cave; the file is byte-identical again",
            verified_by="construction: the recorded stock words equal the live preimages and the cave is already zero"),
        runtime="not enabled; menu, cave patcher and stream compatibility still need the recording line",
        layer="A for preimages/rollback contract, open for runtime",
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"PASS R3D NE {len(SLOTS)}/26 sites, cave zero, N-RAW hooks disjoint")


if __name__ == "__main__":
    main()
