"""C2.01 slot-0 exclusive single-card multi-camera selection checks."""
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))

from platform_profiles import (
    PROFILES,
    boot_filename, firmware_tag, port_target_tag, validate_unique_firmware_tags,
)
from z63_loader_profile import TARGET, load


class Z63Slot0ExclusiveTest(unittest.TestCase):
    def test_c201_tag6_port_name_and_slot0_only_profile(self):
        firmware = os.environ.get('Z63_STOCK_EG_201') or os.environ.get('FENESTRA_Z63_ORIGINAL')
        if not firmware:
            self.skipTest('FENESTRA_Z63_ORIGINAL not set')
        profile, _ = load(firmware)
        self.assertEqual(firmware_tag(profile['sha256']), '236BBD')
        self.assertEqual(boot_filename(profile['sha256']), 'BOOT.BIN')
        self.assertEqual(port_target_tag(TARGET, profile['sha256']), 'P_236BBD')
        self.assertEqual(profile.get('boot_drive', 'A'), 'A')
        self.assertNotIn('B:', str(profile.get('boot_drive', 'A')))
        tags = validate_unique_firmware_tags({**PROFILES, TARGET: profile})
        self.assertEqual(tags['236BBD'], 'z63-c201')

    def test_loader_embeds_only_slot0_and_stock_fallback(self):
        firmware = os.environ.get('Z63_STOCK_EG_201') or os.environ.get('FENESTRA_Z63_ORIGINAL')
        if not firmware:
            self.skipTest('FENESTRA_Z63_ORIGINAL not set')
        from build_card_loader import build as build_loader
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'loader'
            build_loader(TARGET, firmware, out, boot_log=True)
            header = (out / 'card_boot_profile.h').read_text(encoding='ascii')
            self.assertIn("#define FX_BOOT_DRIVE 'A'", header)
            self.assertIn('#define FX_BOOT_FIRMWARE_TAG "236BBD"', header)
            self.assertIn('"A:\\\\FENESTRA\\\\BOOT.BIN"', header)
            self.assertIn('"P_236BBD"', header)
            self.assertNotIn('B:', header)
            source = (ROOT / 'src' / 'card_boot_entry.c').read_text(encoding='utf-8')
            self.assertNotIn('"B:', source)
            self.assertIn('atomic_compare_exchange_strong(CTRL_W(alias, 0u), &expected, SKIPPED)', source)


if __name__ == '__main__':
    unittest.main()
