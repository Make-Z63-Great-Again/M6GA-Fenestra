#!/usr/bin/env python3
"""
Inputs: user-supplied fonts and Nikon C2.01 stock glyphs. Uses FontTools (MIT). See SOURCES.md.

Build a Nikon HIF v1.0.2 vector font from TrueType and C2.01 stock glyphs.
"""

from __future__ import annotations

import argparse
from contextlib import ExitStack
import math
from pathlib import Path
import struct
from typing import Dict, Iterable, List, Optional, Tuple

REPO_ROOT = Path(__file__).resolve().parents[1]
DEFAULT_MISANS_PATH = REPO_ROOT / "fonts" / "MiSans-Regular.ttf"
DEFAULT_TTF_PATH = DEFAULT_MISANS_PATH
DEFAULT_OUT_PATH = REPO_ROOT / "out" / "fonts" / "ZH_CN.HIF"
DEFAULT_SCAN_DIRS = (REPO_ROOT,)

EG_XIP_BASE = 0x40160000
STOCK_FID2_VA = 0x42C681A8
STOCK_FID2_SIZE = 317356

STOCK_PUA_CPS = (0xE78D, 0xE78E, 0xE78F, 0xE790, 0xE791, 0xE793, 0xE796)
HALFWIDTH_EXTRA_CPS = {0x00A0, 0x00B0, 0x00B1, 0x00D7, 0x2212}
EXTRA_UI_CHARS = (
    "帧噪锐眸炫锂钛嗯呗啥咋"
    "简体中文字体库加载成功完成取消版本菜单设置确认状态返回关闭开启启用禁用"
    "〇—…·￥™©®✓✕●○■□▲▼◀▶←→↑↓•§±×−—"
    "\u3000\ufffd"
)

# Stock fid=0x02 uses fixed 1024-unit cells for ASCII. Calibrate glyph ink
# separately because MiSans' proportional punctuation widths vary widely.
STOCK_HALF_ADV = 1024
ASCII_UPPER_X_SCALE = 0.75
ASCII_LOWER_X_SCALE = 0.76
ASCII_DIGIT_X_SCALE = 0.87
ASCII_SYMBOL_X_SCALE = 1.0
ASCII_CELL_PAD = 32

# Stock fid=0x02 header constants (Nikon HIF v1.0.2).
HIF_ASCENDER = 1760
HIF_DESCENDER = 288
HIF_MAX_ADV = 2048
HIF_EM_H = 2048
HIF_SCALE_X = 0x00020000
HIF_SCALE_Y = 0x00020000
HIF_DEF_HADV = (2048, 1024, 1170)
HIF_DEF_VADV = (2048, 0, 0)
HIF_UL_POS = -240
HIF_UL_THICK = 96
HIF_HEADER_SIZE = 52  # flags == 0 omits the 3 extra GPOS/GSUB/GDEF offsets
LOCA_MAX_REL = 60000
Y_SHIFT_DEFAULT = 40


def parse_glyf_byte_len(buf: bytes, start: int) -> int:
    """Compute exact serialized byte length of a non-composite HIF glyf entry."""
    p = start
    gf = struct.unpack_from("<H", buf, p)[0]
    p += 2
    if gf & 1:
        raise ValueError(f"Unsupported composite glyf flags {gf:#x} at {start:#x}")
    nc = 0
    if gf & 2:
        nc = struct.unpack_from("<H", buf, p)[0]
        p += 2
    if not (gf & 8):
        if ((gf >> 7) & 3) == 3:
            p += 2
        if ((gf >> 5) & 3) == 3:
            p += 2
        p += 8 if (gf & 0x400) else 12
        if gf & 0x200:
            p += 2
    if nc == 0:
        return p - start
    tp = struct.unpack_from("<H", buf, p)[0]
    p += 2
    if nc >= 2:
        p += (nc - 1) * (1 if tp <= 0xFF else 2)
    p += (tp + 7) // 8
    nr = struct.unpack_from("<H", buf, p)[0]
    p += 2
    ctrls = buf[p : p + nr]
    p += nr
    pts = 0
    for ctrl in ctrls:
        cnt = (ctrl & 0x3F) + 1
        pair_sz = (1 if (ctrl & 0x80) else 2) + (1 if (ctrl & 0x40) else 2)
        p += cnt * pair_sz
        pts += cnt
    if pts != tp:
        raise ValueError(f"Corrupt stock glyf at {start:#x}: pts={pts} != tp={tp}")
    return p - start


def extract_stock_fid2(eg_path: Path) -> Tuple[Dict[int, int], Dict[int, bytes]]:
    """Read the C2.01 fid=0x02 BMP map and compatible stock simple glyphs."""
    off = STOCK_FID2_VA - EG_XIP_BASE
    with eg_path.open("rb") as eg:
        eg.seek(off)
        f2 = eg.read(STOCK_FID2_SIZE)
    # Only transplant glyphs matching the output's coordinate/advance encoding.
    stock_metrics = (HIF_ASCENDER, HIF_DESCENDER, HIF_MAX_ADV, HIF_EM_H,
                     HIF_SCALE_X, HIF_SCALE_Y, *HIF_DEF_HADV, *HIF_DEF_VADV)
    if (len(f2) != STOCK_FID2_SIZE or f2[:8] != b"hif\x01\x00\x02\x06\x00"
            or struct.unpack_from("<hhHHII6H", f2, 8) != stock_metrics):
        raise ValueError("Incompatible stock fid=0x02 header")

    cmap_off, loca_off, glyf_off = struct.unpack_from("<III", f2, 0x28)
    if not 64 <= cmap_off < loca_off < glyf_off < len(f2):
        raise ValueError("Invalid stock fid=0x02 offsets")
    # Stock fid=0x02 has flags=6 -> cmap subtable 0 at +0x10
    num_ranges = struct.unpack_from("<H", f2, cmap_off + 0x10)[0]
    if cmap_off + 0x12 + 6 * num_ranges > loca_off:
        raise ValueError("Invalid stock BMP cmap span")
    cp_to_gid: Dict[int, int] = {}
    for i in range(num_ranges):
        cp, start_gid, cnt = struct.unpack_from("<HHH", f2, cmap_off + 0x12 + 6 * i)
        if cp == 0 and start_gid == 0 and cnt == 0:
            continue
        for k in range(cnt):
            cp_to_gid[cp + k] = start_gid + k

    num_chunks = struct.unpack_from("<H", f2, loca_off)[0]
    p = loca_off + 2
    gid_to_off: Dict[int, int] = {}
    for _ in range(num_chunks):
        if p + 8 > glyf_off:
            raise ValueError("Invalid stock loca header")
        fg, bo, cnt = struct.unpack_from("<HIH", f2, p)
        p += 8
        if p + 2 * cnt > glyf_off:
            raise ValueError("Invalid stock loca offsets")
        rels = struct.unpack_from(f"<{cnt}H", f2, p)
        p += 2 * cnt
        for idx, rel in enumerate(rels):
            gid = fg + idx
            if rel != 0 or gid == fg:
                gid_to_off[gid] = glyf_off + bo + rel

    stock_blobs: Dict[int, bytes] = {}
    for cp, gid in cp_to_gid.items():
        g_off = gid_to_off.get(gid)
        if g_off is None or g_off + 2 > len(f2):
            continue
        gf = struct.unpack_from("<H", f2, g_off)[0]
        if gf & 1:
            continue  # composite component IDs depend on the original loca
        blen = parse_glyf_byte_len(f2, g_off)
        if g_off + blen > len(f2):
            raise ValueError(f"Truncated stock glyph for U+{cp:04X}")
        stock_blobs[cp] = f2[g_off : g_off + blen]
    if any(cp not in stock_blobs for cp in STOCK_PUA_CPS):
        raise ValueError("Stock fid=0x02 PUA icons must have simple glyphs")

    return cp_to_gid, stock_blobs


def hif_glyph_box(blob: bytes) -> Tuple[int, int]:
    """Return (ink width, xMin) from a simple HIF glyph header."""
    flags = struct.unpack_from("<H", blob, 0)[0]
    if flags & 1 or flags & 8:
        return 0, 0
    cursor = 2
    if flags & 2:
        cursor += 2
    if ((flags >> 7) & 3) == 3:
        cursor += 2
    if ((flags >> 5) & 3) == 3:
        cursor += 2
    metric_count = 4 if (flags & 0x400) else 6
    if cursor + metric_count * 2 > len(blob):
        raise ValueError("Truncated HIF glyph metrics")
    vals = struct.unpack_from(f"<{metric_count}h", blob, cursor)
    return vals[0], vals[2]


def extract_hif_codepoints(path: Path) -> set[int]:
    data = Path(path).read_bytes()
    if len(data) < 52 or data[:4] != b"hif\x01":
        raise ValueError(f"{path}: invalid HIF header")
    flags = struct.unpack_from("<H", data, 6)[0]
    cmap, loca, _glyf = struct.unpack_from("<III", data, 0x28)
    header = cmap + (0x10 if flags & 6 else 0)
    count = struct.unpack_from("<H", data, header)[0]
    if header + 2 + 6 * count > loca:
        raise ValueError(f"{path}: cmap overlaps loca")
    cps: set[int] = set()
    for cp, _gid, cnt in struct.iter_unpack(
            "<HHH", data[header + 2:header + 2 + 6 * count]):
        if cp == 0 and cnt == 0:
            continue
        cps.update(range(cp, cp + cnt))
    return cps


def collect_ui_codepoints(scan_dirs: Iterable[Path]) -> List[int]:
    """Scan .c/.h/.json source trees for all actually-used BMP non-ASCII characters."""
    cps: set[int] = set()
    skip_dirs = {"out", "build", ".git", "__pycache__"}
    for root in scan_dirs:
        if not root.exists():
            continue
        for p in root.rglob("*"):
            if not p.is_file():
                continue
            if p.suffix.lower() not in (".c", ".h", ".json"):
                continue
            if any(part in skip_dirs for part in p.parts):
                continue
            txt = p.read_text(encoding="utf-8", errors="ignore")
            for ch in txt:
                cp = ord(ch)
                if 0x80 <= cp <= 0xFFFF:
                    cps.add(cp)
    return sorted(cps)


def collect_gb2312_codepoints(tier: str = "l1") -> List[int]:
    """
    Collect valid BMP codepoints from GB2312-80:
      - tier='l1'   : rows 0xA1..0xD7 (symbols + 3,755 Level-1 Hanzi, ~1.13 MiB)
      - tier='full' : rows 0xA1..0xF7 (Level-1 + Level-2 6,763 Hanzi, ~2.08 MiB)
    """
    hi_end = 0xF8 if tier == "full" else 0xD8
    cps: List[int] = []
    for hi in range(0xA1, hi_end):
        for lo in range(0xA1, 0xFF):
            try:
                ch = bytes((hi, lo)).decode("gb2312")
            except UnicodeDecodeError:
                continue
            if len(ch) == 1 and ord(ch) <= 0xFFFF:
                cps.append(ord(ch))
    return cps


def _clamp_i16(val: int) -> int:
    if val < -32768:
        return -32768
    if val > 32767:
        return 32767
    return val


def _hadv_mode(hadv: int) -> int:
    if hadv == HIF_DEF_HADV[0]:
        return 0
    if hadv == HIF_DEF_HADV[1]:
        return 1
    if hadv == HIF_DEF_HADV[2]:
        return 2
    return 3


def encode_hif_runs(deltas: List[Tuple[int, int]]) -> bytes:
    """
    Encode (dx, dy) deltas into HIF run format:
      u16 num_runs, u8 ctrl[num_runs], followed by (dx, dy) payloads.
    """
    runs: List[Tuple[bool, bool, List[Tuple[int, int]]]] = []
    for dx, dy in deltas:
        x1 = -128 <= dx <= 127
        y1 = -128 <= dy <= 127
        if runs and runs[-1][0] == x1 and runs[-1][1] == y1 and len(runs[-1][2]) < 64:
            runs[-1][2].append((dx, dy))
        else:
            runs.append((x1, y1, [(dx, dy)]))

    if len(runs) > 0xFFFF:
        raise ValueError(f"Too many runs ({len(runs)})")

    ctrls = bytearray()
    payload = bytearray()
    for x1, y1, pts in runs:
        ctrl = ((0x80 if x1 else 0) | (0x40 if y1 else 0) | (len(pts) - 1)) & 0xFF
        ctrls.append(ctrl)
        fmt_x = "<b" if x1 else "<h"
        fmt_y = "<b" if y1 else "<h"
        for dx, dy in pts:
            payload.extend(struct.pack(fmt_x, dx))
            payload.extend(struct.pack(fmt_y, dy))

    return struct.pack("<H", len(runs)) + bytes(ctrls) + bytes(payload)


def encode_hif_glyph(
    contours: List[List[Tuple[int, int, int]]],
    hadv: int,
) -> bytes:
    """
    Encode contours (list of list of (x, y, on_curve)) into a HIF simple glyph.
    Empty contour lists encode whitespace glyphs (bit 1 clear, 12B zero bearings).
    """
    hm = _hadv_mode(hadv)
    if not contours:
        gf = 0x0010 | (hm << 7)
        out = bytearray(struct.pack("<H", gf))
        if hm == 3:
            out.extend(struct.pack("<h", _clamp_i16(hadv)))
        out.extend(struct.pack("<6h", 0, 0, 0, 0, _clamp_i16(-(hadv // 2)), HIF_ASCENDER))
        return bytes(out)

    flat_pts: List[Tuple[int, int, int]] = []
    end_pts: List[int] = []
    for c in contours:
        if not c:
            continue
        flat_pts.extend(c)
        end_pts.append(len(flat_pts) - 1)

    if not flat_pts:
        return encode_hif_glyph([], hadv)

    nc = len(end_pts)
    tp = len(flat_pts)
    xs = [p[0] for p in flat_pts]
    ys = [p[1] for p in flat_pts]
    x_min, x_max = min(xs), max(xs)
    y_min, y_max = min(ys), max(ys)

    gf = 0x0012 | (hm << 7)
    out = bytearray(struct.pack("<HH", gf, nc))
    if hm == 3:
        out.extend(struct.pack("<h", _clamp_i16(hadv)))
    out.extend(
        struct.pack(
            "<6h",
            _clamp_i16(x_max - x_min),
            _clamp_i16(y_max - y_min),
            _clamp_i16(x_min),
            _clamp_i16(y_max),
            _clamp_i16(x_min - (hadv // 2)),
            _clamp_i16(HIF_ASCENDER - y_max),
        )
    )
    out.extend(struct.pack("<H", tp))
    if nc >= 2:
        fmt_end = "<B" if tp <= 0xFF else "<H"
        for ep in end_pts[:-1]:
            out.extend(struct.pack(fmt_end, ep))

    flag_bytes = bytearray((tp + 7) // 8)
    for idx, (_, _, on) in enumerate(flat_pts):
        if on:
            flag_bytes[idx // 8] |= 1 << (idx % 8)
    out.extend(flag_bytes)

    deltas: List[Tuple[int, int]] = []
    px = py = 0
    for x, y, _ in flat_pts:
        deltas.append((x - px, y - py))
        px, py = x, y
    out.extend(encode_hif_runs(deltas))
    return bytes(out)


def build_notdef_glyph() -> bytes:
    """Build a crisp hollow rectangle .notdef glyph at gid=0 (CW outer, CCW inner)."""
    outer = [(200, 0, 1), (200, 1500, 1), (1848, 1500, 1), (1848, 0, 1)]
    inner = [(340, 140, 1), (1708, 140, 1), (1708, 1360, 1), (340, 1360, 1)]
    return encode_hif_glyph([outer, inner], HIF_EM_H)


def convert_ttf_glyph(
    tt: TTFont,
    glyph_name: str,
    y_shift: Optional[int],
    *,
    cp: int,
    x_scale: float,
    stock_box: Optional[Tuple[int, int]] = None,
) -> bytes:
    """Decompose a TrueType glyph and normalize to the HIF's 2048-unit EM."""
    glyf_table = tt["glyf"]
    hmtx = tt["hmtx"]
    upm = tt["head"].unitsPerEm
    em_scale = HIF_EM_H / upm
    if y_shift is None:
        y_shift = Y_SHIFT_DEFAULT if upm == HIF_EM_H else 0
    raw_adv = hmtx[glyph_name][0] * em_scale
    g = glyf_table[glyph_name]
    coords, end_pts, flags = g.getCoordinates(glyf_table)

    is_ascii = 0x20 <= cp <= 0x7E
    is_digit = 0x30 <= cp <= 0x39
    is_upper = 0x41 <= cp <= 0x5A
    is_lower = 0x61 <= cp <= 0x7A
    is_half = is_ascii or cp in HALFWIDTH_EXTRA_CPS
    sx_rel = x_scale
    exact_stock_box: Optional[Tuple[int, int]] = None
    if is_ascii and not chr(cp).isalnum() and stock_box and stock_box[0] > 0 and coords:
        raw_xs = [pt[0] for pt in coords]
        natural_width = (max(raw_xs) - min(raw_xs)) * em_scale * x_scale
        if natural_width > 0:
            sx_rel = x_scale * stock_box[0] / natural_width
            exact_stock_box = stock_box
        hadv = STOCK_HALF_ADV
    elif is_digit:
        hadv = STOCK_HALF_ADV
        sx_rel *= ASCII_DIGIT_X_SCALE
    elif is_upper:
        hadv = STOCK_HALF_ADV
        sx_rel *= ASCII_UPPER_X_SCALE
    elif is_lower:
        hadv = STOCK_HALF_ADV
        sx_rel *= ASCII_LOWER_X_SCALE
    elif is_half:
        hadv = STOCK_HALF_ADV
        sx_rel *= ASCII_SYMBOL_X_SCALE
    else:
        hadv = round(raw_adv * sx_rel)
    sx = em_scale * sx_rel
    if len(end_pts) == 0 or len(coords) == 0:
        return encode_hif_glyph([], hadv)

    contours: List[List[Tuple[int, int, int]]] = []
    start = 0
    for end in end_pts:
        contour: List[Tuple[int, int, int]] = []
        for idx in range(start, end + 1):
            x = round(coords[idx][0] * sx)
            y = round(coords[idx][1] * em_scale) + y_shift
            on = 1 if (flags[idx] & 1) else 0
            contour.append((x, y, on))
        contours.append(contour)
        start = end + 1
    if is_half and contours:
        xs = [x for contour in contours for x, _, _ in contour]
        xmin, xmax = min(xs), max(xs)
        if exact_stock_box:
            shift = exact_stock_box[1] - xmin
            contours = [[(x + shift, y, on) for x, y, on in contour]
                        for contour in contours]
        else:
            width = xmax - xmin
            max_width = max(1, hadv - ASCII_CELL_PAD)
            if width > max_width:
                midpoint = (xmin + xmax) / 2
                fit = max_width / width
                contours = [[(round((x - midpoint) * fit), y, on) for x, y, on in contour]
                            for contour in contours]
                xs = [x for contour in contours for x, _, _ in contour]
                xmin, xmax = min(xs), max(xs)
            shift = round((hadv - (xmin + xmax)) / 2)
            contours = [[(x + shift, y, on) for x, y, on in contour] for contour in contours]
    return encode_hif_glyph(contours, hadv)


def build_cmap_bytes(cp_gid_pairs: Iterable[Tuple[int, int]]) -> bytes:
    """Serialize BMP cmap ranges with required dummy entry 0 at index 0."""
    sorted_pairs = sorted(cp_gid_pairs)
    ranges: List[Tuple[int, int, int]] = [(0, 0, 0)]  # index 0 dummy for 0x408d3880
    for cp, gid in sorted_pairs:
        if len(ranges) > 1:
            last_cp, last_gid, last_cnt = ranges[-1]
            if (
                cp == last_cp + last_cnt
                and gid == last_gid + last_cnt
                and last_cnt < 0xFFFF
            ):
                ranges[-1] = (last_cp, last_gid, last_cnt + 1)
                continue
        ranges.append((cp, gid, 1))

    out = bytearray(struct.pack("<H", len(ranges)))
    for cp, sg, cnt in ranges:
        out.extend(struct.pack("<HHH", cp, sg, cnt))
    return bytes(out)


def build_loca_and_glyf(glyph_blobs: List[bytes]) -> Tuple[bytes, bytes]:
    """Pack glyf blobs sequentially and generate chunked HIF loca table (rel <= 60000)."""
    glyf_buf = bytearray()
    offs: List[int] = []
    for blob in glyph_blobs:
        if not blob:
            raise ValueError("Empty glyf blob forbidden")
        offs.append(len(glyf_buf))
        glyf_buf.extend(blob)

    chunks: List[Tuple[int, int, List[int]]] = []
    fg = 0
    base_off = offs[0]
    rels: List[int] = []
    for gid, off in enumerate(offs):
        rel = off - base_off
        if (rel > LOCA_MAX_REL or len(rels) >= 0xFFFF) and rels:
            chunks.append((fg, base_off, rels))
            fg = gid
            base_off = off
            rel = 0
            rels = []
        assert rel <= LOCA_MAX_REL, f"Single glyph exceeds {LOCA_MAX_REL} bytes"
        assert (rel != 0) or (gid == fg), f"Unexpected zero rel at gid={gid}"
        rels.append(rel)
    if rels:
        chunks.append((fg, base_off, rels))

    loca_buf = bytearray(struct.pack("<H", len(chunks)))
    for c_fg, c_bo, c_rels in chunks:
        loca_buf.extend(struct.pack("<HIH", c_fg, c_bo, len(c_rels)))
        loca_buf.extend(struct.pack(f"<{len(c_rels)}H", *c_rels))
    return bytes(loca_buf), bytes(glyf_buf)


def build_zh_cn_hif(
    ttf_path: Path,
    eg_path: Path,
    out_path: Path,
    y_shift: Optional[int] = None,
    tier: str = "ui",
    scan_dirs: Iterable[Path] = DEFAULT_SCAN_DIRS,
    fallback_ttf_paths: Iterable[Path] = (),
    *,
    x_scale: float = 1.0,
    preserve_hif_path: Optional[Path] = None,
) -> dict:
    """Build ZH_CN.HIF and return statistics."""
    from fontTools.ttLib import TTFont  # only converting needs it; subset_hif.py uses the rest without

    if not math.isfinite(x_scale) or x_scale <= 0:
        raise ValueError("x_scale must be finite and positive")
    stock_cp_gid, stock_blobs = extract_stock_fid2(eg_path)
    stock_ascii_boxes = {
        cp: hif_glyph_box(blob)
        for cp, blob in stock_blobs.items()
        if 0x20 <= cp <= 0x7E
    }

    target_cps = set(range(0x20, 0x7F))
    target_cps.update(stock_cp_gid.keys())
    if preserve_hif_path is not None:
        target_cps.update(extract_hif_codepoints(preserve_hif_path))
    if tier == "ui":
        target_cps.update(collect_ui_codepoints(scan_dirs))
    else:
        target_cps.update(collect_gb2312_codepoints(tier))
    for ch in EXTRA_UI_CHARS:
        if ord(ch) <= 0xFFFF:
            target_cps.add(ord(ch))

    glyph_blobs: List[bytes] = [build_notdef_glyph()]
    cp_gid_pairs: List[Tuple[int, int]] = []
    placeholder_cps: List[int] = []
    placeholder_gid = 0
    stock_fallback = 0
    ttf_fallback = 0
    with ExitStack() as stack:
        fonts = []
        for path in (ttf_path, *fallback_ttf_paths):
            font = stack.enter_context(TTFont(str(path), fontNumber=0))
            cmap = font.getBestCmap()
            if "glyf" not in font or not cmap:
                raise ValueError(f"{path}: expected a TrueType outline font with a Unicode cmap")
            fonts.append((font, cmap, font.getGlyphOrder()[0]))
        primary, primary_cmap, primary_notdef = fonts[0]

        for cp in sorted(target_cps):
            if not 0 < cp <= 0xFFFF or 0xD800 <= cp <= 0xDFFF:
                continue
            name = primary_cmap.get(cp)
            if cp in STOCK_PUA_CPS:
                blob = stock_blobs[cp]
            elif name and name != primary_notdef:
                blob = convert_ttf_glyph(
                    primary, name, y_shift, cp=cp, x_scale=x_scale,
                    stock_box=stock_ascii_boxes.get(cp),
                )
            elif cp in stock_blobs:
                blob = stock_blobs[cp]
                stock_fallback += 1
            else:
                for font, cmap, notdef in fonts[1:]:
                    name = cmap.get(cp)
                    if name and name != notdef:
                        blob = convert_ttf_glyph(font, name, y_shift, cp=cp, x_scale=x_scale)
                        ttf_fallback += 1
                        break
                else:
                    placeholder_cps.append(cp)
                    if not placeholder_gid:
                        # Real cmap hits must use a nonzero gid. Reuse one outline.
                        placeholder_gid = len(glyph_blobs)
                        glyph_blobs.append(glyph_blobs[0])
                    cp_gid_pairs.append((cp, placeholder_gid))
                    continue
            cp_gid_pairs.append((cp, len(glyph_blobs)))
            glyph_blobs.append(blob)

    cmap_bytes = build_cmap_bytes(cp_gid_pairs)
    loca_bytes, glyf_bytes = build_loca_and_glyf(glyph_blobs)

    cmap_off = HIF_HEADER_SIZE
    loca_off = cmap_off + len(cmap_bytes)
    glyf_off = loca_off + len(loca_bytes)

    header = struct.pack(
        "<3sBBBHhhHHIIHHHHHHhhIII",
        b"hif",
        1,
        0,
        2,
        0x0000,  # flags == 0: 52-byte header, single direct BMP cmap
        HIF_ASCENDER,
        HIF_DESCENDER,
        HIF_MAX_ADV,
        HIF_EM_H,
        HIF_SCALE_X,
        HIF_SCALE_Y,
        HIF_DEF_HADV[0],
        HIF_DEF_HADV[1],
        HIF_DEF_HADV[2],
        HIF_DEF_VADV[0],
        HIF_DEF_VADV[1],
        HIF_DEF_VADV[2],
        HIF_UL_POS,
        HIF_UL_THICK,
        cmap_off,
        loca_off,
        glyf_off,
    )
    assert len(header) == HIF_HEADER_SIZE

    out_bytes = header + cmap_bytes + loca_bytes + glyf_bytes
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(out_bytes)

    covered = {cp for cp, gid in cp_gid_pairs if gid != placeholder_gid}

    return {
        "out_path": str(out_path),
        "total_bytes": len(out_bytes),
        "num_glyphs": len(glyph_blobs),
        "num_codepoints": len(cp_gid_pairs),
        "pua_kept": len(STOCK_PUA_CPS),
        "stock_fallback": stock_fallback,
        "ttf_fallback": ttf_fallback,
        "placeholder_codepoints": placeholder_cps,
        "cmap_off": cmap_off,
        "loca_off": loca_off,
        "glyf_off": glyf_off,
        "stock_cov_missing": sorted(stock_cp_gid.keys() - covered),
        "test_chars_ok": {ch: (ord(ch) in covered) for ch in "陀螺仪抖档厂银帧噪锐眸炫"},
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Build Nikon HIF font ZH_CN.HIF from TrueType fonts")
    ap.add_argument("--ttf", type=Path, default=DEFAULT_TTF_PATH)
    ap.add_argument("--fallback-ttf", type=Path, action="append", default=[],
                    help="Additional TrueType font for missing glyphs (repeat in priority order)")
    ap.add_argument("--eg", type=Path, required=True)
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT_PATH)
    ap.add_argument("--y-shift", type=int)
    ap.add_argument("--x-scale", type=float, default=1.0)
    ap.add_argument("--preserve-hif", type=Path,
                    help="Preserve every codepoint present in an existing HIF")
    ap.add_argument("--tier", choices=("ui", "l1", "full"), default="ui")
    ap.add_argument("--scan-dir", type=Path, action="append", default=[])
    args = ap.parse_args()

    scan_dirs = tuple(args.scan_dir) if args.scan_dir else DEFAULT_SCAN_DIRS
    stats = build_zh_cn_hif(
        args.ttf, args.eg, args.out, args.y_shift, args.tier, scan_dirs, args.fallback_ttf,
        x_scale=args.x_scale, preserve_hif_path=args.preserve_hif,
    )
    print(f"Wrote {stats['out_path']} ({stats['total_bytes']} bytes, {stats['total_bytes']/1024/1024:.2f} MiB, tier={args.tier})")
    print(f"Glyphs: {stats['num_glyphs']} (codepoints={stats['num_codepoints']}, PUA kept={stats['pua_kept']})")
    print(f"Offsets: cmap={stats['cmap_off']:#x}, loca={stats['loca_off']:#x}, glyf={stats['glyf_off']:#x}")
    placeholders = stats["placeholder_codepoints"]
    print(f"Fallbacks: stock={stats['stock_fallback']}, TTF={stats['ttf_fallback']}, "
          f"placeholder={len(placeholders)} {', '.join(f'U+{cp:04X}' for cp in placeholders[:32])}")
    print(f"Missing from stock fid=0x02 coverage: {stats['stock_cov_missing']}")
    print(f"Sample chars present: {stats['test_chars_ok']}")
    if args.tier == "full":
        max_bytes = int(3.5 * 1024 * 1024)
        min_glyphs = 7400
    elif args.tier == "l1":
        max_bytes = int(1.5 * 1024 * 1024)
        min_glyphs = 4500
    else:
        max_bytes = 600 * 1024
        min_glyphs = 700
    assert stats["total_bytes"] < max_bytes, f"ZH_CN.HIF exceeds {max_bytes} budget!"
    assert stats["num_glyphs"] >= min_glyphs, f"Too few glyphs ({stats['num_glyphs']} < {min_glyphs})!"
    assert not stats["stock_cov_missing"], "Stock fid=0x02 coverage lost!"
    assert all(stats["test_chars_ok"].values()), "Missing required Chinese chars!"
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
