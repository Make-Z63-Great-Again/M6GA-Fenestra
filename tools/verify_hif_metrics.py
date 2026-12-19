#!/usr/bin/env python3
"""Compare HIF advances and outline bounding boxes for common Hanzi and ASCII."""

from __future__ import annotations

import argparse
from bisect import bisect_right
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import statistics
import struct
import sys


TARGET_EM = 2048
DEFAULT_SOURCE_UPM = 1000
DEFAULT_HANZI = "中文字体菜单设置确认取消状态返回关闭开启显示图像照片拍照视频录音"


@dataclass(frozen=True)
class GlyphMetric:
    advance: int
    bbox: tuple[int, int, int, int]

    @property
    def width(self) -> int:
        return self.bbox[2] - self.bbox[0]

    @property
    def height(self) -> int:
        return self.bbox[3] - self.bbox[1]

    def as_dict(self) -> dict:
        return {
            "advance": self.advance,
            "bbox": list(self.bbox),
            "width": self.width,
            "height": self.height,
        }


class HifFont:
    def __init__(self, path: Path):
        self.path = path
        self.data = path.read_bytes()
        if len(self.data) < 52 or self.data[:3] != b"hif":
            raise ValueError(f"{path}: not a HIF file")
        fields = struct.unpack_from("<3sBBBHhhHHIIHHHHHHhhIII", self.data)
        (
            _magic,
            self.major,
            self.minor,
            self.patch,
            self.flags,
            self.ascender,
            self.descender,
            self.max_advance,
            self.em_h,
            self.scale_x,
            self.scale_y,
            hadv0,
            hadv1,
            hadv2,
            _vadv0,
            _vadv1,
            _vadv2,
            _underline_pos,
            _underline_thick,
            cmap_off,
            loca_off,
            glyf_off,
        ) = fields
        self.def_hadv = (hadv0, hadv1, hadv2)
        if not (52 <= cmap_off < loca_off < glyf_off < len(self.data)):
            raise ValueError(f"{path}: invalid table offsets")

        cmap_header = cmap_off + (0x10 if self.flags & 6 else 0)
        num_ranges = self._u16(cmap_header)
        if cmap_header + 2 + 6 * num_ranges > loca_off:
            raise ValueError(f"{path}: invalid cmap span")
        self.cmap: dict[int, int] = {}
        for index in range(num_ranges):
            cp, gid, count = struct.unpack_from(
                "<HHH", self.data, cmap_header + 2 + 6 * index
            )
            for delta in range(count):
                self.cmap[cp + delta] = gid + delta

        num_chunks = self._u16(loca_off)
        cursor = loca_off + 2
        self.gid_to_offset: dict[int, int] = {}
        for _ in range(num_chunks):
            first_gid, base, count = struct.unpack_from("<HIH", self.data, cursor)
            cursor += 8
            if cursor + 2 * count > glyf_off:
                raise ValueError(f"{path}: invalid loca chunk")
            rels = struct.unpack_from(f"<{count}H", self.data, cursor)
            cursor += 2 * count
            for index, rel in enumerate(rels):
                gid = first_gid + index
                if rel != 0 or gid == first_gid:
                    self.gid_to_offset[gid] = glyf_off + base + rel
        if cursor > glyf_off:
            raise ValueError(f"{path}: loca overlaps glyf")
        self.slot_gids = sorted(self.gid_to_offset)

    def _u16(self, offset: int) -> int:
        return struct.unpack_from("<H", self.data, offset)[0]

    def glyph_blob(self, gid: int) -> bytes | None:
        offset = self.gid_to_offset.get(gid)
        if offset is None:
            return None
        index = bisect_right(self.slot_gids, gid)
        end = (
            self.gid_to_offset[self.slot_gids[index]]
            if index < len(self.slot_gids)
            else len(self.data)
        )
        if not offset <= end <= len(self.data):
            raise ValueError(f"{self.path}: invalid glyph bounds for gid {gid}")
        return self.data[offset:end]

    def metric(self, cp: int) -> GlyphMetric | None:
        gid = self.cmap.get(cp)
        if gid is None:
            return None
        blob = self.glyph_blob(gid)
        if blob is None or len(blob) < 2:
            return None
        flags = struct.unpack_from("<H", blob)[0]
        if flags & 1:
            raise ValueError(f"{self.path}: composite glyph U+{cp:04X}")
        cursor = 2
        if flags & 2:
            cursor += 2
        explicit_advance = None
        h_mode = (flags >> 7) & 3
        v_mode = (flags >> 5) & 3
        width = height = xmin = ymax = 0
        if not (flags & 8):
            if h_mode == 3:
                explicit_advance = struct.unpack_from("<h", blob, cursor)[0]
                cursor += 2
            if v_mode == 3:
                cursor += 2
            width, height, xmin, ymax = struct.unpack_from("<4h", blob, cursor)
        advance = self.def_hadv[h_mode] if explicit_advance is None else explicit_advance
        return GlyphMetric(
            advance=advance,
            bbox=(xmin, ymax - height, xmin + width, ymax),
        )

    def summary(self) -> dict:
        return {
            "path": str(self.path),
            "bytes": len(self.data),
            "sha256": hashlib.sha256(self.data).hexdigest(),
            "version": f"{self.major}.{self.minor}.{self.patch}",
            "flags": self.flags,
            "ascender": self.ascender,
            "descender": self.descender,
            "max_advance": self.max_advance,
            "em_h": self.em_h,
            "scale_x": self.scale_x,
            "scale_y": self.scale_y,
            "default_hadv": list(self.def_hadv),
            "codepoints": len(self.cmap),
        }


def _row(cp: int, old: GlyphMetric | None, new: GlyphMetric | None) -> dict:
    row = {
        "codepoint": f"U+{cp:04X}",
        "char": chr(cp),
        "old": None if old is None else old.as_dict(),
        "new": None if new is None else new.as_dict(),
    }
    if old and new:
        row["advance_ratio"] = round(new.advance / old.advance, 6) if old.advance else None
        row["width_ratio"] = round(new.width / old.width, 6) if old.width else None
        row["height_ratio"] = round(new.height / old.height, 6) if old.height else None
    return row


def _median(values: list[float]) -> float | None:
    return round(statistics.median(values), 6) if values else None


def compare(
    old_path: Path,
    new_path: Path,
    hanzi: str,
    source_upm: int,
) -> dict:
    old_font = HifFont(old_path)
    new_font = HifFont(new_path)
    scale = TARGET_EM / source_upm
    errors: list[str] = []

    if new_font.em_h != TARGET_EM:
        errors.append(f"new em_h={new_font.em_h}, expected {TARGET_EM}")

    hanzi_cps = list(dict.fromkeys(ord(ch) for ch in hanzi))
    hanzi_rows = []
    for cp in hanzi_cps:
        old = old_font.metric(cp)
        new = new_font.metric(cp)
        hanzi_rows.append(_row(cp, old, new))
        if old is None or new is None:
            errors.append(f"Hanzi U+{cp:04X} missing from old or new HIF")
            continue
        if new.advance != TARGET_EM:
            errors.append(f"Hanzi U+{cp:04X} advance={new.advance}, expected {TARGET_EM}")
        width_error = abs(new.width - old.width * scale)
        height_error = abs(new.height - old.height * scale)
        if width_error > 2 or height_error > 2:
            errors.append(
                f"Hanzi U+{cp:04X} bbox size error={width_error:.2f}/{height_error:.2f} units"
            )

    hanzi_advance_ratios = [
        row["advance_ratio"] for row in hanzi_rows if row.get("advance_ratio") is not None
    ]
    hanzi_width_ratios = [
        row["width_ratio"] for row in hanzi_rows if row.get("width_ratio") is not None
    ]
    hanzi_height_ratios = [
        row["height_ratio"] for row in hanzi_rows if row.get("height_ratio") is not None
    ]

    ascii_cps = list(range(0x20, 0x7F))
    ascii_rows = []
    for cp in ascii_cps:
        old = old_font.metric(cp)
        new = new_font.metric(cp)
        ascii_rows.append(_row(cp, old, new))
        if old is None or new is None:
            errors.append(f"ASCII U+{cp:04X} missing from old or new HIF")
            continue
        if new.advance > 1024:
            errors.append(f"ASCII U+{cp:04X} advance={new.advance} exceeds 1024")
        if 0x30 <= cp <= 0x39 and new.advance != 1024:
            errors.append(f"Digit U+{cp:04X} advance={new.advance}, expected 1024")
        if new.width > new.advance:
            errors.append(
                f"ASCII U+{cp:04X} bbox width={new.width} exceeds advance={new.advance}"
            )

    ascii_advance_ratios = [
        row["advance_ratio"] for row in ascii_rows if row.get("advance_ratio") is not None
    ]
    ascii_width_ratios = [
        row["width_ratio"] for row in ascii_rows if row.get("width_ratio") is not None
    ]
    ascii_height_ratios = [
        row["height_ratio"] for row in ascii_rows if row.get("height_ratio") is not None
    ]
    ascii_scaled_width_deltas = []
    for row in ascii_rows:
        old, new = row["old"], row["new"]
        if old and new and old["width"]:
            ascii_scaled_width_deltas.append(abs(new["width"] - old["width"] * scale))

    return {
        "inputs": {
            "old": old_font.summary(),
            "new": new_font.summary(),
        },
        "checks": {
            "source_upm": source_upm,
            "target_em": TARGET_EM,
            "scale": round(scale, 6),
            "passed": not errors,
            "errors": errors,
        },
        "hanzi": {
            "count": len(hanzi_cps),
            "characters": hanzi,
            "median_advance_ratio": _median(hanzi_advance_ratios),
            "median_width_ratio": _median(hanzi_width_ratios),
            "median_height_ratio": _median(hanzi_height_ratios),
            "rows": hanzi_rows,
        },
        "ascii": {
            "count": len(ascii_cps),
            "median_advance_ratio": _median(ascii_advance_ratios),
            "median_width_ratio": _median(ascii_width_ratios),
            "median_height_ratio": _median(ascii_height_ratios),
            "median_scaled_width_delta": _median(ascii_scaled_width_deltas),
            "rows": ascii_rows,
        },
    }


def print_table(result: dict) -> None:
    print("Common Hanzi (old -> new): advance; bbox xMin,yMin,xMax,yMax")
    for row in result["hanzi"]["rows"]:
        old, new = row["old"], row["new"]
        if old and new:
            print(
                f"{row['char']} {row['codepoint']}: "
                f"{old['advance']} -> {new['advance']}; "
                f"{tuple(old['bbox'])} -> {tuple(new['bbox'])}; "
                f"size ratio={row.get('width_ratio')}/{row.get('height_ratio')}"
            )
    print(f"ASCII printable ({result['ascii']['count']}/95): old -> new advance / new bbox")
    for row in result["ascii"]["rows"]:
        old, new = row["old"], row["new"]
        if old and new:
            print(
                f"{row['codepoint']} {row['char']!r}: "
                f"{old['advance']} -> {new['advance']}; bbox={tuple(new['bbox'])}"
            )
    checks = result["checks"]
    print(
        f"Hanzi median ratios: adv={result['hanzi']['median_advance_ratio']}, "
        f"width={result['hanzi']['median_width_ratio']}, "
        f"height={result['hanzi']['median_height_ratio']}"
    )
    print(f"Validation: {'PASS' if checks['passed'] else 'FAIL'} (errors={len(checks['errors'])})")
    for error in checks["errors"]:
        print(f"ERROR: {error}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--old", type=Path, required=True, help="Baseline HIF file")
    parser.add_argument("--new", type=Path, required=True, help="Fixed HIF file")
    parser.add_argument("--hanzi", default=DEFAULT_HANZI)
    parser.add_argument("--source-upm", type=int, default=DEFAULT_SOURCE_UPM)
    parser.add_argument("--json-out", type=Path, help="Optional detailed JSON report")
    args = parser.parse_args()
    if args.source_upm <= 0:
        parser.error("--source-upm must be positive")

    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    result = compare(args.old, args.new, args.hanzi, args.source_upm)
    print_table(result)
    if args.json_out:
        args.json_out.parent.mkdir(parents=True, exist_ok=True)
        args.json_out.write_text(
            json.dumps(result, ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
    return 0 if result["checks"]["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
