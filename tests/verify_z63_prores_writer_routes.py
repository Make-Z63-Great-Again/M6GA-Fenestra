#!/usr/bin/env python3
"""Verify the C2.01 G4 writer route preimages and the generated route words."""
import argparse
import hashlib
import json
import struct
from pathlib import Path

BASE = 0x40160000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
DATA_EXTENT = 0x3D9028
STOCK_SHA = __import__('os').environ.get('FENESTRA_C201_IMAGE_SHA256', "0000000000000000000000000000000000000000000000000000000000000000")
NCTG_POINTER = 0xA02993530
NCTG_STOCK = 0x40707038
SITES = (
    (0x40D22B7C, 0x40D220D4, "fx_z63_prores_type_gate"),
    (0x40CEFD38, 0x40CE5C60, "fx_z63_prores_template_gate"),
)


def off(va):
    if BASE <= va < BASE + DATA_OFFSET:
        return va - BASE
    if DATA_VA <= va < DATA_VA + DATA_EXTENT:
        return va - DATA_VA + DATA_OFFSET
    raise ValueError(f"unmapped VA {va:#x}")


def read_u32(data, va):
    return struct.unpack_from("<I", data, off(va))[0]


def bl_target(word, site):
    if word >> 26 != 0x25:
        raise ValueError(f"not a BL at {site:#x}: {word:#x}")
    immediate = word & 0x03FFFFFF
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return (site + (immediate << 2)) & 0xFFFFFFFFFFFFFFFF


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--firmware", required=True, type=Path)
    parser.add_argument("--port-source", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    data = args.firmware.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != STOCK_SHA:
        raise SystemExit(f"stock EG SHA-256 {digest} != {STOCK_SHA}")
    nctg = struct.unpack_from("<Q", data, off(NCTG_POINTER))[0]
    if nctg != NCTG_STOCK:
        raise SystemExit(f"NCTG pointer preimage {nctg:#x} != {NCTG_STOCK:#x}")

    source = args.port_source.read_text(encoding="ascii")
    routes = []
    for site, target, gate in SITES:
        word = read_u32(data, site)
        actual = bl_target(word, site)
        if actual != target:
            raise SystemExit(f"BL at {site:#x} targets {actual:#x}, expected {target:#x}")
        expected = f".word {site:#x},{word:#x},1,{gate}"
        if expected not in source:
            raise SystemExit(f"generated route missing: {expected}")
        routes.append(dict(site=f"{site:#x}", before=f"{word:#x}",
                           target=f"{target:#x}", gate=gate))

    report = dict(
        schema="z63.fenestra-prores-writer-routes/v1",
        firmware_sha256=digest,
        routes=routes,
        nctg_pointer=dict(address=f"{NCTG_POINTER:#x}", stock=f"{NCTG_STOCK:#x}",
                          installed_by="fx_z63_prores_writer_install"),
        route_table=args.port_source.name,
        enabled="only while a ProRes lease is active and the runtime NCTG pointer equals its preimage",
        per_grade="apch/apcn/apcs/apco; type 0/1/2/3; NCTG 1/0/0/0",
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("PASS writer route preimages and generated route words")


if __name__ == "__main__":
    main()
