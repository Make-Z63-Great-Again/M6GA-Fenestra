"""Offline AnyZCam .zplugin build, preimage check, and replay for Z6III C2.01."""
import os
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))


@unittest.skipUnless(os.environ.get('Z63_STOCK_EG_201'), 'set Z63_STOCK_EG_201 to a local C2.01 EG')
class Z63ZpluginLoaderTests(unittest.TestCase):
    def test_c201_loader_zplugin_offline_replay_and_preimages(self):
        from build_card_loader import LOADER, RESERVATION_END, build as build_loader
        from z63_loader_profile import DISPATCH, TARGET, load as load_z63
        from zplugin import HEADER_V6, RECORD_V6, inspect_zplugin

        firmware = Path(os.environ['Z63_STOCK_EG_201']).resolve(strict=True)
        profile, original = load_z63(firmware)
        self.assertEqual(profile['sha256'][:6].upper(), '236BBD')
        with tempfile.TemporaryDirectory(prefix='z63-zplugin-', dir=ROOT / 'build') as tmp:
            out = Path(tmp)
            report = build_loader(TARGET, firmware, out / 'loader', emit_main=True)
            self.assertFalse(report['flashable'])
            self.assertGreater(report['loader_bytes'], 0)
            self.assertLessEqual(report['loader_bytes'], 8192)
            self.assertEqual(report['boot_drive'], 'A')
            self.assertEqual(report['zplugin_touched_units'], [15, 107])

            candidate = (out / 'loader' / 'bootstrap.main').read_bytes()
            raw_zp = (out / 'loader' / report['zplugin_file']).read_bytes()
            self.assertEqual(report['zplugin_records'], int.from_bytes(raw_zp[16:20], 'little'))
            inspected = inspect_zplugin(raw_zp, original=original, expected_patched=candidate)
            self.assertTrue(inspected['replayed'])
            self.assertEqual(inspected['vendor'], 'Nikon')
            self.assertEqual(inspected['model'], 'Z6III')
            self.assertEqual(inspected['firmware_u32'], '0x00020001')
            self.assertEqual(inspected['region'], 'nor-eg')

            # Only the 0x401fd000..0x401ff000 loader reservation and the 4-byte
            # system_dispatch branch may change; LOADER partition stays stock.
            diff_offsets = [i for i, (a, b) in enumerate(zip(original, candidate)) if a != b]
            self.assertTrue(diff_offsets)
            for offset in diff_offsets:
                va = offset + 0x40160000
                self.assertTrue(LOADER <= va < RESERVATION_END or DISPATCH <= va < DISPATCH + 4)
            self.assertEqual(candidate[:LOADER - 0x40160000], original[:LOADER - 0x40160000])

            # Every record's preimage CRC-32 must match the stock C2.01 image.
            count = int.from_bytes(raw_zp[16:20], 'little')
            for index in range(count):
                rec = RECORD_V6.unpack_from(raw_zp, HEADER_V6.size + index * RECORD_V6.size)
                _region, size, start, _data_off, orig_crc, _res_crc = rec
                import zlib
                self.assertEqual(zlib.crc32(original[start:start + size]) & 0xffffffff, orig_crc)

            # Wrong stock firmware (one bit flipped outside the patch windows) fails closed.
            bad = bytearray(original)
            bad[0x100] ^= 1
            with self.assertRaisesRegex(ValueError, 'original region SHA-256'):
                inspect_zplugin(raw_zp, original=bad)

            # CLI zplugin-inspect accepts the raw EG image directly for z63-c201.
            cli = __import__('subprocess').run(
                [sys.executable, '-B', str(ROOT / 'fenestra.py'), 'zplugin-inspect',
                 str(out / 'loader' / report['zplugin_file']),
                 '--target', TARGET, '--original', str(firmware)],
                cwd=ROOT, capture_output=True, text=True, timeout=60,
            )
            self.assertEqual(cli.returncode, 0, cli.stdout + cli.stderr)
            self.assertIn('"replayed": true', cli.stdout)


if __name__ == '__main__':
    unittest.main()
