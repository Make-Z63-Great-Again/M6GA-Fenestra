"""Host regressions for the C6 YCX81 preimage table and build wiring."""
from pathlib import Path
import hashlib
import os
import struct
import subprocess
import sys
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "host"))
import z63_c6_preimages as c6  # noqa: E402


class C6PreimageTests(unittest.TestCase):
    def test_windows_are_mapped_and_flags_follow_stage6_boundary(self):
        self.assertEqual(len(c6.WINDOWS), 35)
        for name, address, size, _digest in c6.WINDOWS:
            expected = (0 if (c6.in_stage6_mapped(address, size) and
                              not c6.is_runtime_mutated_ddr(address, size)) else 3)
            self.assertEqual(c6.window_flags(address, size), expected, name)
        self.assertEqual(c6.window_flags(0x40c98b40, 0x1f30), 3)
        self.assertEqual(c6.window_flags(0x45501514, 0x24), 3)
        self.assertEqual(c6.window_flags(0xa02813268, 0x2a8), 3)
        rows = [(name, address, size, bytes.fromhex(digest))
                for name, address, size, digest in c6.WINDOWS]
        asm = "\n".join(c6.assembly_rows(rows))
        self.assertIn(".global fx_z63_c6_preimages", asm)
        self.assertIn(".quad 0x4061dc30\n.word 0x70,0x3", asm)
        self.assertIn(".quad 0xa02813268\n.word 0x2a8,0x3", asm)
        self.assertIn(".quad 0x42230000\n.word 0x100,0x0", asm)
        self.assertTrue(asm.endswith(".byte " + ",".join("0" for _ in range(32))))

    def test_build_wires_combined_preimage_table_and_ai_sources(self):
        builder = (ROOT / "host/build_z63_card_port.py").read_text(encoding="utf-8")
        preimage_c = (ROOT / "src/platform/z63_c201/preimage.c").read_text(encoding="utf-8")
        self.assertIn("import z63_c6_preimages as c6_preimages_mod", builder)
        self.assertIn("c6_preimages = c6_preimages_mod.validate(original)", builder)
        self.assertIn("*c6_preimages_mod.assembly_rows(c6_preimages)", builder)
        self.assertIn("fx_z63_c6_preimages", preimage_c)
        self.assertNotIn("'src/platform/z63_c201/ai_models.c'", builder)
        self.assertNotIn("'src/platform/z63_c201/ai_menu.c'", builder)
        self.assertIn("'src/platform/z63_c201/sdk_services/z63_ai.c'", builder)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ.get("Z63_STOCK_EG_201"),
                         "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201 to a C2.01 EG image")
    def test_original_image_preimages(self):
        original = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ["Z63_STOCK_EG_201"]
        report = ROOT / "build" / "c6-preimages.json"
        report.parent.mkdir(exist_ok=True)
        subprocess.run([sys.executable, "tests/verify_c6_preimages.py",
                        "--original", original, "--json", str(report)],
                       cwd=ROOT, check=True, timeout=120)
        self.assertIn('"passed": true', report.read_text(encoding="utf-8"))

    @unittest.skipUnless(os.environ.get("YCX81_MODEL_DIR"),
                         "set YCX81_MODEL_DIR to the pinned YCX81 model directory")
    def test_ycx81_model_vectors(self):
        folder = Path(os.environ["YCX81_MODEL_DIR"])
        geometry = {row[0]: row for row in c6.STOCK_MODELS}
        for slot, _variant, version, crc, name, digest in c6.YCX81_MODELS:
            path = folder / name
            self.assertTrue(path.is_file(), name)
            data = path.read_bytes()
            _s, _mid, hoff, plen, _scrc, _rom = geometry[slot]
            self.assertEqual(len(data), 64 + plen, name)
            self.assertEqual(hashlib.sha256(data).hexdigest(), digest, name)
            magic, hver, _arch, _z, hplen, pcrc, _pad, hhoff, mver = \
                struct.unpack_from("<9I", data, 0)
            hcrc = struct.unpack_from("<I", data, 0x3C)[0]
            self.assertEqual(magic, 0x314D385A)
            self.assertEqual(hver, 1)
            self.assertEqual(hplen, plen)
            self.assertEqual(hhoff, hoff)
            self.assertEqual(mver, version)
            self.assertEqual(pcrc, crc)
            self.assertEqual(zlib.crc32(data[:0x3C]) & 0xFFFFFFFF, hcrc)
            self.assertEqual(zlib.crc32(data[64:]) & 0xFFFFFFFF, crc)


if __name__ == "__main__":
    unittest.main()
