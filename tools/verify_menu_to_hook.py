#!/usr/bin/env python3
"""Verify cold-boot, native menu placement, z63.menu v2 -> hook settlement,
RADIO exclusivity, N-RAW policy bytes, RAW pre-capture diagnostics, and
clean shutdown route/page restoration in QEMU.

Environment variables (no machine-specific paths are hardcoded):
  FENESTRA_LLVM_BIN        directory containing clang, llvm-nm, llvm-objcopy
  FENESTRA_QEMU_FIXTURES   root containing scripts/fenestra_flow.py and fixtures/fenestra-c201
  FENESTRA_QEMU            path to qemu-system-aarch64
  FENESTRA_QEMU_COLD_PY    path to qemu-coldboot.py
  FENESTRA_QEMU_LOCK       optional lock file path
"""

from __future__ import annotations

import argparse
import importlib.util
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROUTE_COUNT = 252
PHYS_MASK = 0x0000FFFFFFFFF000
FX_BOOT_GATE_APP_READY_SEEN = 8192


def env_tool(env_name: str, fallback: str) -> str:
    base = os.environ.get("FENESTRA_LLVM_BIN", "")
    if base:
        for cand in (Path(base) / (fallback + ".exe"), Path(base) / fallback):
            if cand.is_file():
                return str(cand)
    return os.environ.get(env_name, fallback)


def load_coldboot(path: Path):
    spec = importlib.util.spec_from_file_location("qemu_coldboot", path)
    if spec is None or spec.loader is None:
        raise SystemExit(f"cannot load {path}")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def read_syms(nm: str, elf_path: Path) -> dict[str, int]:
    out = subprocess.check_output([nm, str(elf_path)], text=True)
    syms: dict[str, int] = {}
    for line in out.splitlines():
        parts = line.strip().split()
        if len(parts) >= 3:
            try:
                syms[parts[2]] = int(parts[0], 16)
            except ValueError:
                continue
    return syms


def get_port_offsets(repo_root: Path, clang: str, objcopy: str, work_dir: Path) -> dict[str, int]:
    src = work_dir / "offs.c"
    obj = work_dir / "offs.o"
    binp = work_dir / "offs.bin"
    src.write_text(r'''
#include <stddef.h>
#include <stdint.h>
#include "src/platform/z63_c201/port.h"
#include "include/fenestra_nraw_service.h"
__attribute__((section(".offs"))) const uint32_t k_offs[18] = {
    (uint32_t)offsetof(FxZ63PortState, nraw),
    (uint32_t)offsetof(FxZ63PortState, h265),
    (uint32_t)offsetof(FxZ63PortState, h265_hook),
    (uint32_t)offsetof(FxZ63PortState, nraw_hook),
    (uint32_t)offsetof(FxZ63PortState, menu2),
    (uint32_t)sizeof(FxZ63Menu2Slot),
    (uint32_t)offsetof(FxZ63Menu2Slot, id),
    (uint32_t)offsetof(FxZ63Menu2Slot, value),
    (uint32_t)offsetof(FxZ63PortState, app_ready),
    (uint32_t)offsetof(FxZ63PortState, fenestra_armed_mask),
    (uint32_t)offsetof(FxZ63NrawHook, words),
    (uint32_t)offsetof(FxZ63NrawPolicySet, tier),
    (uint32_t)offsetof(FxZ63NrawPolicySet, factor_den),
    (uint32_t)offsetof(FxZ63NrawPolicySet, open_usable_bytes),
    (uint32_t)offsetof(FxZ63NrawPolicySet, cap_index),
    (uint32_t)offsetof(FxZ63NrawPolicySet, factor10),
    (uint32_t)offsetof(FxZ63NrawPolicySet, lease_map),
    (uint32_t)offsetof(FxZ63NrawPolicySet, open_lease_map),
};
''', encoding="ascii")
    env = os.environ.copy()
    llvm_bin = os.environ.get("FENESTRA_LLVM_BIN", "")
    if llvm_bin:
        env["PATH"] = llvm_bin + os.pathsep + env.get("PATH", "")
    subprocess.check_call([
        clang, "--target=aarch64-none-elf",
        "-std=c11", "-Oz", "-ffreestanding", "-DFX_FREESTANDING=1",
        "-DFX_CARD_PORT_INPUTS=1", "-DFX_Z63_EMBEDDED=1",
        "-DFX_PORT_HAS_PREIMAGE_CHECK=1", "-DFX_Z63_PRO_RES_WRITER=1",
        "-DFX_Z63_ROUTE_B_PRODUCTION=1", "-DFX_Z63_H265_QUALITY=1",
        f"-I{repo_root}", f"-I{repo_root / 'include'}", f"-I{repo_root / 'core'}",
        f"-I{repo_root / 'src'}", f"-I{repo_root / 'src/platform/z63_c201'}",
        f"-I{repo_root / 'src/platform/z63_c201/sdk_services'}",
        f"-I{repo_root / 'adapters/fenestra'}",
        "-c", str(src), "-o", str(obj),
    ], env=env)
    subprocess.check_call([
        objcopy, "-O", "binary", "--only-section=.offs", str(obj), str(binp),
    ], env=env)
    vals = struct.unpack("<18I", binp.read_bytes())
    keys = (
        "nraw", "h265", "h265_hook", "nraw_hook", "menu2", "menu2_stride",
        "menu2_id", "menu2_val", "app_ready", "armed_mask",
        "nh_words", "ps_tier", "ps_fden", "ps_ousable", "ps_cap",
        "ps_f10", "ps_lmap", "ps_omap",
    )
    return dict(zip(keys, vals))


def x0_int(res) -> int:
    v = res.get("x0", "0")
    return int(v, 16) if isinstance(v, str) else int(v)


def list_menu2(gc, ps: int, off: dict[str, int]) -> dict[str, dict]:
    slots: dict[str, dict] = {}
    for i in range(24):
        base = ps + off["menu2"] + i * off["menu2_stride"]
        in_use, gate_code, ext_slot, owner, ehead, ecnt = struct.unpack("<6I", gc.read(base, 24))
        if not in_use:
            continue
        place, ctrl, order, opt_cnt, val, vis, en = struct.unpack("<7I", gc.read(base + 32, 28))
        rid = gc.read(base + off["menu2_id"], 32).split(b"\0", 1)[0].decode("ascii", "replace")
        slots[rid] = {
            "slot": i, "addr": base, "id": rid, "place": place, "ctrl": ctrl,
            "order": order, "opt_cnt": opt_cnt, "val": val, "vis": vis, "en": en, "owner": owner,
        }
    return slots


def read_h265(gc, port_base: int, syms: dict[str, int], ps: int, off: dict[str, int]) -> dict:
    del port_base, syms
    raw_q = gc.read(ps + off["h265"], 52)
    lock, rev, st, owner, gen, bound, lease, lidx, lsrc, ltgt, lres, app = struct.unpack("<6IQ5I", raw_q)
    raw_h = gc.read(ps + off["h265_hook"], 40)
    seq, act, num, den, rmin, rmax, key, pad, rows = struct.unpack("<8IQ", raw_h)
    return {
        "bound": bound, "rev": rev, "tier": st & 7, "hook_seq": seq,
        "hook_active": act, "num": num, "den": den,
        "eligible_rows": hex(rows), "last_src": lsrc, "last_tgt": ltgt, "applied": app,
    }


def read_nraw(gc, port_base: int, syms: dict[str, int], ps: int, off: dict[str, int]) -> dict:
    del port_base, syms
    raw_n = gc.read(ps + off["nraw"], 76)
    vals = struct.unpack("<6IQ11I", raw_n)
    phase, bound, tier = vals[0], vals[4], vals[5]
    hseq, hval, hrev = struct.unpack("<3I", gc.read(ps + off["nraw_hook"], 12))
    pbase = ps + off["nraw_hook"] + off["nh_words"]
    p_tier = struct.unpack("<I", gc.read(pbase + off["ps_tier"], 4))[0]
    fden = struct.unpack("<I", gc.read(pbase + off["ps_fden"], 4))[0]
    ousable = struct.unpack("<I", gc.read(pbase + off["ps_ousable"], 4))[0]
    cap_idx = struct.unpack("<I", gc.read(pbase + off["ps_cap"], 4))[0]
    factors = struct.unpack("<9I", gc.read(pbase + off["ps_f10"], 36))
    lmap = struct.unpack("<36I", gc.read(pbase + off["ps_lmap"], 144))
    omap = struct.unpack("<36I", gc.read(pbase + off["ps_omap"], 144))

    def calc_b(idx: int, w: int, h: int) -> int:
        if not fden or idx >= 9:
            return 0
        return (((factors[idx] * w * h) // fden) + 511) & ~511

    m2 = lmap[p_tier * 9 + 2] if p_tier < 4 else 0
    m7 = lmap[p_tier * 9 + 7] if p_tier < 4 else 0
    om2 = omap[p_tier * 9 + 2] if p_tier < 4 else 0
    og_eff = cap_idx if (hval and p_tier < 4 and calc_b(om2, 6060, 4040) > ousable) else om2
    return {
        "bound": bound, "phase": phase, "tier": (-1 if tier == 0xFFFFFFFF else tier),
        "hook_seq": hseq, "hook_valid": hval, "hook_rev": hrev,
        "policy_tier": p_tier, "factor_den": fden,
        "map_orig2": m2, "map_orig7": m7, "open_map_orig2": om2,
        "bytes_6060x3410_orig2": calc_b(m2, 6060, 3410) if hval and p_tier < 4 else 0,
        "bytes_6060x3410_orig7": calc_b(m7, 6060, 3410) if hval and p_tier < 4 else 0,
        "bytes_4040x2276_orig2": calc_b(m2, 4040, 2276) if hval and p_tier < 4 else 0,
        "bytes_6060x4040_og_orig2": calc_b(og_eff, 6060, 4040) if hval and p_tier < 4 else 0,
    }


def read_raw_pc(gc, port_base: int, syms: dict[str, int], ps: int) -> dict:
    pbuf = gc.MSG + 0x400
    gc.write(pbuf, b"raw_precapture\0\0")
    allowed = x0_int(gc.call(port_base + syms["fx_z63_fenestra_feature_allowed"], ps, pbuf, timeout=5.0))
    pv_buf = gc.MSG + 0x440
    gc.write(pv_buf, b"\0" * 16)
    gc.call(port_base + syms["fx_z63_pc_diag"], ps, pv_buf, pv_buf + 4, pv_buf + 8, timeout=5.0)
    pv, fm, mc = struct.unpack("<3I", gc.read(pv_buf, 12))
    diag_ex = []
    if "fx_z63_pc_diag_ex" in syms:
        ex_buf = gc.MSG + 0x460
        gc.write(ex_buf, b"\0" * 40)
        gc.call(port_base + syms["fx_z63_pc_diag_ex"], ex_buf, timeout=5.0)
        diag_ex = list(struct.unpack("<9I", gc.read(ex_buf, 36)))
    hsfc = x0_int(gc.call(port_base + syms["fx_z63_pc_hsfc"], timeout=5.0))
    sh = gc.MSG + 0x100
    gc.write(sh, b"\0" * 0x400)
    gc.write(sh + 0x0c, struct.pack("<I", 0))
    gc.write(sh + 0xdc, struct.pack("<I", 3))
    c_rawjpeg = x0_int(gc.call(port_base + syms["fx_z63_pc_combo_enabled"], 6, sh, timeout=5.0))
    gc.write(sh + 0x0c, struct.pack("<I", 1))
    c_rawonly = x0_int(gc.call(port_base + syms["fx_z63_pc_combo_enabled"], 6, sh, timeout=5.0))
    return {
        "allowed": allowed, "plan_valid": pv, "frame_mode": fm, "mark_calls": mc,
        "hsfc": hsfc, "combo_rawjpeg_c15": c_rawjpeg, "combo_rawonly_c15": c_rawonly,
        "diag_ex": diag_ex,
    }


def click_and_settle(qc, gdb_port: int, qmp, port_base: int, syms: dict[str, int], ps: int,
                     off: dict[str, int], row_id: str, reader, group_ids, match_fn,
                     max_polls: int = 12, poll_s: float = 1.8) -> dict:
    gc = qc.GuestCall(gdb_port)
    try:
        m2 = list_menu2(gc, ps, off)
        if row_id not in m2:
            gc.restore()
            return {"error": f"missing row {row_id}", "rows": sorted(m2.keys())}
        rc = x0_int(gc.call(port_base + syms["z63_menu2_select"], m2[row_id]["addr"], timeout=5.0))
        m2_imm = list_menu2(gc, ps, off)
        imm_ui = {k: m2_imm[k]["val"] for k in group_ids if k in m2_imm}
        imm_active = [k for k, v in imm_ui.items() if v == 1]
        t0 = x0_int(gc.call(port_base + syms["fx_card_boot_clock_ms"], 0, timeout=5.0))
        gc.restore()
    finally:
        gc.close()
    last_state = None
    last_ui: dict[str, int] = {}
    t1 = t0
    settled = False
    polls = 0
    for polls in range(1, max_polls + 1):
        qmp.cmd("cont")
        time.sleep(poll_s)
        gc = qc.GuestCall(gdb_port)
        try:
            t1 = x0_int(gc.call(port_base + syms["fx_card_boot_clock_ms"], 0, timeout=5.0))
            last_state = reader(gc, port_base, syms, ps, off)
            m2 = list_menu2(gc, ps, off)
            last_ui = {k: m2[k]["val"] for k in group_ids if k in m2}
            gc.restore()
        finally:
            gc.close()
        active_rows = [k for k, v in last_ui.items() if v == 1]
        if match_fn(last_state) and active_rows == [row_id] and all(v in (0, 1) for v in last_ui.values()):
            settled = True
            break
    return {
        "clicked": row_id, "select_rc": rc, "imm_active": imm_active,
        "imm_double": len(imm_active) > 1, "t0": t0, "t1": t1, "adv_ms": t1 - t0,
        "polls": polls, "settled": settled, "state": last_state, "ui_vals": last_ui,
    }


def run_verify(qc, gdb_port: int, qmp, syms: dict[str, int], off: dict[str, int], ar_mode: str) -> dict:
    res: dict = {"ar_mode": ar_mode}
    gc = qc.GuestCall(gdb_port)
    try:
        veneer_target = struct.unpack("<Q", gc.read(0x401a0010, 8))[0]
        port_base = veneer_target - syms["z63_port_gate"]
        ps = struct.unpack("<Q", gc.read(qc.CTRL + 8, 8))[0]
        gate = gc.u32(qc.CTRL + 4)
        if ar_mode == "ar2":
            gc.write(qc.CTRL + 4, struct.pack("<I", gate | FX_BOOT_GATE_APP_READY_SEEN))
        else:
            gc.write(qc.CTRL + 4, struct.pack("<I", gate & ~FX_BOOT_GATE_APP_READY_SEEN))
        res["port_base"] = hex(port_base)
        res["port_state"] = hex(ps)
        gc.restore()
    finally:
        gc.close()

    qmp.cmd("cont")
    time.sleep(5.5)

    gc = qc.GuestCall(gdb_port)
    try:
        res["heap_reserved"] = gc.u32(port_base + syms["heap_reserved"])
        res["heap_budget"] = 4 * 1024 * 1024
        res_cnt = x0_int(gc.call(port_base + syms["fx_z63_plugin_result_count"], ps, timeout=10.0))
        entered = 0
        failed_list = []
        buf = gc.MSG + 0x100
        for i in range(res_cnt):
            gc.write(buf, b"\0" * 64)
            gc.call(port_base + syms["fx_z63_plugin_result_get"], ps, i, buf, timeout=10.0)
            name = gc.read(buf, 32).split(b"\0", 1)[0].decode("ascii", "replace")
            st, rc = struct.unpack("<II", gc.read(buf + 32, 8))
            if st == 3 and rc == 0:
                entered += 1
            else:
                failed_list.append({"name": name, "stage": st, "rc": rc})
        res["entered_count"] = entered
        res["plugin_result_count"] = res_cnt
        res["failed_plugins"] = failed_list
        gc.call(port_base + syms["fx_z63_menu_page"], 2, 690, timeout=10.0)
        gc.restore()
    finally:
        gc.close()

    qmp.cmd("cont")
    time.sleep(2.5)

    gc = qc.GuestCall(gdb_port)
    try:
        res["ar_src"] = x0_int(gc.call(port_base + syms["fx_z63_port_app_ready_src"], timeout=5.0))
        res["app_ready"] = gc.u32(ps + off["app_ready"])
        res["armed_mask"] = hex(struct.unpack("<Q", gc.read(ps + off["armed_mask"], 8))[0])
        menu_pages = {}
        for key, pid in (("setup", 690), ("ext", 0x7000), ("video_cat", 0x7015),
                         ("video_native", 0x10a), ("nraw_opt", 0x7005), ("h265_opt", 0x7004)):
            pg = x0_int(gc.call(port_base + syms["fx_z63_menu_page"], 2, pid, timeout=10.0))
            desc = struct.unpack("<Q", gc.read(pg + 0x50, 8))[0] if pg else 0
            cnt = struct.unpack("<H", gc.read(desc + 0x20, 2))[0] if desc else 0
            entry: dict = {"page_ptr": hex(pg), "rows": cnt}
            if key == "video_native" and desc and cnt >= 11:
                rows_ptr = struct.unpack("<Q", gc.read(desc + 0x10, 8))[0]
                r9 = struct.unpack("<11I", gc.read(rows_ptr + 9 * 44, 44))
                r10 = struct.unpack("<11I", gc.read(rows_ptr + 10 * 44, 44))
                entry["row9_id"] = hex(r9[6])
                entry["row10_id"] = hex(r10[6])
            menu_pages[key] = entry
        res["menu_pages"] = menu_pages
        cbuf, dbuf = gc.MSG + 0x200, gc.MSG + 0x220
        gc.call(port_base + syms["fx_z63_menu_cat_stats"], ps, cbuf, dbuf, timeout=5.0)
        res["cat_counts"] = list(struct.unpack("<4I", gc.read(cbuf, 16)))
        res["decl_counts"] = list(struct.unpack("<4I", gc.read(dbuf, 16)))
        m2 = list_menu2(gc, ps, off)
        res["menu2_rows"] = sorted(m2.keys())
        res["menu2_count"] = len(m2)
        res["menu2_meta"] = {k: {"place": v["place"], "ctrl": v["ctrl"], "val": v["val"]} for k, v in sorted(m2.items())}
        res["raw_pc"] = read_raw_pc(gc, port_base, syms, ps)
        gc.restore()
    finally:
        gc.close()

    h265_ids = ("h265.t100", "h265.t60", "h265.t45", "h265.t30", "h265.t20")
    h265_expect = (
        ("h265.t60", lambda s: s["hook_active"] == 1 and s["tier"] == 1 and s["num"] == 60 and s["den"] == 100),
        ("h265.t45", lambda s: s["hook_active"] == 1 and s["tier"] == 2 and s["num"] == 45 and s["den"] == 100),
        ("h265.t30", lambda s: s["hook_active"] == 1 and s["tier"] == 3 and s["num"] == 30 and s["den"] == 100),
        ("h265.t20", lambda s: s["hook_active"] == 1 and s["tier"] == 4 and s["num"] == 20 and s["den"] == 100),
        ("h265.t100", lambda s: s["hook_active"] == 0 and s["tier"] == 0 and s["num"] == 1 and s["den"] == 1),
    )
    res["h265_steps"] = [
        click_and_settle(qc, gdb_port, qmp, port_base, syms, ps, off, rid, read_h265, h265_ids, fn)
        for rid, fn in h265_expect
    ]

    nraw_ids = ("nraw.off", "nraw.high", "nraw.fine", "nraw.norm", "nraw.bas")
    nraw_expect = (
        ("nraw.high", lambda s: s["hook_valid"] == 1 and s["tier"] == 3 and s["bytes_6060x3410_orig2"] == 7749632 and s["bytes_6060x4040_og_orig2"] == 6120960),
        ("nraw.fine", lambda s: s["hook_valid"] == 1 and s["tier"] == 1 and s["bytes_6060x3410_orig2"] == 5166592 and s["bytes_6060x3410_orig7"] == 5166592),
        ("nraw.norm", lambda s: s["hook_valid"] == 1 and s["tier"] == 2 and s["bytes_6060x3410_orig2"] == 3874816 and s["bytes_6060x3410_orig7"] == 3874816),
        ("nraw.bas", lambda s: s["hook_valid"] == 1 and s["tier"] == 0 and s["bytes_6060x3410_orig2"] == 2583552 and s["bytes_6060x3410_orig7"] == 2583552),
        ("nraw.off", lambda s: s["tier"] == -1),
    )
    res["nraw_steps"] = [
        click_and_settle(qc, gdb_port, qmp, port_base, syms, ps, off, rid, read_nraw, nraw_ids, fn)
        for rid, fn in nraw_expect
    ]
    res["any_double_highlight"] = any(s.get("imm_double") for s in (res["h265_steps"] + res["nraw_steps"]))
    res["all_menu_steps_settled"] = (
        all(s.get("settled") for s in res["h265_steps"]) and
        all(s.get("settled") for s in res["nraw_steps"])
    )

    gc = qc.GuestCall(gdb_port)
    try:
        dbuf = gc.MSG + 0x1800
        gc.write(dbuf, b"\0" * 4096)
        dlen = x0_int(gc.call(port_base + syms["diag_build"], ps, dbuf, 4096, timeout=10.0))
        res["diag_text"] = gc.read(dbuf, min(dlen, 4096)).decode("utf-8", "replace")
        routes_addr = port_base + syms["fx_card_port_routes"]
        undo_addr = port_base + syms["k_page_undo"]
        undo_cnt = gc.u32(port_base + syms["k_page_undo_count"])
        tr_fn = port_base + syms["fx_card_boot_translation"]
        raw_routes = gc.read(routes_addr, ROUTE_COUNT * 24)
        routes = [struct.unpack("<QIIII", raw_routes[i * 24:(i + 1) * 24]) for i in range(ROUTE_COUNT)]
        msg = gc.MSG
        gc.write(msg, b"\0" * 0x40)
        gc.write(msg + 32, struct.pack("<I", 0x8))
        gc.call(qc.STOCK_DISPATCH, msg, 1, timeout=30.0)
        res["routes_restored"] = sum(1 for (g, site, bef, lnk, rsv) in routes if gc.u32(site) == bef)
        res["routes_total"] = ROUTE_COUNT
        raw_undo_after = gc.read(undo_addr, undo_cnt * 24) if undo_cnt else b""
        restored_pages = 0
        restored_flags = 0
        for i in range(undo_cnt):
            va, orig_pa, orig_attr, rest_flag = struct.unpack("<QQIB3x", raw_undo_after[i * 24:(i + 1) * 24])
            if rest_flag == 1:
                restored_flags += 1
            cur_tr = x0_int(gc.call(tr_fn, va, 0, timeout=5.0))
            if (cur_tr & 1) == 0 and (cur_tr & PHYS_MASK) == orig_pa:
                restored_pages += 1
        res["undo_count"] = undo_cnt
        res["pages_restored"] = restored_pages
        res["pages_restored_flags"] = restored_flags
        gc.restore()
    finally:
        gc.close()
    return res


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--package", type=Path, required=True, help="Card package directory containing FENESTRA/")
    ap.add_argument("--cfgs", type=Path, required=True, help="Directory holding GATE.CFG and optional cfg files")
    ap.add_argument("--repo", type=Path, default=Path(__file__).resolve().parents[1])
    ap.add_argument("--port-elf", type=Path, required=True)
    ap.add_argument("--coldboot-py", type=Path, default=os.environ.get("FENESTRA_QEMU_COLD_PY"))
    ap.add_argument("--ar-mode", choices=("ar2", "ar3"), required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()

    if not args.coldboot_py:
        raise SystemExit("set --coldboot-py or FENESTRA_QEMU_COLD_PY")
    clang = env_tool("FENESTRA_CLANG", "clang")
    nm = env_tool("FENESTRA_NM", "llvm-nm")
    objcopy = env_tool("FENESTRA_OBJCOPY", "llvm-objcopy")
    lock_path = Path(os.environ.get("FENESTRA_QEMU_LOCK", Path(tempfile.gettempdir()) / "fenestra-qemu.lock"))

    qc = load_coldboot(Path(args.coldboot_py))
    work = args.work
    work.mkdir(parents=True, exist_ok=True)
    stage_root = work / "stage"
    stage = stage_root / "FENESTRA"
    if stage_root.exists():
        shutil.rmtree(stage_root)
    shutil.copytree(args.package / "FENESTRA", stage,
                    ignore=shutil.ignore_patterns("*.manifest.json"))
    for name in ("GATE.CFG", "MODULES.CFG", "LUT.CFG", "FN3.CFG", "S_236BBD.0", "B_236BBD.FLG"):
        src = args.cfgs / name
        if src.exists():
            shutil.copy2(src, stage / name)

    syms = read_syms(nm, args.port_elf)
    off = get_port_offsets(args.repo, clang, objcopy, work)
    token = f"verify-{args.ar_mode}-{os.getpid()}"
    started = time.monotonic()
    while True:
        try:
            fd = os.open(lock_path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            os.write(fd, token.encode("utf-8"))
            os.close(fd)
            break
        except FileExistsError:
            if time.monotonic() - started >= 600:
                raise SystemExit("qemu lock busy")
            time.sleep(2)
    try:
        flow = qc.load_flow()
        eg, store = qc.ensure_installed(work)
        card = work / "card.raw"
        flow.build_mbr_fat32(qc.package_tree(stage_root), card)
        run_dir = work / "run"
        if run_dir.exists():
            shutil.rmtree(run_dir)
        run_dir.mkdir(parents=True)
        for name in ("snor.bin", "nand.img"):
            shutil.copyfile(qc.FIXTURES / name, run_dir / name)

        gdb_port = qc.free_port()
        state: dict = {"done": False}
        orig_popen = flow.subprocess.Popen

        def popen(cmd, *a, **kw):
            if isinstance(cmd, list) and any(str(x).startswith("nikon-z63") for x in cmd):
                cmd = list(cmd) + ["-gdb", f"tcp:127.0.0.1:{gdb_port}"]
            return orig_popen(cmd, *a, **kw)

        flow.subprocess.Popen = popen
        orig_cmd = flow.Qmp.cmd

        def cmd(self, execute, **kw):
            if execute == "quit" and not state["done"]:
                state["done"] = True
                try:
                    state["verify"] = run_verify(qc, gdb_port, self, syms, off, args.ar_mode)
                except Exception:
                    import traceback
                    state["verify"] = {"error": traceback.format_exc()}
            return orig_cmd(self, execute, **kw)

        flow.Qmp.cmd = cmd
        saved_stdout, sys.stdout = sys.stdout, None
        try:
            flow.cmd_run(argparse.Namespace(
                qemu=str(qc.QEMU), bios=str(eg), store=str(store), card=str(card),
                sd_image=None, sd_card=False, fixtures=str(qc.FIXTURES), nand=None,
                run_dir=str(run_dir), port=qc.free_port(), timeout=180, settle=10.0,
                icount=0, minimal=False, no_store_prop=False,
                style="default", keys="", key_delay=4.0, machine_extra="",
            ))
        finally:
            sys.stdout = saved_stdout
        result = json.loads((run_dir / "result.json").read_text(encoding="utf-8"))
        out = {
            "cold_phase": result.get("phase"),
            "cold_ready_seconds": result.get("ready_seconds"),
            "verify": state.get("verify", {}),
        }
        args.out.write_text(json.dumps(out, indent=2), encoding="utf-8")
        v = out["verify"]
        summary = {
            "cold_phase": out["cold_phase"],
            "ar_src": v.get("ar_src"),
            "entered": v.get("entered_count"),
            "total": v.get("plugin_result_count"),
            "heap_reserved": v.get("heap_reserved"),
            "menu2_count": v.get("menu2_count"),
            "menu2_rows": v.get("menu2_rows"),
            "video_native": v.get("menu_pages", {}).get("video_native"),
            "decl_counts": v.get("decl_counts"),
            "any_double_highlight": v.get("any_double_highlight"),
            "all_menu_steps_settled": v.get("all_menu_steps_settled"),
            "routes_restored": f"{v.get('routes_restored')}/{v.get('routes_total')}",
            "pages_restored": f"{v.get('pages_restored')}/{v.get('undo_count')}",
            "error": v.get("error"),
        }
        print(json.dumps(summary, indent=2))
        ok = (
            out["cold_phase"] == 4
            and v.get("error") is None
            and v.get("entered_count") == v.get("plugin_result_count")
            and not v.get("any_double_highlight")
            and v.get("all_menu_steps_settled") is True
            and v.get("routes_restored") == v.get("routes_total")
            and v.get("pages_restored") == v.get("undo_count")
        )
        return 0 if ok else 1
    finally:
        try:
            if lock_path.exists() and token in lock_path.read_text(encoding="utf-8"):
                lock_path.unlink()
        except Exception:
            pass


if __name__ == "__main__":
    raise SystemExit(main())
