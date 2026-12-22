#!/usr/bin/env python3
"""Generate the C2.01 Fn3 (Fn1+Fn2) native menu layout header for the Fenestra
Port. Every emitted site carries its stock word so the Port gates each patch
on the exact preimage and fails closed."""

import argparse
import hashlib
import os
import struct
from dataclasses import dataclass
from pathlib import Path

BASE = 0x40160000
RAM = 0xA02808000
RAM_OFFSET = 0x5095000
EG_SHA256 = ("23" "6bbd874e0942fd91fb54a99af456f4ebcc0fd966af930753c43e"
             "fd1839fe87")


def stock_sha256(eg):
    """Bind the layout to a local stock image without committing its identity."""
    digest = hashlib.sha256(eg).hexdigest()
    expected = os.environ.get("FENESTRA_C201_IMAGE_SHA256", "").strip().lower()
    if len(eg) != 88830365:
        raise ValueError("expected the 88,830,365-byte Z6III C2.01 EG")
    if expected and digest != expected:
        raise ValueError("expected stock Z6III C2.01 EG")
    return digest

CAVE = 0x416F6100
CAVE_LIMIT = 0x416F8000
TEXT_CAVE = 0x416F5F00
FN3_ID = 0x7FFD
TEXT_SLOT = 295
TITLE_TOKEN = 0x7FFD
TEXT_BIND = 0x4040A1AC
HOOK, HOOK_STOCK, REPORT_CAVE = 0x40D2BD94, 0x17FFFE31, 0x416F6000
ALLOW_ROLE = 0x405573D0
VISIBLE_ROLES = {
    "f2": (0x3365, 0x336C, 0x337B, 0x36F7, 0x3385, 0x3390),
    "f3": (0x33E3, 0x33E2),
    "g2": (0x33A2, 0x36D1, 0x33BA),
}


@dataclass(frozen=True)
class Change:
    address: int
    before: bytes
    after: bytes


def stock_bytes(eg, address, size):
    offset = address - BASE if address < RAM else RAM_OFFSET + address - RAM
    result = eg[offset:offset + size]
    if offset < 0 or len(result) != size:
        raise ValueError(f"unmapped EG address {address:#x}")
    return result


# Each pair loads the low and high halves of the stock table address.
# The tail value belongs to the Fn3 playback record, at the appended index.
PLAY_TABLES = (
    (0x42BC2AEC, 8, (FN3_ID, 0), ((0x4055BB38, 0x4055BB44),)),
    (0x42BC2D98, 8, (0x42BC6670, 0),
     ((0x4055BB40, 0x4055BB4C), (0x40561918, 0x4056191C))),
    (0x42BC2F70, 4, (0x0200182E,), ((0x4055C260, 0x4055C264),)),
    (0x42BC2FAC, 4, (0x189D,), ((0x4055C33C, 0x4055C340), (0x4055DF24, 0x4055DF2C))),
    (0x42BC2FF4, 4, (0x189E,),
     ((0x4055C49C, 0x4055C4A0), (0x4055C514, 0x4055C518), (0x4055E0B8, 0x4055E0C0))),
    (0x42BC3030, 4, (0x189F,), ((0x4055C5F8, 0x4055C5FC), (0x4055E1F0, 0x4055E1F8))),
    (0x42BC3078, 4, (0x18A0,),
     ((0x4055C758, 0x4055C75C), (0x4055C7D0, 0x4055C7D4), (0x4055E384, 0x4055E38C))),
    (0x42BC30B4, 4, (0x0200182F,), ((0x4055C8A0, 0x4055C8A4), (0x4055E45C, 0x4055E464))),
    (0x42BC8C80, 4, (0x0200182D,), ((0x405586D8, 0x405586DC),)),
)
PLAY_REFS = (
    (0x40558788, 0x40558790), (0x4055BD84, 0x4055BD8C), (0x4055BEE0, 0x4055BEEC),
    (0x4055D094, 0x4055D09C), (0x4055DE50, 0x4055DE54), (0x4055E0A4, 0x4055E0A8),
    (0x4055E11C, 0x4055E120), (0x4055E370, 0x4055E374), (0x4055E450, 0x4055E458),
    (0x405620CC, 0x405620D0),
)
PHOTO_TABLES = (
    (0x42BC2120, 8, (0x42BC41E0, 0), ((0x405571EC, 0x405571F0), (0x405618D4, 0x405618D8))),
    (0x42BC21D0, 4, (0x02001811,), ((0x40557D20, 0x40557D28), (0x40557F20, 0x40557F28))),
    (0x42BC26D4, 4, (0x0200180E,),
     ((0x40557F40, 0x40557F68), (0x4055888C, 0x40558894), (0x40558DBC, 0x40558DC0))),
    (0x42BC272C, 4, (0x0200180F,),
     ((0x40557F50, 0x40557F6C), (0x405588F8, 0x40558900), (0x40558E98, 0x40558E9C))),
    (0x42BC2784, 4, (0x18D2,),
     ((0x40557F58, 0x40557F70), (0x40558844, 0x4055884C), (0x40558B84, 0x40558B88))),
    (0x42BC27DC, 4, (0x02001812,),
     ((0x40557D1C, 0x40557D24), (0x40557F1C, 0x40557F24), (0x40558964, 0x4055896C),
      (0x40559054, 0x4055905C), (0x4055B8E0, 0x4055B8E8))),
)
PHOTO_REFS = (
    (0x42BC22C4, 21, ((0x40557B38, 0x40557B58), (0x40557B38, 0x40557BD8),
     (0x405580F8, 0x40558108), (0x405580F8, 0x4055817C), (0x4055B474, 0x4055B47C),
     (0x40560370, 0x40560378), (0x405620B8, 0x405620BC))),
    (0x42BC2414, 22, ((0x40557B84, 0x40557B8C), (0x40557C0C, 0x40557C10),
     (0x4055812C, 0x40558130), (0x405581A4, 0x405581A8), (0x4055A8A8, 0x4055A8B0),
     (0x40562120, 0x40562124))),
    (0x42BC2574, 22, ((0x40557B9C, 0x40557BA4), (0x40557C20, 0x40557C24),
     (0x40558140, 0x40558144), (0x405581D8, 0x405581DC), (0x40558754, 0x4055875C),
     (0x4055A894, 0x4055A89C), (0x40562168, 0x4056216C))),
)
MOVIE_TABLES = (
    (0x42BC3808, 8, (0x42BC73A4, 0), ((0x4055EC70, 0x4055EC74), (0x405618FC, 0x40561900))),
    (0x42BC3DD8, 4, (0x18DD,),
     ((0x4055F1C8, 0x4055F1E8), (0x4055F7E8, 0x4055F7F0), (0x4055F908, 0x4055F90C))),
    (0x42BC3E34, 4, (0,), ((0x4055F840, 0x4055F844),)),
    (0x42BC3E6C, 4, (0x02001847,), ((0x4055F9F0, 0x4055F9F4),)),
)
MOVIE_REFS = (
    (0x42BC3998, 22, ((0x4055EE70, 0x4055EE90), (0x4055EE70, 0x4055EF10),
     (0x4055F338, 0x4055F340), (0x4055F41C, 0x4055F420), (0x405603CC, 0x405603D4),
     (0x405620E8, 0x405620EC))),
    (0x42BC3AF8, 23, ((0x4055EEBC, 0x4055EEC4), (0x4055EF44, 0x4055EF48),
     (0x4055F3C0, 0x4055F3C4), (0x4055F444, 0x4055F448), (0x40560B94, 0x40560B9C),
     (0x40562154, 0x40562158))),
    (0x42BC3C68, 23, ((0x4055876C, 0x40558774), (0x4055EED4, 0x4055EEDC),
     (0x4055EF58, 0x4055EF5C), (0x4055F3D4, 0x4055F3D8), (0x4055F458, 0x4055F45C),
     (0x40560B80, 0x40560B88), (0x4056217C, 0x40562180))),
)

MENU_LAYOUT = {
    "f3": (0xA028C3BB0, 0x43B5B0FC, 0x43B5B390, 15, 0x3789, 0x0200182D),
    "f2": (0xA028C38E0, 0x43B58B94, 0x43B58F60, 22, 0x3780, 0x020015BF),
    "g2": (0xA028C46A0, 0x43B622B4, 0x43B626A8, 23, 0x3794, 0x020015CA),
}


def build_overlay(eg, text_id, mode, cave=CAVE):
    """Use an allocated native text ID. The caller owns text and overlay lifetime."""
    if hashlib.sha256(eg).hexdigest() != stock_sha256(eg):
        raise ValueError("expected stock Z6III C2.01 EG")
    if not 0 < text_id < 0xFFFF:
        raise ValueError("invalid Fn3 text ID")
    page, stock_rows_addr, stock_events_addr, count, fn2_id, fn3_key = MENU_LAYOUT[mode]

    changes = []
    arena = bytearray()

    def read(address, size):
        return stock_bytes(eg, address, size)

    def change(address, data):
        changes.append(Change(address, read(address, len(data)), data))

    def store(data):
        address = cave + len(arena)
        arena.extend(data)
        arena.extend(bytes(-len(arena) % 8))
        if cave + len(arena) > CAVE_LIMIT:
            raise ValueError("Fn3 native menu cave overflow")
        return address

    def word(address):
        return struct.unpack("<I", read(address, 4))[0]

    def replace_field(address, mask, before, after):
        current = word(address)
        if current & mask != before:
            raise ValueError(f"instruction mismatch at {address:#x}")
        change(address, struct.pack("<I", (current & ~mask) | after))

    def redirect(old, target, sites):
        # Some branches share the first MOV with two independent MOVKs.
        for shift, words, opcode in ((0, {p[0] for p in sites}, 0xD2800000),
                                     (16, {p[1] for p in sites}, 0xF2A00000)):
            for address in sorted(words):
                replace_field(address, 0xFFFFFFE0, opcode | (((old >> shift) & 0xFFFF) << 5),
                              opcode | (((target >> shift) & 0xFFFF) << 5))

    if struct.unpack("<QQH", read(page + 0x10, 18)) != (stock_rows_addr, stock_events_addr, count):
        raise ValueError(f"unexpected {mode} page layout")
    stock_rows = read(stock_rows_addr, count * 44)
    if any(struct.unpack_from("<I", stock_rows, i * 44 + 24)[0] == FN3_ID for i in range(count)):
        raise ValueError("Fn3 row ID already in use")
    new_row = bytearray(stock_rows[44:88])
    if struct.unpack_from("<I", new_row, 24)[0] != fn2_id:
        raise ValueError(f"{mode} Fn2 row fingerprint mismatch")
    struct.pack_into("<I", new_row, 0, text_id)
    flags, = struct.unpack_from("<I", new_row, 16)
    struct.pack_into("<I", new_row, 16, flags | 0x200)
    struct.pack_into("<I", new_row, 24, FN3_ID)
    rows = store(stock_rows + new_row)
    stock_events = read(stock_events_addr, count * 8)
    events = store(stock_events + stock_events[8:16])

    control_tables = {"f3": ((0x42BC2E80, count, PLAY_REFS),), "f2": PHOTO_REFS, "g2": MOVIE_REFS}[mode]
    for address, entries, refs in control_tables:
        control = store(read(address, entries * 16) +
                        struct.pack("<4I", FN3_ID, TITLE_TOKEN, 0x189A, fn3_key))
        redirect(address, control, refs)

    tables = {"f3": PLAY_TABLES, "f2": PHOTO_TABLES, "g2": MOVIE_TABLES}[mode]
    for address, stride, tail, refs in tables:
        if address == 0x42BC2AEC:
            # Reuse Fn2's fallback icon/description selector.
            tail = (FN3_ID, struct.unpack("<I", read(address + 12, 4))[0])
        target = store(read(address, count * stride) + struct.pack(f"<{len(tail)}I", *tail))
        redirect(address, target, refs)

    # The stock picker indexes this jump table by the parent control slot.
    jump_data = {
        "f3": (0x42BC170E, 1, 15, b"", (0x405574B0, 0x405574B8), 0x405574A8),
        "f2": (0x42BC171D, 1, 21, b"\x29", (0x40557424, 0x4055742C), 0x4055741C),
        "g2": (0x42BC16E2, 2, 22, b"\x17\x00", (0x4055746C, 0x40557474), 0x40557464),
    }
    jump_address, stride, entries, fallthrough, jump_refs, jump_bound = jump_data[mode]
    eligibility = read(jump_address, entries * stride)
    jump_table = store(eligibility + fallthrough + eligibility[stride:stride * 2])
    redirect(jump_address, jump_table, (jump_refs,))
    replace_field(jump_bound, 0x00FFFC00, (entries - 1) << 10, count << 10)

    lookup_counts = {
        "f3": ((15, (0x40558794, 0x4055BD90, 0x4055BB84, 0x4055BF80)),),
        "f2": ((21, (0x40557B54, 0x4055810C, 0x4055B480, 0x40560374)),
               (22, (0x40557B88, 0x40557BA0, 0x40558154, 0x40558758))),
        "g2": ((22, (0x4055EE8C, 0x4055F344, 0x405603D0)),
               (23, (0x4055EEC0, 0x4055EED8, 0x4055F3E8, 0x40558770))),
    }
    for old_count, sites in lookup_counts[mode]:
        for site in sites:
            replace_field(site, 0xFFFFFFFF, 0x52800001 | (old_count << 5),
                          0x52800001 | ((old_count + 1) << 5))
    render_bounds = {
        "f3": ((0x405586D0, 15, 16), (0x4055BBB0, 14, 15),
               (0x4055BC2C, 24 + 15 * 44, 24 + 16 * 44), (0x4055C014, 24 + 15 * 44, 24 + 16 * 44)),
        "f2": ((0x40557214, 24 + 22 * 44, 24 + 23 * 44), (0x40558448, 24 + 22 * 44, 24 + 23 * 44)),
        "g2": ((0x4055EC98, 24 + 23 * 44, 24 + 24 * 44), (0x4055F5B8, 24 + 23 * 44, 24 + 24 * 44)),
    }
    for site, before, after in render_bounds[mode]:
        replace_field(site, 0x00FFFC00, before << 10, after << 10)
    if mode == "f3":
        replace_field(0x4055BB68, 0xFFFFFFFF, 0x528CFBFC, 0x529CFBFC)  # Add bit 15

    if any(read(cave, len(arena))):
        raise ValueError(f"{mode} arena overlaps stock firmware bytes")
    old_word, = struct.unpack("<I", read(page + 0x20, 4))
    change(page + 0x10, struct.pack("<QQI", rows, events, (old_word & 0xFFFF0000) | count + 1))
    return [Change(cave, bytes(len(arena)), bytes(arena)), *changes]


def branch(source, destination):
    delta = destination - source
    if delta % 4 or not -(1 << 27) <= delta < (1 << 27):
        raise ValueError("branch displacement is out of range")
    return 0x14000000 | ((delta >> 2) & 0x3FFFFFF)


def build_guards(eg, address):
    """Resident fast paths for the three appended rows and their shared label."""
    words, labels, fixups = [], {}, []
    role_words = None

    def pc(index):
        if role_words is not None and index >= role_words:
            return TEXT_CAVE + 4 * (index - role_words)
        return address + 4 * index

    def here():
        return pc(len(words))

    def emit(word):
        words.append(word)

    def label(name):
        labels[name] = here()

    def cond(name, condition):
        fixups.append((len(words), name, condition))
        emit(0)

    def cmp(reg, value):
        emit(0x7100001F | (value << 10) | (reg << 5))

    emit(0x79400408)  # ldrh w8, [x0,#2]
    emit(0x51400C2A)  # sub w10,w1,#0x3000
    for mode, parent, child in (("f3", 0x1EE, 0x248), ("f2", 0x1E5, 0x23C), ("g2", 0x211, 0x24F)):
        cmp(2, MENU_LAYOUT[mode][3])
        cond(mode + "_next", 1)
        cmp(8, parent)
        cond(mode, 0)
        cmp(8, child)
        cond(mode, 0)
        label(mode + "_next")
    label("allow_stock")
    emit(0x79400409)  # Original ldrh w9, [x0,#2]
    emit(branch(here(), ALLOW_ROLE + 4))
    for mode, items in VISIBLE_ROLES.items():
        label(mode)
        for item in items:
            cmp(10, item - 0x3000)
            cond("allow_stock", 0)
        if mode != "g2":
            cond("deny", 14)
    label("deny")
    emit(0x12800000)  # mov w0, #-1
    emit(0xD65F03C0)

    role_words = len(words)
    emit(0x52800008 | (TITLE_TOKEN << 5))  # mov w8, #TITLE_TOKEN
    emit(0x6B08003F)  # cmp w1,w8
    cond("text_other", 1)
    emit(0xF100001F)  # cmp x0,#0
    cond("text_return", 0)
    emit(0x52800002 | (TEXT_SLOT << 5))  # mov w2, #TEXT_SLOT
    emit(0x52800061)  # mov w1,#3 (ASCII)
    # The stock binder refuses localized-to-ASCII transitions on initialized widgets.
    emit(0xB9000C01)  # str w1,[x0,#12]
    emit(branch(here(), 0x40409F44))
    label("text_return")
    emit(0xD65F03C0)
    label("text_other")
    cmp(1, TEXT_SLOT)
    cond("text_stock", 0)
    emit(0xF100001F)  # cmp x0,#0
    cond("text_stock", 0)
    emit(0xB9400808)  # ldr w8,[x0,#8]
    cmp(8, TEXT_SLOT)
    cond("text_stock", 1)
    emit(0xB9400C08)  # ldr w8,[x0,#12]
    cmp(8, 3)
    cond("text_stock", 1)
    emit(0x52800028)  # mov w8,#1 (localized)
    emit(0xB9000C08)  # str w8,[x0,#12]
    label("text_stock")
    emit(0xF81E0FFE)  # Original str x30, [sp,#-0x20]!
    emit(branch(here(), TEXT_BIND + 4))

    for i, name, condition in fixups:
        offset = (labels[name] - pc(i)) // 4
        words[i] = 0x54000000 | ((offset & 0x7FFFF) << 5) | condition
    role_blob = struct.pack(f"<{role_words}I", *words[:role_words])
    text_words = words[role_words:]
    text_blob = struct.pack(f"<{len(text_words)}I", *text_words)
    if address + len(role_blob) > CAVE_LIMIT or TEXT_CAVE + len(text_blob) > 0x416F6000:
        raise ValueError("Fn3 guards exceed their reserved caves")
    if any(stock_bytes(eg, address, len(role_blob))) or any(stock_bytes(eg, TEXT_CAVE, len(text_blob))):
        raise ValueError("Fn3 guard caves overlap stock firmware bytes")
    return [
        Change(address, bytes(len(role_blob)), role_blob),
        Change(TEXT_CAVE, bytes(len(text_blob)), text_blob),
        Change(ALLOW_ROLE, struct.pack("<I", 0x79400409), struct.pack("<I", branch(ALLOW_ROLE, address))),
        Change(TEXT_BIND, struct.pack("<I", 0xF81E0FFE), struct.pack("<I", branch(TEXT_BIND, TEXT_CAVE))),
    ]


def build_candidate(eg):
    address = CAVE
    arena = bytearray()
    hooks, pages = [], []
    for mode in ("f3", "f2", "g2"):
        data, *instructions, page = build_overlay(eg, TEXT_SLOT, mode, address)
        arena.extend(data.after)
        address += len(data.after)
        hooks.extend(instructions)
        pages.append(page)
    data, text, *entry = build_guards(eg, address)
    arena.extend(data.after)
    return [Change(CAVE, bytes(len(arena)), bytes(arena)), text, *hooks, *entry, *pages]


def write_header(path, eg, plan):
    arena, text, *hooks, p0, p1, p2 = plan
    sites = [c.address for c in hooks]
    if len(set(sites)) != len(sites):
        raise ValueError("duplicate Fn3 patch address")
    words = sorted((c for c in hooks if c.address != ALLOW_ROLE and c.address != TEXT_BIND),
                   key=lambda c: c.address)
    entry = [c for c in hooks if c.address in (ALLOW_ROLE, TEXT_BIND)]
    lines = [
        "/* Generated by host/z63_fn3_layout.py from the stock Z6III C2.01 EG.",
        " * (local stock image identity checked at build). Do not edit. */",
        f"#define FN3_NATIVE_LABEL_SLOT {TEXT_SLOT}u",
        f"#define FN3_NATIVE_PATCH_COUNT {len(words)}u",
        "#define FN3_HOOK UINT64_C(0x40D2BD94)",
        "#define FN3_HOOK_STOCK 0x17FFFE31u",
        "#define FN3_HOOK_PREV_WORD 0xF9400400u",
        "#define FN3_REPORT_CAVE UINT64_C(0x416F6000)",
    ]
    for name, block in (("arena", arena), ("text", text)):
        lines.append(f"static const uint8_t fn3_{name}_bytes[] = {{")
        for offset in range(0, len(block.after), 16):
            lines.append("    " + ", ".join(f"0x{b:02x}" for b in block.after[offset:offset + 16]) + ",")
        lines.append("};")
    lines.append("static const struct fn3_native_blob fn3_native_blobs[] = {")
    for name, block in (("arena", arena), ("text", text)):
        lines.append(f"    {{0x{block.address:x}ULL, fn3_{name}_bytes, sizeof(fn3_{name}_bytes)}},")
    lines.extend(["};", "/* Redirected stock table pointers: {va, stock word, patched word}. */",
                 "static const struct fn3_patch fn3_native_patches[] = {"])
    for change in words:
        before, = struct.unpack("<I", change.before)
        after, = struct.unpack("<I", change.after)
        lines.append(f"    {{0x{change.address:x}ULL, 0x{before:08x}u, 0x{after:08x}u}},")
    lines.append("};")
    lines.append("/* Code hooks installed last, once every table pointer is ours. */")
    lines.append("static const struct fn3_patch fn3_native_entry[] = {")
    for change in entry:
        before, = struct.unpack("<I", change.before)
        after, = struct.unpack("<I", change.after)
        lines.append(f"    {{0x{change.address:x}ULL, 0x{before:08x}u, 0x{after:08x}u}},")
    lines.extend(["};", "static const struct fn3_native_page fn3_native_pages[] = {"])
    for page in (p0, p1, p2):
        fields = (*struct.unpack("<QQI", page.before), *struct.unpack("<QQI", page.after))
        lines.append(f"    {{0x{page.address:x}ULL, " + ", ".join(f"0x{v:x}ULL" for v in fields) + "},")
    lines.append("};")
    lines.append("static const struct fn3_native_window fn3_native_windows[] = {")
    for page_id in (0x1E5, 0x1EE, 0x211, 0x23C, 0x248, 0x24F):
        window = 0xA0290E180 + (page_id - 0x1E5) * 0x60
        descriptor, _, identity = struct.unpack("<QQI", stock_bytes(eg, window, 20))
        if identity != ((page_id + 1) << 16) | 2:
            raise ValueError(f"unexpected native window identity for {page_id:#x}")
        lines.append(f"    {{0x{window:x}ULL, 0x{descriptor:x}ULL, 0x{identity:x}u}},")
    lines.append("};")
    path.write_text("\n".join(lines) + "\n", encoding="ascii")


def write_sites(path, plan):
    """The only addresses the Port's Fn3 service may change, with both words.

    Same plan as write_header, but compiled into the Port: a plugin can switch
    these sites between stock and patched and nothing else.
    """
    arena, text, *hooks, p0, p1, p2 = plan
    entry = (ALLOW_ROLE, TEXT_BIND)
    # Undo order: key report hook, entry hooks, then the redirected words.
    rows = [(HOOK, HOOK_STOCK, branch(HOOK, REPORT_CAVE))]
    for change in sorted(hooks, key=lambda c: (c.address not in entry, c.address)):
        rows.append((change.address, *struct.unpack("<I", change.before),
                     *struct.unpack("<I", change.after)))
    lines = ["/* Generated by host/z63_fn3_layout.py. Do not edit. */",
             "static const FxZ63Fn3Site fn3_sites[] = {",
             *(f"    {{0x{a:08x}u, 0x{b:08x}u, 0x{c:08x}u}}," for a, b, c in rows), "};",
             "static const struct { uint64_t va; uint32_t stock, target; } fn3_page_words[] = {"]
    for page in (p0, p1, p2):
        before, after = struct.unpack("<5I", page.before), struct.unpack("<5I", page.after)
        lines.extend(f"    {{0x{page.address + 4 * i:x}ull, 0x{b:08x}u, 0x{a:08x}u}},"
                     for i, (b, a) in enumerate(zip(before, after)))
    lines.extend(["};", "static const struct { uint32_t va, bytes; } fn3_blobs[] = {",
                  *(f"    {{0x{c.address:x}u, {len(c.after)}u}}," for c in (arena, text)), "};",
                  f"#define FN3_REPORT_SITE 0x{REPORT_CAVE:x}u"])
    path.write_text("\n".join(lines) + "\n", encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("eg", type=Path)
    parser.add_argument("header", type=Path)
    args = parser.parse_args()
    eg = args.eg.read_bytes()
    stock_sha256(eg)
    if len(eg) != 88830365:
        parser.error("expected the original Z6III C2.01 EG image")
    write_header(args.header, eg, build_candidate(eg))
