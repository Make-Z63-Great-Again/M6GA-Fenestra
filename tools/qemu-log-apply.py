"""QEMU: execute the Log slot apply/restore in the real Port after APP_READY.

Rides qemu-coldboot.py, the host-side QEMU harness in the devtools repo; its
folder comes from QEMU_COLD_BOOT_TOOLS and the script stops when it is unset:
boots the package cold with the all-on GATE.CFG, injects APP_READY, then from
the gdbstub calls the Port's own fx_z63_assets_backend, z63_svc_log_curve_apply
and z63_svc_log_curve_restore and reads the eleven firmware slots and the two
caves back. The tone-key write (fx_z63_color_write_setting -> 0x403FFCD4) is
not exercised: the QEMU model has no settings service, so this proves the slot
patch path only, never the recorded picture.

Pass = phase 4, result 0, S-Log3 and Log3G10 apply detected, slot 10 and the
trampoline words as expected, and every slot back to stock after restore.
"""
import argparse
import importlib.util
import json
import os
import struct
import sys
import time
from pathlib import Path

if not os.environ.get("QEMU_COLD_BOOT_TOOLS"):
    sys.exit("set QEMU_COLD_BOOT_TOOLS to the folder holding qemu-coldboot.py")
QC_DIR = Path(os.environ["QEMU_COLD_BOOT_TOOLS"])
_spec = importlib.util.spec_from_file_location("qemu_coldboot", QC_DIR / "qemu-coldboot.py")
qc = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(qc)

SLOT_VA = (0x410A248C, 0x410A2490, 0x410A47A0, 0x410A1BE4, 0x410A1BE8,
           0x410A4084, 0x410A2BE8, 0x41127250, 0x411216B4, 0x411258D4,
           0x4111D12C)
SLOT_STOCK = (0x7100091F, 0x9A890179, 0x12003C08, 0x7107D41F, 0x540000A1,
              0x12003C08, 0x12003C08, 0xA9BD5FFE, 0x941467C3, 0x9414573B,
              0xF2E0000D)
CAVE = (0x416F1000, 0x416F1800)       # 0 = Log3G10, 1 = S-Log3
TRAMP = 0x540                         # record-only M1 probe trampoline
LITERAL = 0x580                       # literal -> cave + 0x7D0 record block
RECORD = 0x7D0
GAMUT_BASE = 0xA029E8E06


def a64_b(frm, to):
    imm = ((to - frm) >> 2) & 0x03FFFFFF
    return 0x14000000 | imm


def a64_movk(rd, imm16, shift):
    return 0xF2800000 | (((shift >> 4) & 3) << 21) | (imm16 << 5) | rd


def a64_movz(rd, imm16, shift, sf):
    base = 0xD2800000 if sf else 0x52800000
    return base | (((shift >> 4) & 3) << 21) | (imm16 << 5) | rd


def a64_ldr_lit(rt, frm, to):
    return 0x58000000 | ((((to - frm) >> 2) & 0x7FFFF) << 5) | rt


def a64_ldr_w(rt, rn, off):
    return 0xB9400000 | ((off >> 2) << 10) | (rn << 5) | rt


def a64_str_w(rt, rn, off):
    return 0xB9000000 | ((off >> 2) << 10) | (rn << 5) | rt


def a64_str_x(rt, rn, off):
    return 0xF9000000 | ((off >> 3) << 10) | (rn << 5) | rt


def a64_add_w(rd, rn, imm12):
    return 0x11000000 | (imm12 << 10) | (rn << 5) | rd


def tramp_words(cave):
    base = cave + TRAMP
    return [
        a64_movk(13, 0, 48),
        a64_ldr_lit(3, base + 0x04, base + (LITERAL - TRAMP)),
        a64_str_w(12, 3, 4),
        a64_str_w(14, 3, 8),
        a64_str_x(8, 3, 16),
        a64_ldr_w(13, 3, 0),
        a64_add_w(13, 13, 1),
        a64_str_w(13, 3, 0),
        a64_movz(13, GAMUT_BASE & 0xFFFF, 0, 1),
        a64_movk(13, (GAMUT_BASE >> 16) & 0xFFFF, 16),
        a64_movk(13, (GAMUT_BASE >> 32) & 0xFFFF, 32),
        a64_movk(13, 0, 48),
        a64_movz(3, 3, 0, 0),
        a64_b(base + 0x34, 0x4111D130),
    ]


def read_slots(gc):
    return [gc.u32(va) for va in SLOT_VA]


def call(gc, fn, *args):
    r = gc.call(fn, *args)
    if not r["ok"]:
        raise RuntimeError("call %#x did not return: %r" % (fn, r))
    return int(r["x0"], 16)


def log_state(gc, backend, port_base, syms):
    out = {"slots": [hex(w) for w in read_slots(gc)],
           "detect": call(gc, port_base + syms["z63_log_type_detect_io"], backend)}
    for i, cave in enumerate(CAVE):
        raw = gc.read(cave + TRAMP, 0x50)
        out["cave%d_tramp" % i] = [hex(struct.unpack_from("<I", raw, j * 4)[0])
                                   for j in range(len(raw) // 4)]
        out["cave%d_literal" % i] = hex(struct.unpack("<Q", gc.read(cave + LITERAL, 8))[0])
    return out


def do_log_inject(qmp, gdb_port, package, work, master=None, settle=3.0):
    """APP_READY (as qemu-coldboot does), then apply S-Log3, apply Log3G10 and
    restore N-Log through the Port's own functions."""
    symbols = qc.read_elf_symbols(qc.find_port_elf(package, work))
    off_port_gate = symbols.get("z63_port_gate")
    need = ("fx_z63_assets_backend", "z63_svc_log_curve_apply",
            "z63_svc_log_curve_restore", "z63_log_type_detect_io")
    if off_port_gate is None or any(symbols.get(n) is None for n in need):
        return {"step": "symbols", "error": "Port ELF symbols unavailable"}
    out = {"step": "connect"}
    gc = None
    try:
        gc = qc.GuestCall(gdb_port)
        out["step"] = "app_ready"
        veneer_target = struct.unpack("<Q", gc.read(0x401a0010, 8))[0]
        port_base = veneer_target - off_port_gate
        out["port_base"] = hex(port_base)
        msg_addr = gc.MSG
        gc.write(msg_addr, b"\0" * 0x20 + struct.pack("<i", 0x14) + b"\0" * 0x1c)
        st_addr = struct.unpack("<Q", gc.read(qc.CTRL + 8, 8))[0]
        out["port_state_addr"] = hex(st_addr)
        out["app_ready"] = gc.call(qc.STOCK_DISPATCH, msg_addr, 1)
        if not out["app_ready"]["ok"]:
            out["error"] = "APP_READY dispatch did not return"
            return out
        out["step"] = "backend"
        backend = call(gc, port_base + symbols["fx_z63_assets_backend"], st_addr)
        out["backend"] = {"ptr": hex(backend)}
        if backend == 0:
            out["error"] = "assets backend unavailable"
            return out
        out["step"] = "log"
        out["before"] = log_state(gc, backend, port_base, symbols)
        for label, fn, arg in (("apply_slog3", "z63_svc_log_curve_apply", 1),
                               ("apply_log3g10", "z63_svc_log_curve_apply", 2),
                               ("restore_nlog", "z63_svc_log_curve_restore", 0)):
            out[label] = {"rc": hex(call(gc, port_base + symbols[fn], backend, arg))}
            out[label].update(log_state(gc, backend, port_base, symbols))
        gc.restore()
        gc.close()
        gc = None
        time.sleep(settle)
    except Exception as e:
        out["error"] = "%s: %s" % (type(e).__name__, e)
    finally:
        if gc is not None:
            try:
                gc.restore()
            except Exception as e:
                out["restore_error"] = str(e)
            gc.close()
    return out


def judge(summary):
    inj = summary.get("inject") or {}
    problems = []
    if summary.get("phase") != 4 or summary.get("result") != 0:
        problems.append("cold boot: phase=%r result=%r" % (summary.get("phase"), summary.get("result")))
    if "error" in inj:
        problems.append("inject: %s" % inj["error"])
        return problems
    want_slot10 = {1: a64_b(0x4111D12C, CAVE[1] + TRAMP), 2: a64_b(0x4111D12C, CAVE[0] + TRAMP)}
    if inj["before"]["slots"] != [hex(w) for w in SLOT_STOCK]:
        problems.append("before APP_READY apply: slots not stock")
    if inj["before"]["detect"] != 0:
        problems.append("before: detect=%r" % inj["before"]["detect"])
    for label, typ, cave in (("apply_slog3", 1, 1), ("apply_log3g10", 2, 0)):
        st = inj[label]
        if st["rc"] != "0x0":
            problems.append("%s: rc=%s" % (label, st["rc"]))
        if st["detect"] != typ:
            problems.append("%s: detect=%r" % (label, st["detect"]))
        if int(st["slots"][10], 16) != want_slot10[typ]:
            problems.append("%s: slot10=%s" % (label, st["slots"][10]))
        if st["cave%d_tramp" % cave][:14] != [hex(w) for w in tramp_words(CAVE[cave])]:
            problems.append("%s: trampoline words differ" % label)
        if int(st["cave%d_literal" % cave], 16) != CAVE[cave] + RECORD:
            problems.append("%s: literal=%s" % (label, st["cave%d_literal" % cave]))
        if any(int(w, 16) == s for w, s in zip(st["slots"][:10], SLOT_STOCK[:10])):
            problems.append("%s: a curve slot still stock" % label)
    st = inj["restore_nlog"]
    if st["rc"] != "0x0" or st["detect"] != 0:
        problems.append("restore: rc=%s detect=%r" % (st["rc"], st["detect"]))
    if st["slots"] != [hex(w) for w in SLOT_STOCK]:
        problems.append("restore: slots not stock: %r" % st["slots"])
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--pkg", required=True)
    ap.add_argument("--work", required=True)
    ap.add_argument("--settle", type=float, default=2.0)
    ap.add_argument("--timeout", type=float, default=90)
    a = ap.parse_args()
    package = Path(a.pkg).resolve()
    work = Path(a.work).resolve()
    work.mkdir(parents=True, exist_ok=True)

    # install_app_ready_hook resolves do_inject through the module globals, so
    # swapping qc.do_inject routes the gdb session to the Log sequence.
    orig_inject = qc.do_inject
    qc.do_inject = do_log_inject
    try:
        summary = qc.run(qc.load_flow(), package, work, a.settle, a.timeout,
                         extra=qc.scenario_extra("all-on-cold"), inject=True)
    finally:
        qc.do_inject = orig_inject
    summary["scenario"] = "all-on-cold + log apply/restore"
    summary["log_problems"] = judge(summary)
    (work / "log-apply.json").write_text(json.dumps(summary, indent=1))
    inj = summary.get("inject") or {}
    print("phase=%s stage=%s result=%s worker_count=%s" % (
        summary.get("phase"), summary.get("stage"), summary.get("result"), summary.get("worker_count")))
    print("app_ready=%s backend=%s" % (inj.get("app_ready", {}).get("ok"), inj.get("backend")))
    for label in ("apply_slog3", "apply_log3g10", "restore_nlog"):
        st = inj.get(label) or {}
        print("%-15s rc=%s detect=%s slot10=%s" % (label, st.get("rc"), st.get("detect"),
                                                   (st.get("slots") or ["-"] * 11)[10]))
    for p in summary["log_problems"]:
        print("PROBLEM:", p)
    sys.exit(0 if not summary["log_problems"] else 1)


if __name__ == "__main__":
    main()