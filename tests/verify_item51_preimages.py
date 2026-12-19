"""Independently verify the Item 51 hooks and tables against a C2.01 EG."""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_item51_preimages as item51  # noqa: E402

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
        rows = item51.validate(original)
    except ValueError as error:
        errors.append(str(error))

    if not errors:
        md = Cs(CS_ARCH_ARM64, CS_MODE_ARM) if Cs is not None else None

        def word(address):
            return struct.unpack_from("<I", original, item51.offset(address))[0]

        def disasm(address, size):
            start = item51.offset(address)
            return list(md.disasm(original[start:start + size], address)) if md else []

        for name, site, expected, target, link in item51.SITES:
            actual = word(site)
            if actual != expected:
                errors.append(f"{name}: word {actual:#010x} != {expected:#010x}")
            if target is not None:
                if md is None:
                    errors.append(f"{name}: Capstone is required for disassembly")
                    continue
                instruction = next(md.disasm(original[item51.offset(site):item51.offset(site) + 4], site), None)
                if instruction is None or instruction.mnemonic not in (("bl",) if link else ("b",)):
                    errors.append(f"{name}: expected {'BL' if link else 'B'}")
                if item51.branch_target(actual, site) != target:
                    errors.append(f"{name}: branch target differs")

        if md is not None:
            window = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x411894D8, 0x64))
            for offset in (0, 2, 4, 6):
                if f"strh" not in window or f"[x3, #{offset}]" not in window and offset:
                    errors.append(f"window leaf: missing rect store +{offset}")
                if offset == 0 and "strh" not in window:
                    errors.append("window leaf: no rectangle output")
            af = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40394E88, 0xC4))
            if "ldrh" not in af or "[x1, #2]" not in af or "[x2, #2]" not in af:
                errors.append("AF leaf: centre/size offsets changed")
            touch = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x4045C1FC, 0x260))
            if "[x19, #2]" not in touch or "bl #0x403a4bf0" not in touch:
                errors.append("touch leaf: point or GUI refresh changed")
            lit = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x41188EC0, 0xC0))
            if "0x44b1" not in lit or "[x19, #2]" not in lit:
                errors.append("lit leaf: inset table or point layout changed")
            budget = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40E67D0C, 0x2E0))
            if "#0xb8" not in budget or "#0x88" not in budget:
                errors.append("N-RAW budget: factor or result offset changed")
            h265 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402FBF00, 0xD0))
            if "0x42ac" not in h265 or "0x24" not in h265:
                errors.append("H.265 selector: table/row stride changed")
            rate = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402FF230, 0x110))
            if "#0x752" not in rate or "#0x320" not in rate or "#0x190" not in rate:
                errors.append("H.265 rate rule: divisor thresholds changed")
            opener = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x403BE714, 0x34))
            if "str x30, [sp, #-0x10]!" not in opener or "bl #0x403be748" not in opener or \
                    "b #0x40403ad0" not in opener:
                errors.append("menu open stub: submit sequence changed")
            pages = {
                0x10A: (0x452F5F10, 0x10A0002, 0xA028CAE10, 0xA028F55E0),
                0x193: (0x452F9270, 0x1930002, 0xA028C1F40, 0xA028F6CB0),
            }
            for page, (address, identity, descriptor, callbacks) in pages.items():
                words = struct.unpack_from("<12Q", original, item51.offset(address))
                if words[0] != identity or words[5] != callbacks or words[10] != descriptor:
                    errors.append(f"menu page {page:#x}: template linkage changed")
            video_iso = struct.unpack_from("<11I", original, item51.offset(0x43CB3868 + 19 * 44))
            if video_iso[0] != 876 or video_iso[6] != 0x3006:
                errors.append("video page: High ISO NR row anchor changed")
            monitor_va = struct.unpack_from("<11I", original, item51.offset(0x43B486F0 + 88 * 44))
            if monitor_va[0] != 1512 or monitor_va[6] != 0x33D1:
                errors.append("monitor page: View Assist row anchor changed")
            frame = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40F10ED0, 0x44))
            if "[x19, #0x5c0]" not in frame or "[x19, #0x5bc]" not in frame or \
                    "[x20, #0x70]" not in frame or "bl #0x40f1d988" not in frame:
                errors.append("N-Log NR frame builder: NR field/offset changed")
            tdnr = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x41135278, 0x58))
            if "0x4427" not in tdnr or "[x8, #0xa0]" not in tdnr or \
                    "ldr x11, [x13, w11, uxtw #3]" not in tdnr:
                errors.append("N-Log NR TDNR level table selection changed")
            va_key = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40665E58, 0x50))
            if "mov w0, #0x1862" not in va_key or "movk w0, #0x600, lsl #16" not in va_key:
                errors.append("View Assist setting key consumer changed")
            r115 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x403B0394, 0x10))
            if "bl #0x403ffcd0" not in r115 or "cmp w0, #2" not in r115 or \
                    "cset w0, eq" not in r115:
                errors.append("N-Log NR reason-115 gate changed")
            reason115 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x403B0328, 0x80))
            for fragment in ("#0xf06", "#0x600", "orr w0, w19, #0x38",
                             "add w0, w19, #0x37", "#0xf4c", "orr w0, w8, #1"):
                if fragment not in reason115:
                    errors.append(f"N-Log NR reason-115 file-type interlock changed: {fragment}")
            if original[item51.offset(0x42B7E774):item51.offset(0x42B7E774) + 4] != bytes((10, 0, 4, 8)):
                errors.append("N-Log NR reason-115 N-RAW/R3D dispatch table changed")
            stock_level = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40F0C1D8, 8))
            if "b #0x40f0bc8c" not in stock_level:
                errors.append("N-Log NR stock level getter target changed")
            stock_frame = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40F1D988, 0x30))
            if "cbz x0" not in stock_frame or "str x30, [sp, #-0x30]!" not in stock_frame:
                errors.append("N-Log NR stock frame builder prologue changed")
            level = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x40F10EC8, 0x4C))
            if "add w8, w21, #0x201" not in level or \
                    level.count("bl #0x40f0c1d8") != 2 or "[x20, #0x70]" not in level:
                errors.append("N-Log NR level key derivation changed")
            va_matrix = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D8EE4, 0x10))
            if "mov x8, #0x4e28" not in va_matrix or "ldr x9, [x19]" not in va_matrix:
                errors.append("View Assist matrix join point layout changed")
            # Both stock families must converge on the hooked join: dev 0/1
            # via 0x402D8E90 and dev 2/3 via 0x402D8F7C.
            va_dev01 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D8E90, 0x4))
            if "b #0x402d8edc" not in va_dev01:
                errors.append("View Assist matrix dev-0/1 path no longer joins the hook")
            va_dev23 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D8F7C, 0x4))
            if "b #0x402d8ed0" not in va_dev23:
                errors.append("View Assist matrix dev-2/3 path no longer joins the hook")
            va_curve = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D9078, 0x10))
            if "ldr x21, [x9]" not in va_curve:
                errors.append("View Assist curve join point layout changed")
            va_curve01 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D9000, 0x4))
            if "b #0x402d9078" not in va_curve01:
                errors.append("View Assist curve dev-0/1 path no longer joins the hook")
            va_curve23 = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D91D0, 0x4))
            if "b #0x402d9060" not in va_curve23:
                errors.append("View Assist curve dev-2/3 path no longer joins the hook")
            va_cache = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D50B4, 0x24))
            if "ldrb w10, [x9, #3]" not in va_cache or \
                    "ldrb w9, [x9]" not in va_cache or "cmp w10, w9" not in va_cache:
                errors.append("View Assist LUT cache index compare changed")
            va_store = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(0x402D5128, 0x34))
            if "strb w13, [x8, #3]" not in va_store:
                errors.append("View Assist LUT cache store changed")

            def expect(address, mnemonic, op_fragment):
                instruction = next(md.disasm(original[item51.offset(address):
                                                     item51.offset(address) + 4], address), None)
                if instruction is None or instruction.mnemonic != mnemonic or \
                        op_fragment not in instruction.op_str:
                    errors.append(f"blacklevel: {address:#x} is not {mnemonic} {op_fragment}")

            expect(0x4116D2C0, "mov", "#0x57f0")
            expect(0x4116D2C8, "movk", "#0x4ce, lsl #16")
            expect(0x4116D2D0, "movk", "#0xa, lsl #32")
            expect(0x4116D2C4, "mov", "#0xf6d0")
            expect(0x4116D2DC, "movk", "#0x11, lsl #16")
            expect(0x4116D2CC, "mov", "#0xf810")
            expect(0x4116D2E0, "movk", "#0x11, lsl #16")
            expect(0x4116A4E8, "mov", "#0x5651")
            expect(0x4116A4F0, "movk", "#0x4ce, lsl #16")
            expect(0x4116A4F8, "movk", "#0xa, lsl #32")
            expect(0x4116A6A4, "mov", "#0x57b8")
            expect(0x4116A6A8, "movk", "#0x4ce, lsl #16")
            expect(0x4116A6AC, "movk", "#0xa, lsl #32")
            expect(0x4116A6B8, "cmp", "#2")
            expect(0x4116A6C0, "cmp", "#1")
            expect(0x4116A514, "mov", "#0x3f90")
            expect(0x4116A518, "movk", "#0x2b0, lsl #16")
            expect(0x4116A51C, "movk", "#0xa, lsl #32")
            expect(0x4116A524, "ldr", "[x19]")
            expect(0x4116A528, "ldrb", "[x19, #0x181]")
            expect(0x4116A530, "cmp", "#6")
            expect(0x41169B18, "mov", "#0x3f90")
            expect(0x41169B20, "movk", "#0x2b0, lsl #16")
            expect(0x41169B24, "movk", "#0xa, lsl #32")
            expect(0x41169C98, "ldr", "[x21, #0x74]")
            expect(0x41169CA0, "cmp", "#1")
            expect(0x41169E74, "mov", "#0x4118")
            expect(0x41169E78, "movk", "#0x2b0, lsl #16")
            expect(0x41169E7C, "movk", "#0xa, lsl #32")
            expect(0x41169E84, "ldrb", "[x10]")
            expect(0x41169E94, "orr", "#4")
            expect(0x4116A0CC, "mov", "#1")
            expect(0x4116A0D0, "mov", "w1, w19")
            expect(0x4116D57C, "ldrh", "[x1]")
            expect(0x4116B2A0, "mov", "#9")
            expect(0x4053B138, "mov", "w1, #0x3487")
            expect(0x4053B14C, "mov", "w2, #1")
            expect(0x4053B150, "bl", "")
            expect(0x4053D680, "mov", "w1, #0x3487")
            expect(0x4053D684, "mov", "w2, #0x4dc0")
            expect(0x4054B924, "mov", "#0x193")
            expect(0x4054B928, "mov", "#2")
            expect(0x405A82DC, "mov", "#0xaade")
            expect(0x405A82E4, "movk", "#0x284, lsl #16")
            expect(0x405A82EC, "movk", "#0xa, lsl #32")
            expect(0x405A832C, "umaddl", "x8, w8, w10, x9")
            if item51.branch_target(word(0x41167BCC), 0x41167BCC) != 0x4116D0B8 or \
                    item51.branch_target(word(0x41168780), 0x41168780) != 0x4116D0B8 or \
                    item51.branch_target(word(0x4116B2AC), 0x4116B2AC) != 0x4116D0B8:
                errors.append("blacklevel: sensor type-9 dispatch target changed")
            if item51.branch_target(word(0x4116D294), 0x4116D294) != 0x4116D4DC:
                errors.append("blacklevel: type-7 gain tail changed")
            if item51.branch_target(word(0x4116A0D4), 0x4116A0D4) != 0x41169AC0:
                errors.append("blacklevel: exposure publish call changed")
            if item51.branch_target(word(0x40F3F858), 0x40F3F858) != 0x4116A4E0:
                errors.append("blacklevel: periodic pass call changed")

            def expect(address, mnemonic, op_fragment):
                instruction = next(md.disasm(
                    original[item51.offset(address):item51.offset(address) + 4],
                    address), None)
                if instruction is None or instruction.mnemonic != mnemonic or \
                        op_fragment not in instruction.op_str:
                    errors.append(
                        f"AF overlay: {address:#x} is not {mnemonic} {op_fragment}")

            expect(0x4061DBC0, "mov", "#0x58d")
            expect(0x4061DBC4, "movk", "#0x600, lsl #16")
            expect(0x4061DBC8, "bl", "#0x403ffcd0")
            expect(0x4061DBD4, "mov", "#0xb544")
            expect(0x4061DC84, "mov", "#0x58d")
            expect(0x4061DC94, "b", "#0x403ffcd4")
            expect(0x4061D21C, "mov", "#0x56d")
            expect(0x4061D228, "mov", "w0, w21")
            expect(0x4061D268, "add", "w21, #0x21")
            expect(0x4061D400, "movk", "#0x56d")
            expect(0x4061D408, "movk", "#0x58e, lsl #32")
            expect(0x4061D430, "mov", "#-0x2d85")
            expect(0x4061D45C, "mov", "#0x56d")
            expect(0x4047CA0C, "bl", "#0x403ffcd0")
            expect(0x4047CA10, "sub", "w23, w20, #0x21")
            expect(0x4047CA24, "sub", "w8, w0, #1")
            expect(0x4047CA2C, "b.hi", "#0x4047ccc4")
            expect(0x4047CA6C, "bl", "#0x40509bdc")
            expect(0x404B0A40, "bl", "#0x403ffcd0")
            expect(0x404B0A44, "sub", "w23, w20, #0x21")
            expect(0x404B0A58, "sub", "w8, w0, #1")
            expect(0x404B0A60, "b.hi", "#0x404b0d14")
            expect(0x404B0A9C, "bl", "#0x40509bdc")
            expect(0x40509CC0, "mov", "#0x56d")
            expect(0x40509E20, "mov", "#0x56d")
            expect(0x40509E2C, "bl", "#0x40509a94")
            expect(0x403B42BC, "mov", "#0x56c")
            expect(0x403B42E8, "cmp", "#2")
            expect(0x403B4308, "cmp", "#1")
            expect(0x403B6A38, "mov", "#0x58d")
            expect(0x403B6A44, "cmp", "#0")
            if item51.branch_target(word(0x4047CA6C), 0x4047CA6C) != 0x40509BDC or \
                    item51.branch_target(word(0x404B0A9C), 0x404B0A9C) != 0x40509BDC:
                errors.append("AF overlay: detection gate context call changed")
            if item51.branch_target(word(0x4061DC94), 0x4061DC94) != 0x403FFCD4:
                errors.append("AF subject menu: setting writer tail changed")
            for site, value in ((0x40613434, 0), (0x40613444, 2), (0x40613454, 8),
                                (0x40613464, 1), (0x40613484, 4)):
                code = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(site, 16))
                store = "mov w1, wzr" if value == 0 else f"mov w1, #{value}"
                if ("#0x501" not in code or "#0x700" not in code or
                        store not in code or "#0x403ffcd4" not in code):
                    errors.append(f"photo image-area callback {site:#x} changed")
            for site, value in ((0x406259E8, 0), (0x406259F8, 1)):
                code = " ; ".join(f"{i.mnemonic} {i.op_str}" for i in disasm(site, 16))
                store = "mov w1, wzr" if value == 0 else f"mov w1, #{value}"
                if ("#0x593" not in code or "#0x700" not in code or
                        store not in code or "#0x403ffcd4" not in code):
                    errors.append(f"photo tone callback {site:#x} changed")
            area_enter = " ; ".join(f"{i.mnemonic} {i.op_str}"
                                    for i in disasm(0x406087A0, 0xA0))
            if ("#0x501" not in area_enter or "cmp w0, #8" not in area_enter or
                    "cmp w0, #4" not in area_enter or "cmp w0, #1" not in area_enter):
                errors.append("photo image-area enter callback changed")
            for target in ("#0x403ffcd0", "#0x403c07b8", "#0x403c2f78",
                           "#0x403bf168", "#0x403c0f8c", "#0x403c0ffc",
                           "#0x2c5a", "#0x2ccf", "#0x2a28", "#0x2c5b"):
                if target not in area_enter:
                    errors.append(f"photo image-area enter: missing {target}")

        table = item51.offset(0x42AC02FC)
        eligible = []
        eight_k = []
        for index in range(61):
            raw = struct.unpack_from("<9I", original, table + index * 36)
            flags, shape, height, _rn, _rd, _x, _y, bps, _z = raw
            if index >= 13 and flags == 1:
                local = (index - 13) % 24
                if 5 <= local <= 7:
                    eight_k.append(index)
                else:
                    eligible.append((index, shape >> 16, height, shape & 0xffff, bps))
        if len(eligible) != 42 or eight_k != [18, 19, 20, 42, 43, 44]:
            errors.append("H.265 table: eligible/8K row set changed")
        if any(not bps for _i, _w, _h, _d, bps in eligible):
            errors.append("H.265 table: zero target bitrate")

    report = {
        "schema": "fenestra.z63-item51-preimages/v1",
        "original": str(args.original),
        "bytes": len(original),
        "sha256": hashlib.sha256(original).hexdigest().upper(),
        "base": item51.BASE,
        "windows": [
            {"name": name, "address": f"{address:#x}", "bytes": size,
             "flags": item51.window_flags(address, size),
             "sha256": digest.hex().upper()}
            for name, address, size, digest in rows
        ],
        "audit": item51.audit_ranges(),
        "sites": [
            {"name": name, "site": f"{site:#x}", "word": f"{expected:#010x}",
             "target": f"{target:#x}" if target is not None else None, "link": link}
            for name, site, expected, target, link in item51.SITES
        ],
        "errors": errors,
        "passed": not errors,
    }
    text = json.dumps(report, indent=2)
    if args.json:
        args.json.write_text(text + "\n", encoding="utf-8")
    print(json.dumps({"passed": report["passed"], "windows": len(rows),
                      "sites": len(item51.SITES), "errors": errors[:8],
                      "sha256": report["sha256"]}))
    return 0 if report["passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
