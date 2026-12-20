"""C2.01 FNOR v1/v2 SOLID/SNOR_USER/Live-DDR profile and Port route checks."""
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))

from inspect_nor_access import verify_nor_access
from inspect_nor_cpu import verify_nor_cpu
from inspect_nor_layout import decode_layout
from inspect_nor_resource import verify_nor_resource
from z63_loader_profile import TARGET, load


class Z63NorOverlayTest(unittest.TestCase):
    def test_original_c201_nor_profiles(self):
        firmware = os.environ.get('FENESTRA_Z63_ORIGINAL')
        if not firmware:
            self.skipTest('FENESTRA_Z63_ORIGINAL not set')
        _, original = load(firmware)
        layout = decode_layout(original, 0x5464268, 0x40160000)
        self.assertEqual([(row['mapped_start'], row['mapped_end']) for row in layout], [
            (0x40000000, 0x40160000),
            (0x40160000, 0x45980000),
            (0x45980000, 0x48000000),
        ])
        access = verify_nor_access(TARGET, original)
        self.assertEqual(access['request_mutex'], '0xa03054d58')
        self.assertEqual(len(access['request_wrappers']), 4)
        resource = verify_nor_resource(TARGET, original)
        self.assertEqual(resource['site'], 0x40d71868)
        self.assertEqual(resource['mapper'], 0x40cb8098)
        self.assertNotIn('copy_submit', resource)
        cpu = verify_nor_cpu(TARGET, original)
        self.assertEqual(cpu['mmu_unmap'], 0x401701cc)
        self.assertEqual(cpu['mmu_map'], 0x40170194)
        self.assertEqual(cpu['mmu_protect'], 0x40170138)
        self.assertEqual(cpu['ram_range'], [0xa00000000, 0xa80000000])

    def test_c201_port_installs_seven_default_off_fnor_routes(self):
        firmware = os.environ.get('Z63_STOCK_EG_201') or os.environ.get('FENESTRA_Z63_ORIGINAL')
        if not firmware:
            self.skipTest('FENESTRA_Z63_ORIGINAL not set')
        from build_card_fenestra import build_core
        from build_z63_card_port import NOR_SITES, build
        from card_payload import parse_header
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            core_dir = tmp_path / 'core'
            build_core(core_dir)
            report = build(firmware, core_dir, tmp_path / 'card')
            self.assertTrue(report['nor_overlay_routes'])
            self.assertFalse(report['nor_overlay_default_on'])
            self.assertEqual(len(report['nor_routes']), 7)
            boot = (tmp_path / 'card' / 'FENESTRA' / 'BOOT.BIN').read_bytes()
            header = parse_header(boot)
            self.assertEqual(header['magic'], 'FNB3')
            _, original = load(firmware)
            resource = verify_nor_resource(TARGET, original)
            cpu = verify_nor_cpu(TARGET, original)
            befores = {
                resource['site']: resource['before'], resource['site2']: resource['before2'],
                resource['site3']: resource['before3'],
                cpu['callback_wrapper']: cpu['callback_wrapper_before'],
                cpu['mmu_unmap']: cpu['mmu_unmap_before'],
                cpu['mmu_map']: cpu['mmu_map_before'],
                cpu['mmu_protect']: cpu['mmu_protect_before'],
            }
            self.assertEqual(set(befores), set(NOR_SITES))
            for site in NOR_SITES:
                offset = site - 0x40160000
                self.assertEqual(original[offset:offset + 4].hex(), befores[site])
            self.assertTrue(list((tmp_path / 'card' / 'FENESTRA' / 'PORTS').glob('P_*.BIN')))
            self.assertNotIn(resource['mapper'], NOR_SITES)
            self.assertEqual(report['nor_solid_end'], 0x45980000)
            self.assertEqual(report['nor_snor_user_end'], 0x48000000)


if __name__ == '__main__':
    unittest.main()
