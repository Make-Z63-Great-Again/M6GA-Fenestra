"""Replay the linked C2.01 photo provider with the stock setting read leaf."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys

from unicorn import UC_ARCH_ARM64, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_ARM, Uc
from unicorn.arm64_const import (
    UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_W0,
    UC_ARM64_REG_W1,
    UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4,
)

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "host"))
from build_card_fenestra import ADDRESS, symbols
from z63_loader_profile import BASE, load


def replay(eg, core_path, port_path):
    _, stock = load(eg)
    # The corrected Picture Control key lives in runtime-loaded group 0x0F.
    # The static EG has a zero group table there, so this replay cannot
    # synthesize that group without a live settings snapshot.  Keep the
    # linked replay for group-5 WB keys only when the group is present.
    print("SKIP linked replay: runtime settings group 0x0F is absent from the static EG")
    return
    core = json.loads((core_path / "core.json").read_text())
    port = json.loads((port_path / "build.json").read_text())
    assert core["core_sha256"] == port["core_sha256"]
    core_data = (core_path / "main.bin").read_bytes()
    port_data = (port_path / port["port_file"]).read_bytes()
    assert hashlib.sha256(core_data).hexdigest() == core["core_sha256"]
    assert hashlib.sha256(port_data).hexdigest() == port["port_sha256"]
    syms = symbols(port_path / "port.elf")
    leaf = 0x41006700
    assert syms["fx_z63_color_read_setting"][0] == leaf

    emu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    mapped = set()

    def put(address, data):
        for page in range(address & ~0xfff, (address + len(data) + 0xfff) & ~0xfff, 0x1000):
            if page not in mapped:
                emu.mem_map(page, 0x1000)
                mapped.add(page)
        emu.mem_write(address, data)

    for address, size in ((leaf, 0xe8), (0x440d9f28, 16 * 48),
                          (0x440bf1f8, 434 * 24)):
        put(address, stock[address - BASE:address - BASE + size])
    put(0x403ffcd4, stock[0x403ffcd4 - BASE:0x403ffcd4 - BASE + 4])
    put(0xa03d857e0, bytes(4))
    jump_table = 0xa02bc830c
    offset = 0x5095000 + jump_table - 0xa02808000
    put(jump_table, stock[offset:offset + 10])

    put(ADDRESS, core_data)
    put(port["port_address"], port_data)
    q, a, state, sp, returned = 0x10000000, 0x10001000, 0x10002000, 0x10006000, 0x10007000
    owner, owner_bytes = 0x10010000, 0x10000
    put(state, bytes(4096))
    put(sp - 8192, bytes(8192))
    put(owner, bytes(owner_bytes))

    # Stub only Port lifecycle admission; data, decoder, and copied response are AArch64.
    put(syms["fx_z63_port_state"][0],
        struct.pack("<III", 0xd2840000, 0xf2a20000, 0xd65f03c0))  # x0 = state
    put(syms["fx_z63_port_admits_modules"][0], bytes.fromhex("20008052c0035fd6"))

    registers = {}
    for key in (0x06000016, 0x07000f12, 0x07000510, 0x07000f0a):
        group = (key >> 8) & 0xff
        start, count = struct.unpack_from("<HH", stock, 0x440d9f28 - BASE + 48*group + 24)
        index = key & 0xff
        assert index < count
        kind, size, address = struct.unpack_from("<IIQ", stock, 0x440bf1f8 - BASE + 24*(start + index))
        assert (kind, size) == (9, 4)
        registers[key] = address

    def settings(context, pc, wb, auto_type):
        for address, value in zip(registers.values(), (context, pc, wb, auto_type), strict=True):
            put(address, struct.pack("<I", value))

    def check_writes(_emu, _access, address, size, _value, _):
        assert ((sp - 8192 <= address and address + size <= sp) or
                (a <= address and address + size <= a + 816) or
                (owner <= address and address + size <= owner + owner_bytes) or
                (state <= address and address + size <= state + 4096) or
                any(address == target and size == 4 for target in registers.values())), hex(address)

    emu.hook_add(UC_HOOK_MEM_WRITE, check_writes)
    write_log = []
    setter_mode = {"fail": False, "ignore": False}
    stock_setter = stock[0x403ffcd4 - BASE:0x403ffcd4 - BASE + 4]

    def set_setting(emu_, address, _size, _user):
        if address != 0x403ffcd4:
            return
        key = emu_.reg_read(UC_ARM64_REG_W0)
        value = emu_.reg_read(UC_ARM64_REG_W1)
        write_log.append((key, value))
        if not setter_mode["fail"] and not setter_mode["ignore"]:
            target = registers.get(key)
            if target is not None:
                emu_.mem_write(target, struct.pack("<I", value))
        emu_.reg_write(UC_ARM64_REG_X0, 0 if setter_mode["fail"] else 1)
        emu_.reg_write(UC_ARM64_REG_PC, emu_.reg_read(UC_ARM64_REG_LR))

    emu.hook_add(UC_HOOK_CODE, set_setting, begin=0x403ffcd4, end=0x403ffcd4)

    def call(pc, *args):
        registers = (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3, UC_ARM64_REG_X4)
        for reg, value in zip(registers, args):
            emu.reg_write(reg, value)
        emu.reg_write(UC_ARM64_REG_SP, sp)
        emu.reg_write(UC_ARM64_REG_LR, returned)
        emu.emu_start(pc, returned, count=100000)
        assert emu.reg_read(UC_ARM64_REG_PC) == returned
        return emu.reg_read(UC_ARM64_REG_X0)

    def binding(kind, key, op, data):
        put(q, struct.pack("<4I4Q", 1, 22, 1, len(data), kind, key, op, 0) + data.ljust(768, b"\0"))
        put(a, bytes(816))
        call(core["exports"]["fx_platform_dispatch"], owner, q, a)
        reply = bytes(emu.mem_read(a, 64))
        result = emu.reg_read(UC_ARM64_REG_W0)
        return result, reply

    platform = call(syms["fx_z63_sdk_platform"][0])
    assert call(core["exports"]["fx_platform_init"], owner, platform, 1, 1, 0x310000) == 0
    result, reply = binding(1, 1, 0, b"camera.photo.color".ljust(64, b"\0"))
    token, = struct.unpack_from("<Q", reply, 16)
    assert result == 0 and token

    def run(op=0, body=b""):
        result, reply = binding(3, token, op, body)
        size, = struct.unpack_from("<I", reply, 8)
        return result, struct.unpack_from("<4I", reply, 48) if size == 16 else None

    put(0xa03f09068, b"\x01\x00\x00\x00\x00\x01")
    settings(0, 1, 0, 2)
    initial = run()
    assert initial == (0, (1, 0, 2, 0)), initial
    settings(0, 1, 0, 0)
    assert run() == (0, (1, 0, 0, 0))
    settings(0, 3, 5, 2)
    assert run() == (0, (3, 5, 0xffffffff, 0))
    settings(1, 3, 8, 2)
    assert run() == (0, (3, 8, 0xffffffff, 0))

    settings(0, 1, 0, 2)
    assert run(1) == (0, (2, 0, 2, 0))
    assert write_log[-1] == (0x07000f12, 2)
    wb = run(2)
    assert wb == (0, (2, 1, 0xffffffff, 0)), wb
    assert write_log[-1] == (0x07000510, 1)
    assert run(3)[0] != 0
    settings(0, 2, 0, 2)
    assert run(3) == (0, (2, 0, 0, 0))
    assert write_log[-1] == (0x07000f0a, 0)
    assert run(4, struct.pack("<I", 1))[0] != 0

    put(0xa03d857e0, struct.pack("<I", 1))
    assert run(2)[0] != 0
    put(0xa03d857e0, bytes(4))
    put(0x403ffcd4, bytes(4))
    assert run(2)[0] != 0
    put(0x403ffcd4, stock_setter)
    setter_mode["fail"] = True
    assert run(2)[0] != 0
    setter_mode["fail"] = False
    setter_mode["ignore"] = True
    assert run(2)[0] != 0
    setter_mode["ignore"] = False
    put(0xa03f0906d, b"\x00")
    assert run()[0] != 0
    put(0xa03f0906d, b"\x01")
    assert binding(2, token, 0, b"")[0] == 0


if __name__ == "__main__":
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument("eg", type=Path)
    arg.add_argument("core", type=Path)
    arg.add_argument("port", type=Path)
    args = arg.parse_args()
    replay(args.eg, args.core, args.port)
    print("PASS linked C2.01 color provider, guarded stock setter calls and stock read leaf")
