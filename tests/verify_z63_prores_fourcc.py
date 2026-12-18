#!/usr/bin/env python3
"""Read-only C2.01 ProRes grade/FourCC consistency check.

Verifies the stock menu rows, confirm events and MOV sample description against
the exact C2.01 EG, and checks the external AGPL G4 writer facts without
linking or copying that source into this tree.
"""
import argparse
import hashlib
import json
import re
import struct
from pathlib import Path

BASE = 0x40160000
DATA_VA = 0xA02808000
DATA_OFFSET = 0x5095000
DATA_EXTENT = 0x3D9028
STOCK_SHA = __import__('os').environ.get('FENESTRA_C201_IMAGE_SHA256', "0000000000000000000000000000000000000000000000000000000000000000")

FT_ROWS, FT_EVENTS, FT_COUNT = 0x43CB5B80, 0x43CB5D38, 10
TONE_ROWS, TONE_EVENTS, TONE_COUNT = 0x43CB5F64, 0x43CB60F0, 9
TEMPLATE, TEMPLATE_LEN = 0x42B7145A, 0x56
ACCEPT_BL, ACCEPT_TEST = 0x40CEB2C0, 0x40CEB330
TYPE_BL, TYPE_TARGET = 0x40D22B7C, 0x40D220D4
TYPE_STORE = 0x40D22AE4
SAMPLEDESC_BL, SAMPLEDESC_TARGET = 0x40CEFD38, 0x40CE5C60
PRORES_COPY = 0x40D223B4
GRADE_FOURCC = {0: "apch", 1: "apcn", 2: "apcs", 3: "apco"}


def off(va):
    if BASE <= va < BASE + DATA_OFFSET:
        return va - BASE
    if DATA_VA <= va < DATA_VA + DATA_EXTENT:
        return va - DATA_VA + DATA_OFFSET
    raise ValueError(f"unmapped VA {va:#x}")


def read_u32(data, va):
    return struct.unpack_from("<I", data, off(va))[0]


def event_table(data, pointer):
    rows = []
    for i in range(32):
        row = struct.unpack_from("<4Q", data, off(pointer) + 32 * i)
        rows.append(row)
        if row[0] == 1010:
            return rows
    raise ValueError(f"unterminated event table {pointer:#x}")


def bl_target(insn, pc):
    if insn >> 26 != 0x25:
        raise ValueError(f"not a BL at {pc:#x}: {insn:#x}")
    imm = insn & 0x03FFFFFF
    if imm & 0x02000000:
        imm -= 0x04000000
    return (pc + (imm << 2)) & 0xFFFFFFFFFFFFFFFF


def parse_writer(path):
    text = Path(path).read_text(encoding="utf-8")
    fourcc = {}
    for name in ("HQ", "422", "LT", "PROXY"):
        match = re.search(rf"#define FOURCC_{name}\s+0x([0-9a-fA-F]+)u", text)
        if not match:
            raise ValueError(f"missing FOURCC_{name}")
        fourcc[name.lower()] = int(match.group(1), 16).to_bytes(4, "big").decode("ascii")
    grade_order = re.search(r"case FOURCC_HQ:grade=0;break;\s*"
                            r"case FOURCC_422:grade=1;break;\s*"
                            r"case FOURCC_LT:grade=2;break;\s*"
                            r"case FOURCC_PROXY:grade=3;break;", text)
    if not grade_order:
        raise ValueError("writer grade order differs")
    rates = re.search(r"rate_num\[4\]=\{([^}]+)\}", text)
    names = re.search(r"names\[4\]\[23\]=\{([^}]+)\}", text)
    if not rates or not names:
        raise ValueError("writer rate/name table missing")
    return dict(fourcc=fourcc,
                rate_numerators=[int(v) for v in rates.group(1).split(",")],
                names=re.findall(r'"([^"]+)"', names.group(1)))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--firmware", required=True, type=Path)
    parser.add_argument("--prores-source", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    data = args.firmware.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != STOCK_SHA:
        raise SystemExit(f"stock EG SHA-256 {digest} != {STOCK_SHA}")

    ft_ids = [struct.unpack_from("<11I", data, off(FT_ROWS) + 44 * i)[6] for i in range(FT_COUNT)]
    if ft_ids[3] != 0x31B9:
        raise SystemExit(f"ProRes HQ row differs: {ft_ids[3]:#x}")
    ft_events = struct.unpack_from(f"<{FT_COUNT}Q", data, off(FT_EVENTS))
    confirms = {event: (handler, page) for event, handler, _guard, page in event_table(data, ft_events[3])}
    if confirms.get(0x2B3) != (0x403C2C5C, 0x117):
        raise SystemExit(f"ProRes Tone confirm differs: {confirms.get(0x2B3)}")
    if confirms.get(0x2B8) != (0x40590708, 0x713) or confirms.get(0x2DB) != (0x40590708, 0x713):
        raise SystemExit("ProRes directory confirm differs")

    tone_ids = [struct.unpack_from("<11I", data, off(TONE_ROWS) + 44 * i)[6] for i in range(TONE_COUNT)]
    if tone_ids[4:6] != [0x30FB, 0x30FC]:
        raise SystemExit(f"Tone SDR/N-Log rows differ: {tone_ids[4:6]}")

    template = data[off(TEMPLATE):off(TEMPLATE) + TEMPLATE_LEN]
    if template[4:8] != b"apch" or template[50] != 19 or template[51:70] != b"Apple ProRes 422 HQ":
        raise SystemExit("stock ProRes sample description differs")
    target = bl_target(read_u32(data, ACCEPT_BL), ACCEPT_BL)
    if target != 0x40CE5E04:
        raise SystemExit(f"FourCC reader BL target {target:#x}")
    accept_test = read_u32(data, ACCEPT_TEST)
    if accept_test != 0x528C6D08:
        raise SystemExit(f"stock accept test differs: {accept_test:#x}")
    type_target = bl_target(read_u32(data, TYPE_BL), TYPE_BL)
    if type_target != TYPE_TARGET:
        raise SystemExit(f"start-block type BL target {type_target:#x}")
    sample_target = bl_target(read_u32(data, SAMPLEDESC_BL), SAMPLEDESC_BL)
    if sample_target != SAMPLEDESC_TARGET:
        raise SystemExit(f"sample-description BL target {sample_target:#x}")
    type_store = read_u32(data, TYPE_STORE)

    writer = parse_writer(args.prores_source)
    if writer["fourcc"] != {"hq": "apch", "422": "apcn", "lt": "apcs", "proxy": "apco"}:
        raise SystemExit(f"writer FourCC table differs: {writer['fourcc']}")
    if writer["rate_numerators"] != [220, 147, 102, 45]:
        raise SystemExit(f"writer rate table differs: {writer['rate_numerators']}")
    if writer["names"] != ["Apple ProRes 422 HQ", "Apple ProRes 422",
                           "Apple ProRes 422 LT", "Apple ProRes 422 Proxy"]:
        raise SystemExit(f"writer name table differs: {writer['names']}")
    writer_text = Path(args.prores_source).read_text(encoding="utf-8")
    for needle in ("#define TYPE_OUT    0xa03324df4ull",
                   "#define TEMPLATE     0x42b7145aull",
                   "o[0xa8]=1", "b[7]=(u8)(g==1?'n':g==2?'s':'o')",
                   "b[50]=(u8)(g==1?16:g==2?19:22)",
                   "out=value==0&&g>=1&&g<=3?0x100u|g:0"):
        if needle not in writer_text:
            raise SystemExit(f"writer rule missing: {needle}")

    grade_table = []
    for grade, fourcc in GRADE_FOURCC.items():
        edited = bytearray(template)
        if grade:
            edited[7] = ord(fourcc[3])
            name = writer["names"][grade].encode("ascii")
            edited[50] = len(name)
            edited[51:82] = name + bytes(31 - len(name))
        grade_table.append(dict(
            grade=grade, fourcc=fourcc,
            sample_description_sha256=hashlib.sha256(bytes(edited)).hexdigest(),
            sample_name=writer["names"][grade],
            name_length=edited[50],
            start_block_type=0 if grade == 0 else grade,
            nctg_class=1 if grade == 0 else 0,
            rate_numerator=writer["rate_numerators"][grade]))

    report = dict(
        schema="z63.fenestra-prores-fourcc/v1",
        firmware_sha256=digest,
        stock_file_type_row=dict(index=3, item=f"{ft_ids[3]:#x}", events={
            f"{event:#x}": dict(handler=f"{handler:#x}", page=f"{page:#x}")
            for event, (handler, page) in sorted(confirms.items())}),
        tone_rows=dict(sdr=f"{tone_ids[4]:#x}", nlog=f"{tone_ids[5]:#x}"),
        sample_description=dict(
            address=f"{TEMPLATE:#x}", fourcc=template[4:8].decode("ascii"),
            name_length=template[50], name=template[51:70].decode("ascii")),
        stock_fourcc_reader=dict(bl=f"{ACCEPT_BL:#x}", target=f"{target:#x}",
                                 accept_test=f"{accept_test:#x}",
                                 accepted_fourcc="apch"),
        writer_entries=dict(
            fourcc_parser=dict(bl=f"{ACCEPT_BL:#x}", target=f"{target:#x}"),
            start_block_type=dict(bl=f"{TYPE_BL:#x}", target=f"{type_target:#x}",
                                  store=f"{TYPE_STORE:#x}", store_word=f"{type_store:#x}",
                                  output_word="0xa03324df4"),
            sample_description=dict(bl=f"{SAMPLEDESC_BL:#x}", target=f"{sample_target:#x}",
                                    template=f"{TEMPLATE:#x}", length=TEMPLATE_LEN),
            nctg_class=dict(rule="file type 4 and class 0 -> 1 only for HQ",
                            source="z63h_nctg_class_g4"),
            rate_copy=dict(after=f"{PRORES_COPY:#x}")),
        grade_fourcc={str(k): v for k, v in GRADE_FOURCC.items()},
        grade_table=grade_table,
        writer_facts=writer,
        port_writer_hooks="not linked",
        enabled_grades=[0],
        gated_grades=[1, 2, 3],
        next="Port the G4 start-block type, MOV sample-description and NCTG class hooks, then require a recorded clip per grade.",
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"PASS grade/FourCC consistency: {json.dumps(report['grade_fourcc'])}")


if __name__ == "__main__":
    main()
