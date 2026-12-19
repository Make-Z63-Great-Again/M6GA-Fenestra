"""Check the serialized HIF fallback chain with small, controlled fonts."""

from pathlib import Path
import struct
import sys
import tempfile
import unittest

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.ttGlyphPen import TTGlyphPen

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import ttf2hif as hif


def write_ttf(path, cmap, width, em):
    font = FontBuilder(em, isTTF=True)
    names = [".notdef", *sorted(set(cmap.values()) - {".notdef"})]
    font.setupGlyphOrder(names)
    font.setupCharacterMap(cmap)
    glyphs = {}
    for name in names:
        pen = TTGlyphPen(None)
        pen.moveTo((0, 0))
        pen.lineTo((width, 0))
        pen.lineTo((width, em // 2))
        pen.closePath()
        glyphs[name] = pen.glyph()
    font.setupGlyf(glyphs)
    font.setupHorizontalMetrics({name: (em, 0) for name in names})
    font.setupHorizontalHeader(ascent=em, descent=0)
    font.save(path)


def write_stock_eg(path, blobs):
    cmap = bytes(16) + hif.build_cmap_bytes((cp, i) for i, cp in enumerate(blobs, 1))
    loca, glyf = hif.build_loca_and_glyf([hif.build_notdef_glyph(), *blobs.values()])
    stock = bytearray(hif.STOCK_FID2_SIZE)
    struct.pack_into("<8s hhHHII6H", stock, 0, b"hif\x01\x00\x02\x06\x00",
                     hif.HIF_ASCENDER, hif.HIF_DESCENDER, hif.HIF_MAX_ADV, hif.HIF_EM_H,
                     hif.HIF_SCALE_X, hif.HIF_SCALE_Y, *hif.HIF_DEF_HADV, *hif.HIF_DEF_VADV)
    struct.pack_into("<III", stock, 40, 64, 64 + len(cmap), 64 + len(cmap) + len(loca))
    tables = cmap + loca + glyf
    stock[64:64 + len(tables)] = tables
    with path.open("wb") as eg:
        eg.seek(hif.STOCK_FID2_VA - hif.EG_XIP_BASE)
        eg.write(stock)


def read_hif(data):
    cmap, loca, glyf = struct.unpack_from("<III", data, 40)
    ranges = struct.unpack_from("<H", data, cmap)[0]
    mapping = {}
    for cp, gid, count in struct.iter_unpack("<HHH", data[cmap + 2:cmap + 2 + 6 * ranges]):
        for k in range(count):
            mapping[cp + k] = gid + k
    chunks = struct.unpack_from("<H", data, loca)[0]
    slots = {}
    cursor = loca + 2
    for _ in range(chunks):
        first, base, count = struct.unpack_from("<HIH", data, cursor)
        cursor += 8
        for k in range(count):
            slots[first + k] = glyf + base + struct.unpack_from("<H", data, cursor)[0]
            cursor += 2
    glyphs = {gid: data[off:slots.get(gid + 1, len(data))] for gid, off in slots.items()}
    return mapping, glyphs


class FontFallbackTest(unittest.TestCase):
    def test_units_per_em_1000_is_scaled_to_hif_2048(self):
        han_cp, ascii_cp = 0x4E2D, 0x41
        icons = {cp: hif.encode_hif_glyph([], 1200 + i) for i, cp in enumerate(hif.STOCK_PUA_CPS)}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            eg, primary, output = (root / file for file in ("stock.bin", "misans.ttf", "test.hif"))
            write_stock_eg(eg, icons)
            write_ttf(primary, {han_cp: "han", ascii_cp: "A"}, width=1000, em=1000)
            (root / "ui.c").write_text(chr(han_cp), encoding="utf-8")

            hif.build_zh_cn_hif(primary, eg, output, scan_dirs=[root])
            mapping, glyphs = read_hif(output.read_bytes())

            self.assertEqual(
                glyphs[mapping[han_cp]],
                hif.encode_hif_glyph([[(0, 0, 1), (2048, 0, 1), (2048, 1024, 1)]], 2048),
            )
            ascii_width, _ = hif.hif_glyph_box(glyphs[mapping[ascii_cp]])
            self.assertGreater(ascii_width, 900)
            self.assertLessEqual(ascii_width, 992)

    def test_round_trip_priority_and_metrics(self):
        primary_cp, stock_cp, first_cp, later_cp, missing_cp, other_missing = range(0x4E01, 0x4E07)
        stock_glyph = hif.encode_hif_glyph([], 1170)
        icons = {cp: hif.encode_hif_glyph([], 1200 + i) for i, cp in enumerate(hif.STOCK_PUA_CPS)}
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            eg, primary, first, later, output = (root / file for file in
                                               ("stock.bin", "primary.ttf", "first.ttf", "later.ttf", "test.hif"))
            write_stock_eg(eg, {**icons, primary_cp: stock_glyph, stock_cp: stock_glyph, first_cp: b"\1\0"})
            write_ttf(primary, {primary_cp: "primary", stock_cp: ".notdef", 0x30: "digit",
                                next(iter(icons)): "primary"}, width=1500, em=2048)
            write_ttf(first, {stock_cp: "first", first_cp: "first"}, width=400, em=1024)
            write_ttf(later, {first_cp: "later", later_cp: "later"}, width=200, em=1024)
            (root / "ui.c").write_text(chr(later_cp) + chr(missing_cp) + chr(other_missing), encoding="utf-8")

            stats = hif.build_zh_cn_hif(primary, eg, output, scan_dirs=[root], fallback_ttf_paths=[first, later])
            mapping, glyphs = read_hif(output.read_bytes())

            def glyph(cp):
                return glyphs[mapping[cp]]

            for cp, blob in icons.items():
                self.assertEqual(glyph(cp), blob)
            self.assertEqual(glyph(stock_cp), stock_glyph)
            # Primary glyph uses the original 2048 EM and default Y shift.
            self.assertEqual(glyph(primary_cp), hif.encode_hif_glyph([[(0, 40, 1), (1500, 40, 1), (1500, 1064, 1)]], 2048))
            # The stock composite is unusable and the first fallback wins over the second.
            self.assertEqual(glyph(first_cp), hif.encode_hif_glyph([[(0, 0, 1), (800, 0, 1), (800, 1024, 1)]], 2048))
            self.assertEqual(glyph(later_cp), hif.encode_hif_glyph([[(0, 0, 1), (400, 0, 1), (400, 1024, 1)]], 2048))
            self.assertEqual((stats["stock_fallback"], stats["ttf_fallback"], stats["stock_cov_missing"]), (1, 2, []))
            self.assertIn(missing_cp, stats["placeholder_codepoints"])
            self.assertEqual(mapping[missing_cp], mapping[other_missing])
            self.assertNotEqual(mapping[missing_cp], 0)
            self.assertEqual(glyph(missing_cp), glyphs[0])
            flags, _, width, _, left = struct.unpack_from("<HHhhh", glyph(0x30))
            self.assertEqual((flags >> 7) & 3, 1)  # default horizontal advance of 1024
            self.assertEqual(2 * left + width, 1024)


if __name__ == "__main__":
    unittest.main()
