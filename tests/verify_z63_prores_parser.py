#!/usr/bin/env python3
"""Read-only C2.01 ProRes parser/FourCC route reconnaissance.

The parser route at 0x40CEB2C0 was left out of the Port because installing it at
boot deadlocked the settings setter path in an earlier attempt. This check
records the exact preimage, the accept test and every BL caller so a later
runtime install can be gated on a post-boot context instead of the build.
"""
import argparse
import hashlib
import json
import struct
from pathlib import Path

import numpy as np

BASE = 0x40160000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
DATA_EXTENT = 0x3D9028
STOCK_SHA = __import__('os').environ.get('FENESTRA_C201_IMAGE_SHA256', "0000000000000000000000000000000000000000000000000000000000000000")

ACCEPT_BL = 0x40CEB2C0
ACCEPT_TARGET = 0x40CE5E04
ACCEPT_TEST = 0x40CEB330
ACCEPT_TEST_WORD = 0x528C6D08
NEV_EXT_LIST = 0x442763DC


def off(va):
    if BASE <= va < BASE + DATA_OFFSET:
        return va - BASE
    if DATA_VA <= va < DATA_VA + DATA_EXTENT:
        return va - DATA_VA + DATA_OFFSET
    raise ValueError(f"unmapped VA {va:#x}")


def bl_target(word, site):
    if word >> 26 != 0x25:
        return None
    imm = word & 0x03FFFFFF
    if imm & 0x02000000:
        imm -= 0x04000000
    return (site + (imm << 2)) & 0xFFFFFFFFFFFFFFFF


def callers(data, target):
    text = np.frombuffer(data, dtype="<u4", count=(DATA_OFFSET // 4))
    is_bl = (text >> 26) == 0x25
    imm = text & 0x03FFFFFF
    signed = np.where(imm & 0x02000000, imm.astype(np.int64) - 0x04000000, imm.astype(np.int64))
    addresses = BASE + np.arange(text.size, dtype=np.int64) * 4
    hits = np.nonzero(is_bl & ((addresses + (signed << 2)) == target))[0]
    return [f"{BASE + int(i) * 4:#x}" for i in hits]


def function_start(data, site):
    """Nearest word after a RET, scanning back from the BL site."""
    for va in range(site - 4, site - 0x800, -4):
        word = struct.unpack_from("<I", data, off(va))[0]
        if word == 0xD65F03C0:
            return va + 4
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--firmware", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    data = args.firmware.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != STOCK_SHA:
        raise SystemExit(f"stock EG SHA-256 {digest} != {STOCK_SHA}")

    word = struct.unpack_from("<I", data, off(ACCEPT_BL))[0]
    target = bl_target(word, ACCEPT_BL)
    if target != ACCEPT_TARGET:
        raise SystemExit(f"accept BL at {ACCEPT_BL:#x} targets {target}, expected {ACCEPT_TARGET:#x}")
    test = struct.unpack_from("<I", data, off(ACCEPT_TEST))[0]
    if test != ACCEPT_TEST_WORD:
        raise SystemExit(f"accept test at {ACCEPT_TEST:#x} is {test:#x}")
    nev = data[off(NEV_EXT_LIST):off(NEV_EXT_LIST) + 40]
    if b"NEV" not in nev:
        raise SystemExit("NEV extension list not found")

    entry = function_start(data, ACCEPT_BL)
    entry_callers = callers(data, entry) if entry else []
    report = dict(
        schema="z63.fenestra-prores-parser/v1",
        firmware_sha256=digest,
        accept_site=dict(va=f"{ACCEPT_BL:#x}", word=f"{word:#x}",
                         target=f"{target:#x}", role="FourCC accept BL"),
        accept_test=dict(va=f"{ACCEPT_TEST:#x}", word=f"{test:#x}",
                         role="stock apch comparison"),
        callers=callers(data, ACCEPT_BL),
        containing_function=dict(entry=f"{entry:#x}" if entry else None,
                                 callers=entry_callers),
        nev_extension_table=dict(va=f"{NEV_EXT_LIST:#x}", text=nev.split(b"\0")[0].decode("ascii", "replace")),
        install_rule=dict(
            build_time="do not install: the earlier build-time route deadlocked boot",
            allowed_context="after the boot barrier and UI ready, on the first ProRes lease",
            revert="restore the original BL word and drop the route on lease end or shutdown",
            verification="QEMU boot + settings open + first SET; abort on any timeout",
        ),
        layer="A for preimages/context, open for runtime",
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"PASS parser preimage, test and {len(report['callers'])} callers")


if __name__ == "__main__":
    main()
