"""Host checks for the pinned C2.01 pixel-shift preimages."""
from pathlib import Path
import os
import unittest

ROOT = Path(__file__).resolve().parents[1]
import sys
sys.path.insert(0, str(ROOT / "host"))
import z63_c24_preimages as preimages  # noqa: E402


class C24PreimageTests(unittest.TestCase):
    def test_ranges_flags_and_negative_nefx_evidence(self):
        audit = preimages.audit_ranges()
        expected_deferred = [
            {"name": name, "address": f"{address:#x}", "bytes": size, "flags": 3}
            for name, address, size, _digest in preimages.WINDOWS
            if not preimages.in_stage6_mapped(address, size)
        ]
        self.assertEqual(audit["deferred"], expected_deferred)
        deferred_names = {entry["name"] for entry in audit["deferred"]}
        self.assertIn("pixel.retouch_registry", deferred_names)
        self.assertIn("pixel.mode_read", deferred_names)
        self.assertEqual(preimages.window_flags(0x45501514, 4), 3)
        self.assertEqual(preimages.window_flags(0x40894cf8, 0x44), 3)
        self.assertEqual(preimages.window_flags(0x43C2F1F0, 0x1E4), 0)
        rows = [(name, address, size, bytes.fromhex(digest))
                for name, address, size, digest in preimages.WINDOWS]
        asm = "\n".join(preimages.assembly_rows(rows))
        self.assertIn(".global fx_z63_c24_preimages", asm)
        self.assertIn(".quad 0x45303170\n.word 0x58,0x3", asm)
        self.assertIn(".quad 0x40894cf8\n.word 0x44,0x3", asm)
        self.assertEqual(preimages.RETOUCH_TEXTS[0], 0x3B3)
        self.assertEqual(len(preimages.RETOUCH_TEXTS), 11)

    @unittest.skipUnless(os.environ.get("FENESTRA_Z63_ORIGINAL") or
                         os.environ.get("Z63_STOCK_EG_201"),
                         "set FENESTRA_Z63_ORIGINAL or Z63_STOCK_EG_201")
    def test_original_image_preimages(self):
        original = os.environ.get("FENESTRA_Z63_ORIGINAL") or os.environ["Z63_STOCK_EG_201"]
        rows = preimages.validate(Path(original).read_bytes())
        self.assertEqual(len(rows), len(preimages.WINDOWS))


if __name__ == "__main__":
    unittest.main()
