"""Build the discovered pixel-shift service against a memory-only directory."""
import os
from pathlib import Path
import struct
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from tests.test_z63_milestone2_host import STUB_PROFILE

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))
import z63_port_services


class PixelShiftTests(unittest.TestCase):
    def test_discovered_service(self):
        # Only this manifest has to be discoverable without a firmware image.
        manifest = z63_port_services.SERVICES / 'pixel_shift/service.json'
        with patch.object(z63_port_services, 'SERVICES') as root:
            root.glob.return_value = [manifest]
            service, = z63_port_services.discover(b'')
        self.assertEqual(service.name, 'pixel_shift')
        self.assertEqual((service.binding, service.version, service.routes),
                         ('camera.photo.pixel_shift', 2, []))
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('no host C compiler available')
        profile = STUB_PROFILE.replace('(uintptr_t)test_card_dir_', '(uintptr_t)dir_').replace(
            'FX_PORT_CARD_DIR_NEXT ((uintptr_t)0)', 'FX_PORT_CARD_DIR_NEXT ((uintptr_t)dir_next)')
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / 'platform_port_profile.h').write_text(profile, encoding='utf-8')
            exe = Path(tmp) / 'pixel_shift.exe'
            ms = ROOT / 'src/platform/z63_c201/module_services'
            subprocess.run([
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-Wshadow', '-Wconversion',
                '-DFX_CARD_PORT_INPUTS=1', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                f'-DFX_Z63_SERVICE_BINDING="{service.binding}"', f'-DFX_Z63_SERVICE_VERSION={service.version}u',
                f'-I{tmp}', f'-I{ROOT / "include"}', f'-I{ROOT / "src"}', f'-I{ms}', f'-I{ms / "port_abi"}',
                f'-I{ROOT / "src/platform/common"}',
                f'-I{service.sources[0].parent}', str(ROOT / 'tests/z63_pixel_shift_fixture.c'),
                str(ROOT / 'src/memory.c'), '-o', str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True)

    @unittest.skipUnless(os.environ.get('FENESTRA_Z63_ORIGINAL'), 'needs C2.01 image')
    def test_stock_playback_retouch(self):
        """Check the photo i menu and the Retouch event donor used by the host fixture."""
        from platform_profiles import load, BASE
        profile, image = load('z63-c201', Path(os.environ['FENESTRA_Z63_ORIGINAL']))
        port = profile['port']
        # Translate the initialized descriptor pointers using the known Setup descriptor.
        setup = struct.pack('<QQQ', port['SETUP_HEADER'], port['SETUP_ROWS'], port['SETUP_EVENTS'])
        offset = image.index(setup) - 8 - port['SETUP_DESCRIPTOR']

        def descriptor(group, page):
            start = profile['native_pages']['first'] + (page - 1) * 96
            identity, pointer = struct.unpack_from('<I76xQ', image, start)
            self.assertEqual(identity, page << 16 | group)
            return struct.unpack_from('<I4xQQQH', image, pointer + offset)

        self.assertEqual(descriptor(2, 0x33b)[-1], 11)
        _, _, parent_rows, _, _ = descriptor(3, 0x606)
        flags, header, _, events, count = descriptor(3, 0x60e)
        self.assertEqual((flags, count), (0x80000808, 17))
        # The parent Retouch item and the nested page title use the same resource.
        title, = struct.unpack_from('<I', image, header - BASE + 204)
        self.assertEqual((title,), struct.unpack_from('<I', image, parent_rows - BASE + 17 * 44))
        self.assertEqual(title, 0x2d9)
        donor, = struct.unpack_from('<Q', image, events - BASE + (count - 1) * 8)
        codes = [struct.unpack_from('<H', image, donor - BASE + i * 32)[0] for i in range(30)]
        self.assertEqual(codes.index(0x3f2), 29)
        for event in (0x2b2, 0x2cd, 0x2b3, 0x2b8, 0x2cc, 0x2db):
            self.assertEqual(codes.count(event), 1)

    @unittest.skipUnless(os.environ.get('FENESTRA_Z63_ORIGINAL'), 'needs C2.01 image')
    def test_stock_shift_codes(self):
        """Replay the C2.01 MakerNote 0x005e writer and VR position command builder."""
        try:
            import unicorn as uc
            from unicorn import arm64_const as reg
        except ImportError:
            self.skipTest('needs Unicorn')
        from platform_profiles import load, BASE
        _, image = load('z63-c201', Path(os.environ['FENESTRA_Z63_ORIGINAL']))
        vm = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        vm.ctl_set_cpu_model(reg.UC_CPU_ARM64_MAX)
        vm.reg_write(reg.UC_ARM64_REG_CPACR_EL1, 0x300000)
        for page in (0x40716000, 0x4071e000, 0x40f34000, 0x40f36000, 0x40f38000, 0x40f46000,
                     0x40f71000, 0x4116b000, 0x41176000, 0x4163b000, 0x441bd000):
            vm.mem_map(page, 4096)
            vm.mem_write(page, image[page - BASE:page - BASE + 4096])
        # Initialized RAM tables for group codes and in-group frame codes.
        vm.mem_map(0xa02b0d000, 0xd000)
        vm.mem_write(0xa02b0d000, image[0x454fa000 - BASE:0x45507000 - BASE])
        for page in (0xa03d78000, 0xa03d81000, 0xa04ce6000, 0xa04808000):
            vm.mem_map(page, 4096)
        data = 0x50000000
        vm.mem_map(data, 0x10000)
        meta, tag, job, dest = data + 0x1000, data + 0x6000, data + 0x6100, data + 0x6400
        vm.mem_write(data + 8, struct.pack('<Q', meta))
        # The version string is supplied by the camera at startup.
        vm.mem_write(0xa04808dd8, struct.pack('<Q', data + 32))
        vm.mem_write(data + 32, b'0100')
        vm.reg_write(reg.UC_ARM64_REG_SP, data + 0xe000)
        vm.reg_write(reg.UC_ARM64_REG_X24, data)
        vm.reg_write(reg.UC_ARM64_REG_X25, data + 8)
        for mode, shots in enumerate((1, 4, 8, 16, 32)):
            vm.mem_write(data, struct.pack('<I', 0x11 if mode else 0))
            for ordinal in range(1, shots + 1):
                with self.subTest(shots=shots, ordinal=ordinal):
                    for where in (0xa03d78f40, 0xa03d816f8):
                        vm.mem_write(where, struct.pack('<II', ordinal, shots))
                    vm.mem_write(meta + 0x4490, b'\xff' * 28)
                    vm.emu_start(0x40f71bc8, 0x40f71d60, count=400)
                    self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), 0x40f71d60)
                    vm.mem_write(job + 0x10, struct.pack('<QQQ', tag, 0, dest))
                    vm.mem_write(dest, b'\xff' * 28)
                    vm.reg_write(reg.UC_ARM64_REG_X0, tag)
                    vm.reg_write(reg.UC_ARM64_REG_X1, data)
                    vm.reg_write(reg.UC_ARM64_REG_X2, job)
                    vm.reg_write(reg.UC_ARM64_REG_LR, data)
                    vm.emu_start(0x4071ebfc, data, count=300)
                    self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), data)
                    self.assertEqual(vm.mem_read(tag + 4, 8), struct.pack('<II', 28, dest - tag))
                    code = ordinal + 12 if shots == 8 and ordinal > 4 else ordinal
                    expected = b'0100' + bytes([mode, code if mode else 0]) + bytes(22)
                    self.assertEqual(vm.mem_read(dest, 28), expected)
                    if not mode:
                        continue
                    # Same capture state, through the command builder just before VR dispatch.
                    # Skip only the unrelated context getter between these two blocks.
                    vm.emu_start(0x40f38124, 0x40f38144, count=80)
                    self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), 0x40f38144)
                    self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_X19), code)
                    vm.emu_start(0x40f38148, 0x40f38174, count=32)
                    self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), 0x40f38174)
                    packet = vm.reg_read(reg.UC_ARM64_REG_X0)
                    pair = struct.unpack('<hh', vm.mem_read(packet + 4, 4))
                    # Tenths of one pixel. The second pass is shifted two full rows.
                    base = ((0, 0), (5, 0), (5, -5), (0, -5))[(code - 1) // 4 % 4]
                    step = ((0, 0), (10, 0), (10, -10), (0, -10))[(code - 1) % 4]
                    self.assertEqual(pair, (base[0] + step[0], base[1] + step[1] - 20 * (code > 16)))

    @unittest.skipUnless(os.environ.get('FENESTRA_Z63_ORIGINAL'), 'needs C2.01 image')
    def test_stock_no_replace(self):
        """Replay open flag translation and the existing-entry branch without disk I/O."""
        try:
            import unicorn as uc
            from unicorn import arm64_const as reg
        except ImportError:
            self.skipTest('needs Unicorn')
        from platform_profiles import load, BASE
        _, image = load('z63-c201', Path(os.environ['FENESTRA_Z63_ORIGINAL']))
        vm = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        for page in (0x40905000, 0x40907000, 0x408fe000):
            vm.mem_map(page, 4096)
            vm.mem_write(page, image[page - BASE:page - BASE + 4096])
        record = 0x50000000
        vm.mem_map(record, 4096)
        vm.reg_write(reg.UC_ARM64_REG_SP, record + 1024)
        for flags, conflict in ((0x101, True), (0x301, False)):
            vm.reg_write(reg.UC_ARM64_REG_X19, record)
            vm.reg_write(reg.UC_ARM64_REG_W21, flags)
            vm.emu_start(0x40905c08, 0x40905ce4, count=50)
            self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), 0x40905ce4)
            vm.reg_write(reg.UC_ARM64_REG_X2, record)
            vm.emu_start(0x409078ec, 0x4090791c, count=24)
            self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), 0x4090791c)
            vm.reg_write(reg.UC_ARM64_REG_X22, vm.reg_read(reg.UC_ARM64_REG_X4))
            vm.emu_start(0x408fe86c, 0, count=3)
            self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_PC), 0x408fe964 if conflict else 0x408fe878)
            if conflict:
                # Skip the directory release. The operation must return an error.
                vm.emu_start(0x408fe970, 0x408fe97c, count=4)
                self.assertEqual(vm.reg_read(reg.UC_ARM64_REG_W21), 0x80000002)
