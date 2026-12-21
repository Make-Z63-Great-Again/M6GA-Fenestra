#!/usr/bin/env python3
"""Emit the local C2.01 IPU model spec table for the AI model plugin.

The generated header is a build artifact and is never committed to M6GA-Plugins.
"""
from __future__ import annotations
import argparse
from pathlib import Path
import z63_c6_preimages as c6


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("header", type=Path)
    args = ap.parse_args()
    files = {(slot, variant): (version, crc, name)
             for slot, variant, version, crc, name, _sha in c6.YCX81_MODELS}
    lines = [
        "/* Generated locally by host/z63_ai_layout.py; do not commit. */",
        "static const FxZ63AiSpec k_ai_specs[FX_Z63_AI_SLOT_COUNT] = {",
    ]
    for slot, model, hoff, plen, stock, rom in c6.STOCK_MODELS:
        def crc(variant: int) -> int:
            item = files.get((slot, variant))
            return item[1] if item else 0
        bird = slot == 2
        lines.append(
            "    {UINT64_C(0x%x), %du, %du, 0x%xu, 0x%xu, 0x%xu, 0x%xu, 0x%xu, 0x%xu, 0x%xu, 0},"
            % (rom, slot, model, hoff, plen, stock,
               crc(2) if bird else crc(1),
               crc(3) if bird else 0, crc(4) if bird else 0, crc(5) if bird else 0))
    lines += ["};", "static const AiVariantFile k_ai_variant_files[] = {"]
    for slot, variant, version, crc, name, _sha in c6.YCX81_MODELS:
        model = c6.STOCK_MODELS[slot][1]
        lines.append(
            '    {%du, %du, %du, 0x%xu, "%s", "TEST%u.BIN"},'
            % (slot, variant, version, crc, name, model))
    lines.append("};")
    args.header.parent.mkdir(parents=True, exist_ok=True)
    args.header.write_text("\n".join(lines) + "\n", encoding="ascii")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
