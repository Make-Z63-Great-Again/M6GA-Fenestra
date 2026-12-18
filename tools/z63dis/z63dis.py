"""Static AArch64 helpers for the Z6III C2.01 EL1 application image (<stock-image.bin>).

File offset == VA - 0x40160000 for the whole image. Nothing here runs firmware.
"""
import bisect
import struct

import capstone

BASE = 0x40160000
STOCK_SHA256 = __import__('os').environ.get('FENESTRA_C201_IMAGE_SHA256', '0000000000000000000000000000000000000000000000000000000000000000')

md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_LITTLE_ENDIAN)
md.detail = True


def load(path):
    return open(path, 'rb').read()


def u32(data, va):
    return struct.unpack_from('<I', data, va - BASE)[0]


def u64(data, va):
    return struct.unpack_from('<Q', data, va - BASE)[0]


def disasm(data, va, count=40):
    out = []
    for ins in md.disasm(data[va - BASE:va - BASE + count * 4], va):
        out.append(ins)
    return out


def show(data, va, count=40):
    lines = []
    for ins in disasm(data, va, count):
        raw = int.from_bytes(ins.bytes, 'little')
        lines.append('%08x  %08x  %-8s %s' % (ins.address, raw, ins.mnemonic, ins.op_str))
    return '\n'.join(lines)


def bl_target(word, site):
    if word >> 26 != 0x25:
        return None
    imm = word & 0x03ffffff
    if imm & 0x02000000:
        imm -= 0x04000000
    return (site + (imm << 2)) & 0xffffffff


def b_target(word, site):
    if word >> 26 != 0x05:
        return None
    imm = word & 0x03ffffff
    if imm & 0x02000000:
        imm -= 0x04000000
    return (site + (imm << 2)) & 0xffffffff


def code_xrefs_to(data, target, start=0x40160000, end=None):
    """BL/B instructions whose destination is `target`."""
    end = end or BASE + len(data)
    words_start = start - BASE
    n = (end - start) // 4
    words = struct.unpack_from('<%dI' % n, data, words_start)
    hits = []
    for idx, w in enumerate(words):
        top = w >> 26
        if top == 0x25:
            t = bl_target(w, start + idx * 4)
        elif top == 0x05:
            t = b_target(w, start + idx * 4)
        else:
            continue
        if t == target:
            hits.append((start + idx * 4, 'BL' if top == 0x25 else 'B'))
    return hits


def adrp_refs_to(data, lo, hi, start=0x40160000, end=None):
    """ADRP (+ADD/LDR within 12 instructions) resolving into [lo, hi]."""
    end = end or BASE + len(data)
    n = (end - start) // 4
    words = struct.unpack_from('<%dI' % n, data, start - BASE)
    pages = {p for p in range(lo & ~0xfff, (hi & ~0xfff) + 0x1000, 0x1000)}
    hits = []
    for idx, w in enumerate(words):
        if (w & 0x9f000000) != 0x90000000:
            continue
        immlo = (w >> 29) & 3
        immhi = (w >> 5) & 0x7ffff
        imm = (immhi << 2) | immlo
        if imm & (1 << 20):
            imm -= (1 << 21)
        pc = start + idx * 4
        page = ((pc >> 12) + imm) << 12
        if page not in pages:
            continue
        rd = w & 31
        for j in range(idx + 1, min(idx + 13, n)):
            w2 = words[j]
            if (w2 & 0xff800000) == 0x91000000 and ((w2 >> 5) & 31) == rd and ((w2 >> 22) & 1) == 0:
                va = page + ((w2 >> 10) & 0xfff)
                if lo <= va < hi:
                    hits.append((pc, start + j * 4, va))
                break
            if (w2 & 0xffc00000) == 0xf9400000 and ((w2 >> 5) & 31) == rd:
                va = page + (((w2 >> 10) & 0xfff) << 3)
                if lo <= va < hi:
                    hits.append((pc, start + j * 4, va))
                break
            if (w2 & 0xffc00000) == 0xb9400000 and ((w2 >> 5) & 31) == rd:
                va = page + (((w2 >> 10) & 0xfff) << 2)
                if lo <= va < hi:
                    hits.append((pc, start + j * 4, va))
                break
            if (w2 & 0xffc00000) in (0xfd400000, 0xbd400000) and ((w2 >> 5) & 31) == rd:
                scale = (w2 >> 30) & 3
                va = page + (((w2 >> 10) & 0xfff) << scale)
                if lo <= va < hi:
                    hits.append((pc, start + j * 4, va))
                break
            if (w2 & 31) == rd and (w2 & 0x9f000000) != 0x90000000:
                opc = w2 & 0xffc00000
                if opc in (0xf9000000, 0xb9000000, 0x39000000, 0x79000000, 0xfd000000, 0xbd000000):
                    continue
                break
    return hits


def movk_refs_to(data, lo, hi, start=0x40160000, end=None):
    """MOVZ+MOVK absolute-address materialisations resolving into [lo, hi).

    C2.01 EG is position independent but builds its data addresses as
    `movz xN,#lo16 ; movk xN,#..,lsl #16/32/48`, not ADRP+ADD, so plain ADRP
    scans find nothing in the BSS. Only 64-bit MOVZ/MOVK (opcode
    0xd2800000/0xf2800000) are tracked.
    """
    end = end or BASE + len(data)
    n = (end - start) // 4
    words = struct.unpack_from('<%dI' % n, data, start - BASE)
    hits = []
    regs = {}
    for idx, w in enumerate(words):
        top = w & 0xff800000
        if top == 0xd2800000:          # movz xN, #imm16, lsl #hw*16
            regs[w & 31] = (((w >> 5) & 0xffff) << (((w >> 21) & 3) * 16), idx)
        elif top == 0xf2800000:        # movk xN, #imm16, lsl #hw*16
            rd = w & 31
            if rd not in regs:
                continue
            value, first = regs[rd]
            hw = ((w >> 21) & 3) * 16
            value = (value & ~(0xffff << hw)) | (((w >> 5) & 0xffff) << hw)
            regs[rd] = (value, first)
        else:
            continue
        rd = w & 31
        if rd not in regs:
            continue
        value, first = regs[rd]
        if lo <= value < hi and value & 0xffff_0000_0000_0000 == 0:
            pc = start + idx * 4
            if idx - first <= 4:
                hits.append((start + first * 4, pc, value))
                regs.pop(rd, None)
    return hits
