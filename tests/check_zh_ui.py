#!/usr/bin/env python3
"""Verify the localized UI sources, 14 .wlm packages and MiSans ZH_CN.HIF."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
HIF_MAX_ASSET_BYTES = 0x00200000  # resources.c ASSET_FILE_MAX
STOCK_PUA = (0xE78D, 0xE78E, 0xE78F, 0xE790, 0xE791, 0xE793, 0xE796)
WLMS = (
    "ai_model_switch", "battery_guard", "cfgmenu", "compose", "false_color",
    "gyro_gcsv", "h265_quality", "nraw_tier", "paired_hdr", "photo_presets",
    "prores_ctrl", "r3d_ne", "raw_quality", "video_color_lut",
)
LEGACY_ENGLISH = (
    b"Check modules", b"Checking modules", b"Restart to check modules",
    b"Enable: Off", b"Reset unavailable", b"Open Gate: armed",
    b"N-RAW: Basic", b"Restore stock", b"Refresh status", b"Status unavailable",
    b"Auto export on", b"Read-only while recording", b"Paired exposure",
    b"Battery guard", b"Compose guide", b"Choose Read configuration",
    b"Next page", b"UI unavailable; Retry", b"Search modules",
)
UI_SOURCES = (
    "src/platform/z63_c201/menu.c",
    "src/platform/z63_c201/ai_menu.c",
    "src/platform/z63_c201/af_overlay_menu.c",
    "src/platform/z63_c201/pixel_shift.c",
    "src/platform/z63_c201/pixel_shift_menu.c",
    "src/platform/z63_c201/photo_menu.c",
    "src/platform/z63_c201/sound_layout.c",
    "src/platform/z63_c201/menu_layout.c",
    "src/native_ui.c",
    "src/native_ui_pager.c",
    "src/native_ui_reader.c",
    "src/module_manager.c",
    "adapters/fenestra/assets_module.c",
)


def hif_codepoints(data: bytes) -> set[int]:
    if data[:4] != b"hif\x01":
        raise ValueError("bad HIF magic")
    cmap, loca, glyf = struct.unpack_from("<III", data, 0x28)
    if not (0x34 <= cmap < loca < glyf < len(data)):
        raise ValueError("bad HIF table offsets")
    count = struct.unpack_from("<H", data, cmap)[0]
    if count < 2 or cmap + 2 + count * 6 > loca:
        raise ValueError("bad HIF cmap")
    cps: set[int] = set()
    for i in range(count):
        cp, _gid, n = struct.unpack_from("<HHH", data, cmap + 2 + i * 6)
        cps.update(range(cp, cp + n))
    return cps


def hif_advances(data: bytes) -> dict[int, int]:
    """Return codepoint -> horizontal advance (HIF units, 2048 = one em)."""
    if data[:4] != b"hif\x01":
        raise ValueError("bad HIF magic")
    cmap, loca, glyf = struct.unpack_from("<III", data, 0x28)
    if not (0x34 <= cmap < loca < glyf < len(data)):
        raise ValueError("bad HIF table offsets")
    defaults = struct.unpack_from("<HHH", data, 24)
    count = struct.unpack_from("<H", data, cmap)[0]
    cp_gid: dict[int, int] = {}
    for i in range(count):
        cp, gid, n = struct.unpack_from("<HHH", data, cmap + 2 + i * 6)
        for k in range(n):
            cp_gid[cp + k] = gid + k
    chunks: list[tuple[int, int, tuple[int, ...]]] = []
    nchunks = struct.unpack_from("<H", data, loca)[0]
    off = loca + 2
    for _ in range(nchunks):
        first, base, n = struct.unpack_from("<HIH", data, off)
        off += 8
        rels = struct.unpack_from(f"<{n}H", data, off)
        off += 2 * n
        chunks.append((first, base, rels))
    advances: dict[int, int] = {}
    for cp, gid in cp_gid.items():
        goff = None
        for first, base, rels in chunks:
            if first <= gid < first + len(rels):
                goff = glyf + base + rels[gid - first]
                break
        if goff is None or goff + 2 > len(data):
            advances[cp] = 0
            continue
        flags = struct.unpack_from("<H", data, goff)[0]
        mode = (flags >> 7) & 3
        if mode == 3:
            explicit = goff + 2 + (2 if (flags & 2) else 0)
            advances[cp] = struct.unpack_from("<h", data, explicit)[0]
        else:
            advances[cp] = defaults[mode]
    return advances


def string_literals(text: str) -> list[str]:
    return re.findall(r'"((?:[^"\\]|\\.)*)"', text)


def wlm_text_blob(blob: bytes) -> bytes:
    """Return raw WLM bytes plus UTF-8 bytes reconstructed from AArch64 MOVZ/MOVK immediates.

    Clang -O2 frequently folds short UTF-8 string literals into MOVZ/MOVK immediate stores inside
    executable segments rather than emitting .rodata constants.
    """
    out = bytearray(blob)
    if len(blob) < 128 or blob[:8] != b"FENESTRA":
        return bytes(out)
    hdr_bytes = struct.unpack_from("<I", blob, 12)[0]
    nseg = struct.unpack_from("<I", blob, 100)[0]
    if hdr_bytes + nseg * 24 > len(blob):
        return bytes(out)
    for idx in range(nseg):
        _vaddr, off, fsz, _msz, perm, _align = struct.unpack_from("<6I", blob, hdr_bytes + idx * 24)
        if not (perm & 4) or off + fsz > len(blob):
            continue
        regs: dict[int, int] = {}
        for pos in range(off, off + fsz - 3, 4):
            word = struct.unpack_from("<I", blob, pos)[0]
            opc = (word >> 29) & 3
            if (word & 0x1F800000) == 0x12800000 and opc in (2, 3):
                rd = word & 31
                hw = (word >> 21) & 3
                imm16 = (word >> 5) & 0xFFFF
                is64 = (word >> 31) & 1
                if opc == 2:
                    regs[rd] = imm16 << (hw * 16)
                else:
                    regs[rd] = (regs.get(rd, 0) & ~(0xFFFF << (hw * 16))) | (imm16 << (hw * 16))
                out += regs[rd].to_bytes(8 if is64 else 4, "little")
    return bytes(out)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--card-dir", type=Path,
                    default=ROOT / "out" / "zhfont-misans-ui" / "card" / "FENESTRA")
    ap.add_argument("--wlm-src", type=Path, default=ROOT / "wlm-src")
    args = ap.parse_args()
    card = args.card_dir
    errors: list[str] = []

    def need(cond: bool, msg: str) -> None:
        if not cond:
            errors.append(msg)

    hif_path = card / "FONTS" / "ZH_CN.HIF"
    need(hif_path.is_file(), f"missing {hif_path}")
    if hif_path.is_file():
        hif = hif_path.read_bytes()
        need(len(hif) < HIF_MAX_ASSET_BYTES, f"HIF {len(hif)} exceeds ASSET_FILE_MAX")
        cps = hif_codepoints(hif)
        need(all(cp in cps for cp in STOCK_PUA), "HIF lost stock PUA icon coverage")
        ui_chars: set[int] = set()
        sources = [ROOT / rel for rel in UI_SOURCES]
        sources += sorted(args.wlm_src.rglob("*.c")) + sorted(args.wlm_src.rglob("*.h"))
        for src in sources:
            if not src.is_file():
                continue
            for lit in string_literals(src.read_text(encoding="utf-8", errors="ignore")):
                for ch in lit:
                    if 0x80 <= ord(ch) <= 0xFFFF:
                        ui_chars.add(ord(ch))
            if src.parts[-2:] == ("wlm-src", src.name) or args.wlm_src in src.parents:
                for lit in string_literals(src.read_text(encoding="utf-8", errors="ignore")):
                    if any(ord(ch) > 0x7F for ch in lit):
                        need(len(lit.encode("utf-8")) <= 47,
                             f"WLM literal over 47 B in {src.name}: {lit}")
        missing = sorted(cp for cp in ui_chars if cp not in cps and cp not in STOCK_PUA)
        need(not missing, f"HIF missing UI codepoints: {[hex(cp) for cp in missing]}")

    for pid in WLMS:
        wlm = card / f"{pid}.wlm"
        need(wlm.is_file(), f"missing {wlm.name}")
        if not wlm.is_file():
            continue
        blob = wlm.read_bytes()
        manifest_path = card / f"{pid}.manifest.json"
        if manifest_path.is_file():
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            need(manifest["bytes"] == len(blob), f"{pid} manifest bytes mismatch")
            need(manifest["sha256"] == hashlib.sha256(blob).hexdigest(),
                 f"{pid} manifest sha256 mismatch")
            need(manifest["portable"] is True and manifest["entry_abi"] == 1,
                 f"{pid} is not a portable ABI-1 package")
        text_blob = wlm_text_blob(blob)
        for legacy in LEGACY_ENGLISH:
            need(legacy not in text_blob, f"{pid}.wlm still contains legacy UI text {legacy!r}")
        need(any(0x4E00 <= ord(ch) <= 0x9FFF for ch in text_blob.decode("utf-8", "ignore")),
             f"{pid}.wlm has no Chinese text")

    boot = card / "BOOT.BIN"
    if boot.is_file():
        core = boot.read_bytes()
        for legacy in ("Next page", "Previous page", "Search modules",
                       "Not on card", "After restart", "UI unavailable; Retry",
                       "Document not published", "Cannot lay out document",
                       "Loading..."):
            need(legacy.encode("utf-8") not in core,
                 f"BOOT.BIN still contains legacy UI text {legacy!r}")
        for chinese in ("下一页", "上一页", "搜索模块", "文档未发布", "无法排版文档"):
            need(chinese.encode("utf-8") in core,
                 f"BOOT.BIN lacks UTF-8 text {chinese}")
        for chinese in ("返回", "界面不可用，请重试", "重试"):
            need(chinese.encode("utf-16le") in core,
                 f"BOOT.BIN lacks UTF-16 text {chinese}")

    menu = (ROOT / "src/platform/z63_c201/menu.c").read_text(encoding="utf-8")
    for legacy in ("Check modules", "Enable: Off", "Reset unavailable",
                   "Open Gate: armed", "N-RAW: Basic", u"Back"):
        need(f'u"{legacy}"' not in menu, f"menu.c still contains {legacy!r}")
    need("fx_z63_menu_font" in menu and "Z63_FONT_FID_ZH_CN" in menu,
         "menu.c lacks the MiSans font override hook")
    resources = (ROOT / "src/platform/z63_c201/resources.c").read_text(encoding="utf-8")
    need("fx_z63_assets_font_boot" in resources and "Z63_ASSETS_FONT_PATH" in resources,
         "resources.c lacks boot HIF loading")
    port = (ROOT / "src/platform/z63_c201/port.c").read_text(encoding="utf-8")
    startup = (ROOT / "src/platform/z63_c201/startup.c").read_text(encoding="utf-8")
    need("fx_z63_startup_after_app_ready" in port,
         "port.c must run deferred setup after APP_READY")
    need("fx_card_port_app_ready" in port and "fx_z63_startup_after_app_ready" in startup and
         "fx_z63_assets_font_boot" in startup,
         "APP_READY must gate font and other card setup")
    builder = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
    need("('font', 0x40339f9c" in builder,
         "build_z63_card_port.py lacks the font getter route")

    if errors:
        for err in errors:
            print("FAIL:", err)
        return 1
    print("check_zh_ui: PASS (HIF coverage, 14 WLM packages, font wiring)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
