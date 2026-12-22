#!/usr/bin/env python3
"""Static check: Port menu sources must not hardcode feature rows, text, or positions.

Allowed exceptions (Port-owned system items only):
- Z63_FEATURE_DEBUG_BRIDGE / Z63_FEATURE_CARD_WRITE inside toggle_developer_mode()
  (Port's own USB debug & card-write consent gate).
- z63_feature_catalog() lookup inside z63_menu_declare.c:id_taken()
  (prevents plugin row IDs from colliding with legacy GATE.CFG feature IDs).
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MENU_FILES = [
    ROOT / "src/platform/z63_c201/menu.c",
    ROOT / "src/platform/z63_c201/menu_layout.c",
    ROOT / "src/platform/z63_c201/sdk_services/z63_menu_text.c",
    ROOT / "src/platform/z63_c201/sdk_services/z63_menu_declare.c",
    ROOT / "src/platform/z63_c201/video_native_menu.h",
]

FORBIDDEN_PATTERNS = [
    r"\bZ63_FEATURE_(?!DEBUG_BRIDGE\b|CARD_WRITE\b)[A-Z0-9_]+\b",
    r"\bFEATURE_TOGGLE\s*\(",
    r"\bfeature_toggle_action\s*\(",
    r"\bfx_z63_menu_feature_has_category_row\b",
    r"\bvisible_feature_mask\b",
    r"\bext_feature_label\b",
    r"\bext_feature_help\b",
    r'"S-Log3"',
    r'"Log3G10"',
    r'"N-Log"',
    r'"prores_ctrl"',
    r'"r3d_ne"',
    r'"item51\.nlog_nr"',
    r'"black_level"',
    r'"video_color_lut"',
    r'"ProRes 质量',
    r'"N-RAW 画质',
    r'"H\.265 码率',
    r'"R3D NE"',
    r'"Log 格式:',
    r'"高码率温控',
    r'"3D LUT',
    r'"创意 LUT',
    r'"直通 LUT',
    r'"仅监看',
    r'"仅录制',
    r'"监看\+录制',
    r'"照片联动',
    r'"上一页 \(',
    r'"下一页 \(',
    r'"! 读不到文件',
    r'"! 格式错',
    r'"slog3sgamut3',
    r'"_to_rec709_bt1886',
    r'"_rec2020_n-log',
    r'"red_',
    r"\bLUT_(?:ROW|TITLE|OFF|OPT|SETTINGS|STRENGTH|KIND|MODE|PHOTO_LOG|PREV|NEXT|LIST|TEXT_END|OPTION_PAGE|SETTINGS_PAGE)\w*\b",
    r"\binstall_lut_menus\b",
    r"\blut_list_refresh\b",
    r"\blut_menu\b",
    r"\blut_settings_menu\b",
    r"\bui_lut_list\b",
    r"\bui_list_meta\b",
    r"\bFX_Z63_LUT3D_[A-Z0-9_]+\b",
    r"\bFX_Z63_VIDEO_COLOR_UI_(?:SELECT_LUT|SELECT_LUT_IDX|LUT_LIST|LIST_META|PAGE_STEP|STRENGTH|KIND|PHOTO_LOG|ROUTE|SCAN)\b",
    r"\bFxZ63VideoColor(?:LutList|ListMeta)\b",
    r"\bNLONR_CHOICE\b",
    r"\bnlonr_menu\b",
    r"\bLUT\b",
    r"\binstall_wav_menu\b",
    r"\binstall_blacklevel_menu\b",
    r"\bbuild_va_option_menu\b",
    r"\bWAV_CHOICE\b",
    r"\bBL_CHOICE\b",
    r"\bVA_MODE_CHOICE\b",
    r"\bselect_wav_\w+\b",
    r"\bselect_blacklevel_\w+\b",
    r"\bselect_va_mode_\w+\b",
    r"\bfx_z63_prores_\w+\b",
    r"\bfx_z63_wav_shutter_\w+\b",
    r"\bfx_z63_item51_blacklevel_stills\b",
    r"\bfx_z63_item51_select_blacklevel\b",
    r"\bfx_z63_video_layout_filtered\b",
    r"\bFX_Z63_HANDLER_(?:NRAW|H265|DESQ|PRORES|LOG|NLOG_NR|LUT3D)\b",
    r"\bFX_Z63_VIDEO_FEATURE_\w+\b",
    r"\bphoto_menu\.[ch]\b",
    r"\bfx_z63_photo_(?:image_area|area|tone)_layout\b",
    r"\bfx_z63_photo_sdr_open\b",
    r"\bFX_Z63_PHOTO_SDR_PAGE\b",
    r"\bimage_area_menu\b",
    r"\barea_menu\b",
    r"\btone_menu\b",
    r"\bsdr_menu\b",
    r"\bphoto_installed\b",
    r"\bphoto_stock_\w+\b",
    r"\bfx_z63_photo_tools_menu_allowed\b",
    r"\bframe_page\b",
    r"\bframe_installed\b",
    r"\bFRAME_PAGE_ID\b",
    r"\baf_overlay_menu_project\b",
    r"\bFX_Z63_AF_OVERLAY_PAGE\b",
    r"\bfx_z63_af_overlay_allowed_port\b",
    r"\bDESQ_OPTION_PAGE\b",
    r"\bNLONR_OPTION_PAGE\b",
]

# Matches string literals only when checking feature names/labels.
COMPILED = [re.compile(p) for p in FORBIDDEN_PATTERNS]
CATALOG_USE = re.compile(r"\bz63_feature_catalog\s*\(")
GATE_ENTRIES_USE = re.compile(r"gate->entries")


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//.*", "", text)
    return text


def scan_file(path: Path) -> list[str]:
    violations: list[str] = []
    raw = path.read_text(encoding="utf-8")
    cleaned = strip_comments(raw)
    for lineno, line in enumerate(cleaned.splitlines(), 1):
        for pat in COMPILED:
            m = pat.search(line)
            if m:
                violations.append(f"{path.relative_to(ROOT)}:{lineno}: forbidden token {m.group(0)!r}")
        if GATE_ENTRIES_USE.search(line):
            violations.append(f"{path.relative_to(ROOT)}:{lineno}: menu reads gate->entries directly")
        if CATALOG_USE.search(line) and path.name != "z63_menu_declare.c":
            violations.append(f"{path.relative_to(ROOT)}:{lineno}: menu reads z63_feature_catalog directly")
    return violations


def main() -> int:
    violations: list[str] = []
    for path in MENU_FILES:
        if not path.is_file():
            violations.append(f"missing menu source: {path}")
            continue
        violations.extend(scan_file(path))
    if violations:
        for v in violations:
            print(v, file=sys.stderr)
        print(f"check_port_menu_decl: FAIL ({len(violations)} violation(s))", file=sys.stderr)
        return 1
    print(f"check_port_menu_decl: OK ({len(MENU_FILES)} files, 0 violations)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
