#!/usr/bin/env python3
"""Generate a private C2.01 AI layout from the exact stock image and local models."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import struct
import zlib

FW_BASE = 0x40160000
PCNNP_MAGIC = b"PCNNP\x00\x00\x00"
Z8M1_MAGIC = 0x314D385A
Z8M1_VERSION = 1
Z8M1_HDR_BYTES = 64
CMD_HEAD_BYTES = 16
SLOT_MAX_BYTES = 0x180000

# Static C2.01 IPU ROM slot descriptors: (slot, model_id, rom_va).
# Payload offsets, lengths, command heads, and CRCs are read from --firmware.
SLOT_MAP = (
    (0, 700, 0x42230000),
    (1, 740, 0x42420000),
    (2, 744, 0x42540000),
    (3, 750, 0x426C0000),
    (4, 754, 0x427E0000),
)

# Expected user-supplied Z8M1 filenames: (slot, variant, filename).
VARIANT_FILES = (
    (0, 1, "PCNNP700.BIN"),
    (1, 1, "PCNNP740.BIN"),
    (2, 2, "PCNNP744_V2.BIN"),
    (2, 3, "PCNNP744_V3.BIN"),
    (2, 4, "PCNNP744_V3_CAL.BIN"),
    (2, 5, "PCNNP744_V4.BIN"),
    (3, 1, "PCNNP750.BIN"),
    (4, 1, "PCNNP754.BIN"),
)

# Map (slot == 2 bird vs non-bird, variant) -> FxZ63AiSpec CRC field index.
# Fields: (opt_crc, alt_crc, v3_cal_crc, v4_crc)
_BIRD_VARIANT_FIELD = {2: 0, 3: 1, 4: 2, 5: 3}


def _variant_files(models: Path) -> tuple[tuple[int, int, str], ...]:
    # BIRDEXAM is a separate inference stage, never an IPU slot image.
    if not any((models / name).exists() for name in ("BIRDFIND.BIN", "BIRDEXAM.BIN")):
        return VARIANT_FILES
    if any((models / name).exists() for slot, _, name in VARIANT_FILES if slot == 2):
        raise ValueError("do not mix BIRDFIND and legacy bird models")
    return tuple((2, 3, "BIRDFIND.BIN") if slot == 2 else (slot, variant, name)
                 for slot, variant, name in VARIANT_FILES if slot != 2 or variant == 3)


def _crc32(data: bytes) -> int:
    return zlib.crc32(data) & 0xFFFFFFFF


def _read_stock_slots(fw: bytes) -> dict[int, dict[str, object]]:
    profile = json.loads((Path(__file__).resolve().parents[1] / 'targets/z63-c201.json').read_text(encoding='utf-8'))
    if len(fw) != profile['bytes'] or hashlib.sha256(fw).hexdigest() != profile['sha256']:
        raise ValueError('stock image does not match the Z6III C2.01 target profile')
    slots: dict[int, dict[str, object]] = {}
    for slot, model_id, rom_va in SLOT_MAP:
        off = rom_va - FW_BASE
        if off < 0 or off + 0x30 > len(fw):
            raise ValueError(f"slot {slot} (model {model_id}) ROM VA {rom_va:#x} out of range")
        if fw[off:off + 8] != PCNNP_MAGIC:
            raise ValueError(f"slot {slot} (model {model_id}) missing PCNNP header at {rom_va:#x}")
        hoff = struct.unpack_from("<I", fw, off + 0x18)[0]
        plen = struct.unpack_from("<I", fw, off + 0x20)[0]
        if hoff < 0x30 or plen < CMD_HEAD_BYTES or hoff > SLOT_MAX_BYTES or plen > SLOT_MAX_BYTES - hoff:
            raise ValueError(f"slot {slot} (model {model_id}) invalid hoff={hoff:#x} plen={plen:#x}")
        if off + hoff + plen > len(fw):
            raise ValueError(f"slot {slot} (model {model_id}) payload truncated in firmware image")
        payload = fw[off + hoff:off + hoff + plen]
        slots[slot] = {
            "slot": slot,
            "model_id": model_id,
            "rom_va": rom_va,
            "hoff": hoff,
            "plen": plen,
            "stock_crc": _crc32(payload),
            "cmd_head": payload[:CMD_HEAD_BYTES],
        }
    return slots


def _inspect_z8m1(path: Path, spec: dict[str, object]) -> tuple[int, int]:
    if path.stat().st_size != Z8M1_HDR_BYTES + spec["plen"]:
        raise ValueError(f"{path.name}: unexpected file size")
    data = path.read_bytes()
    if len(data) < Z8M1_HDR_BYTES:
        raise ValueError(f"{path.name}: file smaller than {Z8M1_HDR_BYTES}-byte Z8M1 header")
    hdr = data[:Z8M1_HDR_BYTES]
    magic, version = struct.unpack_from("<II", hdr, 0)
    if magic != Z8M1_MAGIC or version != Z8M1_VERSION:
        raise ValueError(f"{path.name}: unexpected Z8M1 magic/version ({magic:#x}/{version})")
    hdr_crc_stored = struct.unpack_from("<I", hdr, 0x3C)[0]
    if _crc32(hdr[:0x3C]) != hdr_crc_stored:
        raise ValueError(f"{path.name}: Z8M1 header CRC-32 mismatch")
    if struct.unpack_from("<I", hdr, 8)[0] != (5, 6, 0, 7, 4)[spec["slot"]]:
        raise ValueError(f"{path.name}: unexpected Z8M1 subject for slot {spec['slot']}")
    plen = struct.unpack_from("<I", hdr, 0x10)[0]
    expected_crc = struct.unpack_from("<I", hdr, 0x14)[0]
    hoff = struct.unpack_from("<I", hdr, 0x1C)[0]
    model_ver = struct.unpack_from("<I", hdr, 0x20)[0]
    if hoff != spec["hoff"] or plen != spec["plen"]:
        raise ValueError(
            f"{path.name}: hoff/plen ({hoff:#x}/{plen:#x}) != firmware "
            f"({spec['hoff']:#x}/{spec['plen']:#x})"
        )
    payload = data[Z8M1_HDR_BYTES:]
    if len(payload) != plen:
        raise ValueError(f"{path.name}: payload length {len(payload)} != header {plen}")
    if payload[:CMD_HEAD_BYTES] != spec["cmd_head"]:
        raise ValueError(f"{path.name}: command prefix does not match stock slot {spec['slot']}")
    actual_crc = _crc32(payload)
    if actual_crc != expected_crc:
        raise ValueError(f"{path.name}: payload CRC-32 {actual_crc:#x} != header {expected_crc:#x}")
    return model_ver, actual_crc


def _render_header(
    slots: dict[int, dict[str, object]],
    variants: list[tuple[int, int, int, int, str, str]],
) -> str:
    crc_fields: dict[int, list[int]] = {slot: [0, 0, 0, 0] for slot in slots}
    for slot, variant, _ver, crc, _name, _legacy in variants:
        if slot == 2:
            idx = _BIRD_VARIANT_FIELD.get(variant)
            if idx is not None:
                crc_fields[slot][idx] = crc
        elif variant == 1:
            crc_fields[slot][0] = crc

    lines = [
        "/* Generated locally by host/z63_ai_layout.py; do not commit. */",
        "static const FxZ63AiSpec k_ai_specs[FX_Z63_AI_SLOT_COUNT] = {",
    ]
    for slot in range(len(SLOT_MAP)):
        s = slots[slot]
        c0, c1, c2, c3 = crc_fields[slot]
        lines.append(
            f"    {{UINT64_C({s['rom_va']:#x}), {slot}u, {s['model_id']}u, "
            f"{s['hoff']:#x}u, {s['plen']:#x}u, {s['stock_crc']:#x}u, "
            f"{c0:#x}u, {c1:#x}u, {c2:#x}u, {c3:#x}u, 0u}},"
        )
    lines.append("};")
    lines.append("static const AiVariantFile k_ai_variant_files[] = {")
    for slot, variant, version, crc, name, legacy in variants:
        lines.append(f'    {{{slot}u, {variant}u, {version}u, {crc:#x}u, "{name}", "{legacy}"}},')
    lines.append("};")
    return "\n".join(lines) + "\n"


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("header", type=Path)
    ap.add_argument("--firmware", type=Path, default=os.getenv("FENESTRA_Z63_ORIGINAL"))
    ap.add_argument("--models-dir", type=Path, default=os.getenv("FENESTRA_AI_MODELS_DIR"))
    args = ap.parse_args()
    if not args.firmware or not args.models_dir:
        ap.error("set FENESTRA_Z63_ORIGINAL and FENESTRA_AI_MODELS_DIR to verified local inputs")
    if args.header.name != "ai_models_layout.h":
        ap.error("expected an ai_models_layout.h output in a local build directory")
    try:
        slots = _read_stock_slots(args.firmware.read_bytes())
        variants = []
        files = _variant_files(args.models_dir)
        for slot, variant, filename in files:
            version, crc = _inspect_z8m1(args.models_dir / filename, slots[slot])
            model_id = slots[slot]["model_id"]
            expected = (2, 3, 3, 4)[variant - 2] if slot == 2 else model_id
            if version != expected or not crc or crc == slots[slot]["stock_crc"]:
                raise ValueError(f"{filename}: unexpected model version or payload")
            legacy = f"TEST{model_id}.BIN" if files == VARIANT_FILES else ""
            variants.append((slot, variant, version, crc, filename, legacy))
        args.header.parent.mkdir(parents=True, exist_ok=True)
        args.header.write_text(_render_header(slots, variants), encoding="ascii")
    except (ValueError, OSError) as exc:
        ap.error(str(exc))


if __name__ == "__main__":
    main()
