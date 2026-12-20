"""Replay the Port Fn3 switch-report filter and native menu commit in Unicorn.

Only Unicorn memory is patched. The filter blob is the assembled
src/platform/z63_c201/fn3_report.S; the menu commit drives the stock OK
handlers on a plan built by host/z63_fn3_layout.py.
"""
import argparse
import hashlib
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_fn3_layout as layout  # noqa: E402

BASE = layout.BASE
CAVE = 0x416F6000
SITE = 0x40D2BD94
STOCK = 0x17FFFE31
REPORT = 0x40D2BD84
CONSUME = 0x40D2B658
BUILD_EDGES = 0x40D2A994
MAILBOX = 0xA0336BDAC
STATE = 0x30000000
INPUT = STATE + 0x100
RETURN = STATE + 0x200
EDGES = STATE + 0x300
STACK = STATE + 0x10000
FN = 0x4000
FN3 = 0x2000


def assemble_filter(llvm_tools, work):
    source = ROOT / "src" / "platform" / "z63_c201" / "fn3_report.S"
    obj, binary = work / "report.o", work / "report.bin"
    subprocess.run([llvm_tools / "clang", "--target=aarch64-none-elf", "-c", str(source),
                    "-o", str(obj)], check=True)
    subprocess.run([llvm_tools / "llvm-objcopy", "-I", "elf64-little", "-O", "binary",
                    "-j", ".text", str(obj), str(binary)], check=True)
    return binary.read_bytes()


def verify_filter(eg, blob):
    from unicorn import UC_ARCH_ARM64, UC_MODE_ARM, Uc
    from unicorn.arm64_const import (
        UC_ARM64_REG_CPACR_EL1, UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP,
        UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
    )

    def words(addr, count):
        return struct.unpack_from(f"<{count}I", eg, addr - BASE)

    assert words(SITE - 4, 2) == (0xF9400400, STOCK)
    assert words(CAVE, len(blob) // 4) == (0,) * (len(blob) // 4)
    assert struct.unpack("<QQ", blob[-16:]) == (CONSUME, 0)
    # Stock Fn3 key records: key code 0x2000 bound to the f2/g2 Fn3 settings.
    assert words(0x45218578 - 8, 3) == (FN3, 1, 0x020015BF)
    assert words(0x4521A7E0 - 8, 3) == (FN3, 1, 0x020015CA)
    assert words(0x42BE2D38, 1) == (0x0200182D,)

    uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    xip_size = (CAVE - BASE + len(blob) + 0xFFF) & ~0xFFF
    uc.mem_map(BASE, xip_size)
    uc.mem_write(BASE, eg[:xip_size])
    uc.mem_map(MAILBOX & ~0xFFF, 0x1000)
    uc.mem_map(STATE, STACK - STATE)
    uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
    uc.mem_write(MAILBOX + 0x34, struct.pack("<I", 1))
    uc.mem_write(CAVE, blob[:-8] + struct.pack("<Q", STATE))
    uc.mem_write(SITE, struct.pack("<I", 0x14000000 | ((CAVE - SITE) >> 2)))

    def call(pc, x0, x1=0, x2=0):
        for reg, val in ((UC_ARM64_REG_X0, x0), (UC_ARM64_REG_X1, x1),
                         (UC_ARM64_REG_X2, x2), (UC_ARM64_REG_LR, RETURN),
                         (UC_ARM64_REG_SP, STACK)):
            uc.reg_write(reg, val)
        uc.emu_start(pc, RETURN, count=1000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RETURN
        assert uc.reg_read(UC_ARM64_REG_SP) == STACK

    previous = (0, 0)

    def report(fn1, fn2, want1, want2, *, enable=True, physical_fn3=0):
        nonlocal previous
        tail = struct.pack("<10I", *range(1, 11))
        packet = struct.pack("<III", fn1 | 0x80, 0x100, fn2 | physical_fn3 | 0x10) + tail
        uc.mem_write(STATE, struct.pack("<I", enable))
        uc.mem_write(INPUT, struct.pack("<QQ", 0, INPUT + 16) + packet)
        call(REPORT, INPUT)
        assert bytes(uc.mem_read(INPUT + 16, len(packet))) == packet
        assert bytes(uc.mem_read(MAILBOX, len(packet))) == (
            struct.pack("<III", want1 | 0x80, 0x100, want2 | 0x10) + tail
        )
        current = (want1, want2)
        for now, old in zip(current, previous):
            call(BUILD_EDGES, EDGES, now, old)
            assert struct.unpack("<5I", uc.mem_read(EDGES, 20)) == (
                now, old, now ^ old, now & ~old, old & ~now
            )
        previous = current

    for fn1, fn2 in ((FN, 0), (0, FN)):
        report(fn1, fn2, fn1, fn2)
        report(0, 0, 0, 0)
    report(FN, FN, 0, FN3)
    report(FN, FN, 0, FN3)
    report(FN, 0, 0, 0)
    report(FN, FN, 0, 0)
    report(0, 0, 0, 0)
    report(FN, 0, FN, 0)
    report(FN, FN, 0, FN3)
    report(0, FN, 0, 0)
    report(0, 0, 0, 0)
    report(0, FN, 0, FN)
    report(FN, FN, 0, FN3)
    report(0, FN, 0, 0, enable=False)
    report(FN, FN, 0, 0, enable=False)
    report(0, 0, 0, 0, enable=False)
    report(FN, FN, FN, FN, enable=False)
    report(0, 0, 0, FN3, physical_fn3=FN3)
    report(0, 0, 0, 0)
    return len(blob)


def verify_menu_commit(eg):
    sys.path.insert(0, str(ROOT / "tests"))
    from verify_z63_fn3_commit import MODES, verify as commit_verify

    verified, unverified = [], []
    for mode in MODES:
        for variant in mode[-1]:
            try:
                commit_verify(eg, mode, variant, verified, unverified)
            except Exception as error:  # noqa: BLE001 - reported below
                unverified.append((mode[0], variant[0], 0, f"dispatch failed: {error}"))
    assert not unverified, unverified
    return len(verified)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--original", type=Path, required=True)
    parser.add_argument("--llvm-tools", type=Path,
                        default=Path(r"<llvm-tools-bin>"))
    args = parser.parse_args()
    eg = args.original.read_bytes()
    if hashlib.sha256(eg).hexdigest() != layout.stock_sha256(eg):
        parser.error("expected the original Z6III C2.01 EG image")
    with tempfile.TemporaryDirectory(prefix="z63-fn3-verify-") as temporary:
        blob = assemble_filter(args.llvm_tools, Path(temporary))
    size = verify_filter(eg, blob)
    commits = verify_menu_commit(eg)
    print(f"Fn3 filter {size} bytes: report, stock mailbox and edges PASS")
    print(f"Fn3 native commit: {commits} writes verified")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
