"""Validate explicit test build input without opening any camera connection."""
from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from build_card_fenestra import developer_card_mask


def record(mask, master=1, version=b'FXGT6'):
    body = struct.pack('<8sIQ', version, master, mask)
    return body + struct.pack('<I', zlib.crc32(body))


class DeveloperCardBuildTests(unittest.TestCase):
    def test_no_implicit_default(self):
        self.assertIsNone(developer_card_mask('z63-c201', None))

    def test_explicit_profile(self):
        mask = 0x390ac081004092
        with tempfile.TemporaryDirectory() as d:
            p = Path(d) / 'GATE.CFG'
            valid = record(mask)
            p.write_bytes(valid)
            self.assertEqual(developer_card_mask('z63-c201', p), mask)
            with self.assertRaises(ValueError):
                developer_card_mask('other', p)
            for data in [valid[:-1], valid + b'x', valid[:20] + bytes(4), record(mask, 0),
                         record(mask, version=b'FXGT5'), record(mask & ~(1 << 41)),
                         record(mask | (1 << 21)), record(mask | (1 << 30)), record(1 << 63 | mask)]:
                with self.subTest(record=data):
                    p.write_bytes(data)
                    with self.assertRaises(ValueError):
                        developer_card_mask('z63-c201', p)
