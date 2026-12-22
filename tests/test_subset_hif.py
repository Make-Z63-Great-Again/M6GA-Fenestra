"""tools/subset_hif.py on small synthetic fonts and a synthetic card folder. No firmware, no fontTools."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import subset_hif as tool
import ttf2hif as hif

ICONS = dict.fromkeys(hif.STOCK_PUA_CPS)
STOCK_TEXT = '设定菜单'


def glyph(cp, size=0):
    # a different outline for every character; `size` tells fonts apart
    return hif.encode_hif_glyph([[(cp % 997, size, 1), (cp % 997 + 400, size, 1), (cp % 991 + 9, 900 + cp % 89, 1)]], 2048)


def font(cps, size=0, boxes=()):
    blobs = [hif.build_notdef_glyph(), *(glyph(cp, size) for cp in sorted(cps))]
    pairs = [(cp, i) for i, cp in enumerate(sorted(cps), 1)]
    if boxes:
        blobs.append(blobs[0])
        pairs += [(cp, len(blobs) - 1) for cp in boxes]
    cmap = hif.build_cmap_bytes(pairs)
    loca, glyf = hif.build_loca_and_glyf(blobs)
    header = struct.pack('<8shhHHII6Hhh', b'hif\x01\x00\x02\x00\x00', hif.HIF_ASCENDER, hif.HIF_DESCENDER,
                         hif.HIF_MAX_ADV, hif.HIF_EM_H, hif.HIF_SCALE_X, hif.HIF_SCALE_Y, *hif.HIF_DEF_HADV,
                         *hif.HIF_DEF_VADV, hif.HIF_UL_POS, hif.HIF_UL_THICK)
    return header + struct.pack('<III', 52, 52 + len(cmap), 52 + len(cmap) + len(loca)) + cmap + loca + glyf


def write_firmware(path, cps):
    cmap = bytes(16) + hif.build_cmap_bytes((cp, i) for i, cp in enumerate(sorted(cps), 1))
    loca, glyf = hif.build_loca_and_glyf([hif.build_notdef_glyph(), *(glyph(cp, 77) for cp in sorted(cps))])
    stock = bytearray(hif.STOCK_FID2_SIZE)
    struct.pack_into('<8shhHHII6H', stock, 0, b'hif\x01\x00\x02\x06\x00', hif.HIF_ASCENDER, hif.HIF_DESCENDER,
                     hif.HIF_MAX_ADV, hif.HIF_EM_H, hif.HIF_SCALE_X, hif.HIF_SCALE_Y, *hif.HIF_DEF_HADV,
                     *hif.HIF_DEF_VADV)
    struct.pack_into('<III', stock, 40, 64, 64 + len(cmap), 64 + len(cmap) + len(loca))
    tables = cmap + loca + glyf
    stock[64:64 + len(tables)] = tables
    with path.open('wb') as file:
        file.seek(hif.STOCK_FID2_VA - hif.EG_XIP_BASE)
        file.write(stock)


class SubsetHifTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.card = self.root / 'FENESTRA'
        (self.card / 'FONTS').mkdir(parents=True)
        (self.card / 'PORTS').mkdir()
        self.eg = self.root / 'app.bin'
        write_firmware(self.eg, {*map(ord, STOCK_TEXT), *ICONS, *range(0x20, 0x7F)})
        everything = {*range(0x20, 0x7F), *range(0x4E00, 0x9FA6), *ICONS} | {ord(c) for c in hif.EXTRA_UI_CHARS}
        self.full = font(everything - {ord('单'), ord('缺'), ord('框')}, boxes=[ord('框')])
        self.small = self.card / 'FONTS/ZH_CN.HIF'
        self.kept = self.card / 'FONTS/ZH_FULL.HIF'
        self.small.write_bytes(self.full)

    def run_tool(self, *extra):
        return subprocess.run([sys.executable, '-B', str(ROOT / 'tools/subset_hif.py'), '--dir', str(self.card),
                               '--eg', str(self.eg), *map(str, extra)], capture_output=True, text=True,
                              encoding='utf-8', timeout=120)

    def test_card_folder(self):
        (self.card / 'a.wlm').write_bytes(b'\x7fELF\x01\x02' + '手持辅助'.encode() + b'\0\x90\x91')
        (self.card / 'PORTS/P_1.BIN').write_bytes(b'\x11\x22\0\0' + '黑电平'.encode('utf-16-le') + b'\0\0')
        (self.card / 'a.manifest.json').write_text(json.dumps({'name_zh': '胶片'}), encoding='ascii')
        (self.card / 'LUTS').mkdir()
        (self.card / 'LUTS/暖色.cube').write_text('TITLE "复古"\n', encoding='utf-8')
        done = self.run_tool()
        self.assertEqual(done.returncode, 0, done.stderr)
        mapping, glyphs = tool.parse_hif(self.small.read_bytes())
        old_map, old = tool.parse_hif(self.full)
        used = {ord(c) for c in '手持辅助黑电平胶片暖色复古'}
        self.assertLessEqual(used | {ord(c) for c in STOCK_TEXT} | set(ICONS) | set(range(0x20, 0x7F)), set(mapping))
        self.assertLess(len(mapping), 300)
        for cp, gid in mapping.items():
            self.assertNotEqual(gid, 0)
            self.assertEqual(glyphs[gid], glyph(cp, 77) if cp == ord('单') else old[old_map[cp]])
        self.assertEqual(self.kept.read_bytes(), self.full)
        self.assertEqual(self.small.read_bytes()[:40], self.full[:40])

        # again, from the complete font: the same bytes, and a character more when a file has one more
        first = self.small.read_bytes()
        self.assertEqual(self.run_tool().returncode, 0)
        self.assertEqual(self.small.read_bytes(), first)
        (self.card / 'NOTE.TXT').write_text('鹤', encoding='utf-8')
        self.assertEqual(self.run_tool().returncode, 0)
        self.assertEqual(set(tool.parse_hif(self.small.read_bytes())[0]) - set(mapping), {ord('鹤')})
        self.assertEqual(self.kept.read_bytes(), self.full)

    def test_missing_outline(self):
        (self.card / 'a.wlm').write_bytes('\0缺框\0'.encode())
        strict = self.run_tool('--strict')
        self.assertEqual(strict.returncode, 1)
        self.assertIn('a.wlm: 框缺', strict.stderr)
        self.assertEqual(self.small.read_bytes(), self.full)
        self.assertFalse(self.kept.exists())
        self.assertEqual(self.run_tool().returncode, 0)
        self.assertFalse({ord('缺'), ord('框')} & set(tool.parse_hif(self.small.read_bytes())[0]))

    def test_newer_font_is_not_thrown_away(self):
        self.kept.write_bytes(font({*range(0x20, 0x7F), ord('设')}))
        done = self.run_tool()
        self.assertEqual(done.returncode, 1)
        self.assertIn('newer font', done.stderr)
        self.assertEqual(self.small.read_bytes(), self.full)

    def test_damaged_font(self):
        for bad in (b'', b'HIF\x01' + self.full[4:], self.full[:-3], self.full[:6] + b'\6\0' + self.full[8:]):
            self.small.write_bytes(bad)
            self.assertEqual(self.run_tool().returncode, 1)
            self.assertEqual(self.small.read_bytes(), bad)

    def test_dry_run_and_sources(self):
        repo = self.root / 'repo'
        (repo / 'src').mkdir(parents=True)
        (repo / 'src/menu.c').write_text('// 注释\nf(u"开", "\\u70e7");\n', encoding='utf-8')
        self.assertEqual(tool.scan_source(repo), {ord('开'), ord('烧')})
        self.assertEqual(self.run_tool('--dry-run', '--source', repo).returncode, 0)
        self.assertEqual(self.small.read_bytes(), self.full)
        self.assertFalse(self.kept.exists())

    def test_binary_scan_ignores_code_and_ascii(self):
        self.assertEqual(tool.scan_binary(b'\0\0' + b'it was already on\0\0\0'), set())
        self.assertEqual(tool.scan_binary(struct.pack('<6I', *range(0x4E00, 0x4E30, 8))), set())
        self.assertEqual(tool.scan_binary('\0开\0'.encode()), {ord('开')})


if __name__ == '__main__':
    unittest.main()
