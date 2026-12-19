"""Verify Camera sounds WAV shutter labels exist in MiSans and fit the row."""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import re
import struct
import sys

ROOT = Path(__file__).resolve().parents[1]
MENU = ROOT / "src" / "platform" / "z63_c201" / "menu.c"

# Latest packaged ZH_CN.HIF glyph layout is 2048 em; C2.01 Camera sounds rows
# use a 58 px row step and 1024 px full-width display with 24 px side margins.
HIF_EM = 2048
ROW_STEP_PX = 58
DISPLAY_WIDTH_PX = 1024
MARGIN_X_PX = 24
TRAILING_RESERVE_PX = 64
MAX_LABEL_PX = DISPLAY_WIDTH_PX - 2 * MARGIN_X_PX - TRAILING_RESERVE_PX
HALFWIDTH_EXTRA = {0x00A0, 0x00B0, 0x00B1, 0x00D7, 0x2212}

REQUIRED = (
    "卡内 WAV 快门声",
    "卡内 WAV: 关闭",
    "卡内 WAV: 1",
    "卡内 WAV: 2",
    "卡内 WAV: 3",
    "卡内 WAV: 4",
    "关闭",
    "WAV 1",
    "WAV 2",
    "WAV 3",
    "WAV 4",
    "试听自定义快门声",
    "自定义快门音量",
    "自定义音量: 低",
    "自定义音量: 中",
    "自定义音量: 高",
    "低",
    "中",
    "高",
)


def find_ttf() -> Path | None:
    candidates = []
    env = os.environ.get("FENESTRA_MISANS_TTF")
    if env:
        candidates.append(Path(env))
    candidates.extend((
        ROOT / "fonts" / "MiSans-Regular.ttf",
    ))
    for path in candidates:
        if path.is_file():
            return path
    return None


def find_eg() -> Path | None:
    env = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201")
    candidates = [Path(env)] if env else []
    for path in candidates:
        if path.is_file():
            return path
    return None


def hif_codepoints(data: bytes) -> set[int]:
    if data[:4] != b"hif\x01":
        raise ValueError("bad HIF magic")
    cmap, loca, glyf = struct.unpack_from("<III", data, 0x28)
    if not (0x34 <= cmap < loca < glyf < len(data)):
        raise ValueError("bad HIF table offsets")
    count = struct.unpack_from("<H", data, cmap)[0]
    cps: set[int] = set()
    for i in range(count):
        cp, _gid, n = struct.unpack_from("<HHH", data, cmap + 2 + i * 6)
        cps.update(range(cp, cp + n))
    return cps


def extract_labels(text: str) -> tuple[list[str], dict[str, list[str]]]:
    start = text.index("static const uint16_t wav_title[]")
    end = text.index("static const uint32_t nraw_option_tier")
    block = text[start:text.index("static const uint16_t log_choice", start)]
    block += text[text.index("static const uint16_t wav_preview", start):end]
    labels = re.findall(r'u"([^"]*)"', block)
    arrays: dict[str, list[str]] = {}
    for name, cap, body in re.findall(
        r"static const uint16_t (wav_[a-z_]+)\[\d+\](?:\[\d+\])?\[(\d+)\] = "
        r"\{(.*?)\};",
        block,
        flags=re.S,
    ):
        literals = re.findall(r'u"([^"]*)"', body)
        if any(len(item) + 1 > int(cap) for item in literals):
            raise ValueError(f"{name} literal exceeds array capacity {cap}")
        arrays[name] = literals
    return labels, arrays


def advances(ttf_path: Path, labels: list[str]):
    from fontTools.ttLib import TTFont

    tt = TTFont(str(ttf_path), fontNumber=0)
    cmap = tt.getBestCmap()
    hmtx = tt["hmtx"]
    em_scale = float(HIF_EM) / float(tt["head"].unitsPerEm)
    missing = sorted({ch for label in labels for ch in label
                      if ord(ch) not in cmap and ord(ch) > 0x7F})
    widths = []
    for label in labels:
        units = 0
        for ch in label:
            cp = ord(ch)
            glyph = cmap.get(cp)
            if glyph is None:
                continue
            raw = hmtx[glyph][0] * em_scale
            if 0x30 <= cp <= 0x39:
                hadv = 1024
            elif 0x20 <= cp <= 0x7E or cp in HALFWIDTH_EXTRA:
                sx = 0.80
                if raw * sx > 1024.0:
                    sx = 1024.0 / raw
                hadv = min(1024, int(round(raw * sx)))
            else:
                hadv = int(round(raw))
            units += hadv
        widths.append((label, units, units * ROW_STEP_PX / HIF_EM))
    return missing, widths


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ttf", type=Path, default=find_ttf())
    parser.add_argument("--build-hif", action="store_true",
                        help="also generate a HIF from repo scan and verify it")
    parser.add_argument("--hif", type=Path,
                        help="verify an existing HIF covers all WAV labels")
    args = parser.parse_args()

    errors: list[str] = []
    labels, arrays = extract_labels(MENU.read_text(encoding="utf-8"))
    for required in REQUIRED:
        if required not in labels:
            errors.append(f"menu.c missing WAV label {required!r}")
    if len(arrays) < 4:
        errors.append(f"expected 4 bounded WAV arrays, got {sorted(arrays)}")
    if args.ttf is None or not args.ttf.is_file():
        errors.append("MiSans TTF not found (set FENESTRA_MISANS_TTF)")
    else:
        try:
            missing, widths = advances(args.ttf, labels)
        except Exception as error:  # noqa: BLE001
            errors.append(f"cannot read MiSans TTF {args.ttf}: {error}")
            missing, widths = [], []
        if missing:
            errors.append(f"MiSans TTF missing glyphs: {missing}")
        widest = max(widths, key=lambda row: row[1], default=("", 0, 0.0))
        for label, units, pixels in widths:
            if pixels > MAX_LABEL_PX:
                errors.append(
                    f"label {label!r} width {pixels:.1f}px > {MAX_LABEL_PX}px"
                )
        print(f"MiSans TTF: {args.ttf}")
        print(f"Labels checked: {len(labels)}, widest={widest[0]!r} "
              f"{widest[1]} units ({widest[2]:.1f}px at {ROW_STEP_PX}px row, "
              f"limit {MAX_LABEL_PX}px)")
        if args.build_hif:
            tool = Path(os.environ.get(
                "FENESTRA_TTF2HIF",
                ROOT / "tools" / "ttf2hif.py",
            ))
            eg = find_eg()
            if not tool.is_file() or eg is None:
                errors.append("ttf2hif.py or EG image unavailable for --build-hif")
            else:
                import importlib.util

                spec = importlib.util.spec_from_file_location("ttf2hif_check", tool)
                module = importlib.util.module_from_spec(spec)
                spec.loader.exec_module(module)
                out = ROOT / "build" / "z63-wav-font-check" / "ZH_CN.HIF"
                out.parent.mkdir(parents=True, exist_ok=True)
                module.build_zh_cn_hif(
                    args.ttf, eg, out, None, "ui",
                    # ttf2hif skips absolute paths containing an ancestor named out.
                    (Path(os.path.relpath(ROOT / "src")),), x_scale=1.0,
                )
                cps = hif_codepoints(out.read_bytes())
                missing_hif = sorted({
                    ch for label in labels for ch in label
                    if ord(ch) >= 0x80 and ord(ch) not in cps
                })
                if missing_hif:
                    errors.append(f"generated HIF missing WAV glyphs: {missing_hif}")
                print(f"Generated HIF: {out} ({out.stat().st_size} B), "
                      f"missing={missing_hif}")
    if args.hif:
        cps = hif_codepoints(args.hif.read_bytes())
        missing = sorted({
            ch for label in labels for ch in label
            if ord(ch) >= 0x80 and ord(ch) not in cps
        })
        print(f"HIF {args.hif}: missing={missing}")
        if missing:
            errors.append(f"{args.hif} missing WAV glyphs: {missing}")

    if errors:
        for error in errors:
            print("FAIL:", error)
        return 1
    print("check_z63_wav_shutter_font: PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
