#!/usr/bin/env python3
"""Exercise C2.01 native f2/f3/g2 row selection and assignment for the Port Fn3.

Only Unicorn memory is patched. The selected-page stack, navigation and settings
service are fixtures. Rendering and advanced role parameters are outside this check.
"""

import argparse
import hashlib
import struct
import sys
from pathlib import Path

from unicorn import UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_ARM, Uc
from unicorn.arm64_const import (
    UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP,
    UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
)
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
from z63_fn3_layout import FN3_ID, TEXT_SLOT, TITLE_TOKEN, VISIBLE_ROLES, build_candidate, stock_sha256  # noqa: E402

BASE = 0x40160000
DATA_BASE = 0xA02808000
DATA_OFFSET = 0x5095000
DATA_BYTES = 0x3D9028
REGISTRY = 0xA0290E180  # Page 0x1E5.
SCRATCH = 0x30000000
PARENT, CHILD = SCRATCH, SCRATCH + 0x100
RETURN = SCRATCH + 0x1000
STACK = SCRATCH + 0x10000
GET_WINDOW, GET_PARENT = 0x403EE214, 0x403EE108
GET_ROLE, SET_ROLE = 0x403FFCD0, 0x403FFCD4
OPEN_OPTION_PAGE = 0x403C4CD4
CONTROL_VARIANT = 0xA0349CB70
ALLOW_ROLE = 0x405573D0
CONTROL_TITLE = 0x40558718

# mode, parent/option page, Fn2/Fn3 setting keys, native OK handler,
# and the variant-specific control tables and their reference sites.
MODES = (
    ("f2", 0x1E5, 0x23C, 0x0200154D, 0x020015BF, 0x4055A73C,
     ((0, 0x42BC2574, 0x4055A894, 0x4055A89C), (2, 0x42BC2414, 0x4055A8A8, 0x4055A8B0))),
    ("f3", 0x1EE, 0x248, 0x0200182C, 0x0200182D, 0x4055CFEC,
     ((0, 0x42BC2E80, 0x4055D094, 0x4055D09C),)),
    ("g2", 0x211, 0x24F, 0x02001586, 0x020015CA, 0x40560860,
     ((0, 0x42BC3C68, 0x40560B80, 0x40560B88), (2, 0x42BC3AF8, 0x40560B94, 0x40560B9C))),
)


def verify(eg, mode, variant_info, verified, unverified):
    name, page, chooser, fn2_key, fn3_key, handler, _ = mode
    variant, table, *_ = variant_info
    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    size = DATA_OFFSET
    uc.mem_map(BASE, size)
    uc.mem_write(BASE, eg[:size])
    uc.mem_map(DATA_BASE, (DATA_BYTES + 0xFFF) & ~0xFFF)
    uc.mem_write(DATA_BASE, eg[DATA_OFFSET:DATA_OFFSET + DATA_BYTES])
    uc.mem_map(0xA0349C000, 0x1000)
    uc.mem_map(SCRATCH, STACK - SCRATCH)

    def read(addr, fmt):
        return struct.unpack("<" + fmt, uc.mem_read(addr, struct.calcsize("<" + fmt)))

    def write(addr, fmt, *values):
        uc.mem_write(addr, struct.pack("<" + fmt, *values))

    def descriptor(page_id):
        return read(REGISTRY + (page_id - 0x1E5) * 0x60, "Q")[0]

    write(CONTROL_VARIANT, "H", variant)
    parent_desc, child_desc = descriptor(page), descriptor(chooser)
    rows, events, count = read(parent_desc + 0x10, "QQH")
    fn2_row = read(rows + 44, "11I")
    assert fn2_row[0] == 0x27D
    assert read(table + 16, "4I") == (fn2_row[6], 0x27D, 0x189A, fn2_key)
    open_event = read(read(events + 8, "Q")[0] + 10 * 32, "4Q")
    assert open_event == (0x2DB, 0x4052EF88, 0, chooser)
    child_rows, child_events, child_count = read(child_desc + 0x10, "QQH")
    option_indices = {}
    for role in VISIBLE_ROLES[name]:
        matches = [i for i in range(child_count)
                   if read(child_rows + i * 44 + 24, "I")[0] == role]
        if len(matches) != 1:
            unverified.append((name, variant, role,
                               f"expected one native option row, found {len(matches)}"))
            continue
        option_index, = matches
        choose_event = read(read(child_events + option_index * 8, "Q")[0] + 10 * 32, "4Q")
        if choose_event[:2] != (0x2DB, handler):
            unverified.append((name, variant, role,
                               f"unexpected native OK event {choose_event!r}"))
            continue
        option_indices[role] = option_index

    write(PARENT + 2, "H", page)
    write(PARENT + 0x50, "Q", parent_desc)
    write(CHILD + 2, "H", chooser)
    write(CHILD + 0x50, "Q", child_desc)
    writes = []
    opened = []
    active_window = CHILD

    def fixture(uc, pc, _size, _data):
        if pc == GET_WINDOW:
            uc.reg_write(UC_ARM64_REG_X0, active_window)
        elif pc == GET_PARENT:
            assert uc.reg_read(UC_ARM64_REG_X1) == 1
            write(uc.reg_read(UC_ARM64_REG_X0), "Q", PARENT)
        elif pc == GET_ROLE:
            uc.reg_write(UC_ARM64_REG_X0, 0)
        elif pc == SET_ROLE:
            writes.append((uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1)))
        elif pc == OPEN_OPTION_PAGE:
            opened.append(tuple(uc.reg_read(reg) for reg in
                                (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2)))
        else:
            return
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_LR))

    for pc in (GET_WINDOW, GET_PARENT, GET_ROLE, SET_ROLE, OPEN_OPTION_PAGE):
        uc.hook_add(UC_HOOK_CODE, fixture, begin=pc, end=pc)

    def execute(entry):
        uc.reg_write(UC_ARM64_REG_SP, STACK)
        uc.reg_write(UC_ARM64_REG_LR, RETURN)
        uc.emu_start(entry, RETURN, count=5000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RETURN
        assert uc.reg_read(UC_ARM64_REG_SP) == STACK

    def allowed(index):
        results = []
        for i in range(child_count):
            option, = read(child_rows + i * 44 + 24, "I")
            uc.reg_write(UC_ARM64_REG_X0, CHILD)
            uc.reg_write(UC_ARM64_REG_X1, option)
            uc.reg_write(UC_ARM64_REG_X2, index)
            execute(ALLOW_ROLE)
            results.append(uc.reg_read(UC_ARM64_REG_X0) & 0xFFFFFFFF)
        return results

    fn2_options = allowed(1)
    last_options = allowed(count - 1)
    assert any(result != 0xFFFFFFFF for result in fn2_options)

    fn2_values = {}
    parity_notes = []
    for role, option_index in option_indices.items():
        try:
            if fn2_options[option_index] == 0xFFFFFFFF:
                parity_notes.append((name, variant, role,
                                     "Fn2 reference row does not expose this option"))
                continue
            writes.clear()
            write(PARENT + 0x58, "H", 1)
            write(CHILD + 0x58, "H", option_index)
            execute(handler)
            if len(writes) != 1 or writes[0][0] != fn2_key:
                raise AssertionError(f"Fn2 handler writes {writes!r}, expected key {fn2_key:#x}")
            fn2_values[role] = writes[0][1]
        except Exception as exc:
            parity_notes.append((name, variant, role, f"Fn2 reference commit failed: {exc}"))
    for change in build_candidate(eg):
        assert bytes(uc.mem_read(change.address, len(change.before))) == change.before
        uc.mem_write(change.address, change.after)
    uc.ctl_remove_cache(0x40551000, 0x40562200)
    new_rows, new_events, new_count = read(parent_desc + 0x10, "QQH")
    assert new_count == count + 1
    assert read(new_rows + count * 44 + 24, "I") == (FN3_ID,)
    assert read(new_rows + count * 44, "I") == (TEXT_SLOT,)
    assert read(new_events + count * 8, "Q") == read(events + 8, "Q")
    for index, title in ((1, 0x27D), (count, TITLE_TOKEN)):
        uc.reg_write(UC_ARM64_REG_X0, PARENT)
        uc.reg_write(UC_ARM64_REG_X1, index)
        execute(CONTROL_TITLE)
        assert uc.reg_read(UC_ARM64_REG_X0) == title
    fn3_options = allowed(count)
    expected = [
        result if read(child_rows + i * 44 + 24, "I")[0] in VISIBLE_ROLES[name] else 0xFFFFFFFF
        for i, result in enumerate(fn2_options)
    ]
    assert fn3_options == expected
    assert allowed(1) == fn2_options
    assert allowed(count - 1) == last_options

    for role, option_index in option_indices.items():
        try:
            if fn3_options[option_index] == 0xFFFFFFFF:
                unverified.append((name, variant, role,
                                   "Fn3 commit handler writes are exercised below, but the role filter hides this option"))
            writes.clear()
            write(PARENT + 0x58, "H", count)
            write(CHILD + 0x58, "H", option_index)
            execute(handler)
            if len(writes) != 1 or writes[0][0] != fn3_key:
                raise AssertionError(f"Fn3 handler writes {writes!r}, expected key {fn3_key:#x}")
            if role in fn2_values and writes[0][1] != fn2_values[role]:
                raise AssertionError(
                    f"Fn3 value {writes[0][1]:#x} differs from Fn2 value {fn2_values[role]:#x}"
                )
            verified.append((name, variant, role))
        except Exception as exc:
            unverified.append((name, variant, role, f"Fn3 native commit failed: {exc}"))

    write(PARENT + 0x58, "H", count)
    active_window = PARENT
    execute(open_event[1])
    assert opened == [(PARENT, new_rows + count * 44, count)]
    print(f"{name} variant {variant}: Fn2 reference {fn2_key:#010x}, Fn3 {fn3_key:#010x}")
    return parity_notes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("eg", type=Path)
    args = parser.parse_args()
    image = args.eg.read_bytes()
    if hashlib.sha256(image).hexdigest() != stock_sha256(image):
        parser.error("expected the original Z6III C2.01 EG image")
    verified = []
    unverified = []
    parity_notes = []
    for mode in MODES:
        name = mode[0]
        for variant in mode[-1]:
            try:
                parity_notes.extend(verify(image, mode, variant, verified, unverified))
            except Exception as exc:
                already_reported = {(item[0], item[1], item[2]) for item in unverified}
                already_reported.update((item[0], item[1], item[2]) for item in verified)
                for role in VISIBLE_ROLES[name]:
                    if (name, variant[0], role) not in already_reported:
                        unverified.append((name, variant[0], role,
                                           f"variant setup or native dispatch failed: {exc}"))

    for name, variant, role in verified:
        print(f"{name} variant {variant}: role {role:#06x} Fn3 write: PASS")
    for name, variant, role, reason in unverified:
        print(f"{name} variant {variant}: role {role:#06x} UNVERIFIED: {reason}")
    for name, variant, role, reason in parity_notes:
        print(f"{name} variant {variant}: role {role:#06x} Fn2 parity unavailable: {reason}")
    print(f"Fn3 native commit coverage: {len(verified)} writes verified, {len(unverified)} entries unverified")
    return 1 if unverified else 0


if __name__ == "__main__":
    raise SystemExit(main())

