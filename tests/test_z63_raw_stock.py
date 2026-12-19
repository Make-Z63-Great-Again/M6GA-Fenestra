"""Replay the original C2.01 quality conversion against a copied settings fixture."""

import os
from pathlib import Path
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'host'))
from build_z63_card_port import RAW_CALLS
from z63_loader_profile import BASE, load


class Z63RawStockTests(unittest.TestCase):
    @unittest.skipUnless(os.environ.get('Z63_STOCK_EG_201'), 'set Z63_STOCK_EG_201 to a local C2.01 EG')
    def test_all_ordinary_quality_indices_round_trip(self):
        from unicorn import UC_ARCH_ARM64, UC_HOOK_CODE, UC_MODE_LITTLE_ENDIAN, Uc
        from unicorn.arm64_const import (
            UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP, UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
        )

        _, stock = load(Path(os.environ['Z63_STOCK_EG_201']))
        emulator = Uc(UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN)
        pages = {addr & ~0xfff for _, addr, _, _ in RAW_CALLS}
        for page in pages:
            emulator.mem_map(page, 0x1000)
            emulator.mem_write(page, stock[page - BASE:page - BASE + 0x1000])
        emulator.mem_map(0x80000000, 0x2000)
        ret, stack = 0x80000000, 0x80002000
        keys = (0x06000503, 0x06000502, 0x06000504)
        settings = dict(zip(keys, (2, 3, 1)))
        firmware_get, batch_get, batch_set = 0x403ffcd0, 0x403ffce8, 0x403ffcec

        def setting_thunk(uc, address, size, _):
            self.assertEqual(size, 4)
            x0 = uc.reg_read(UC_ARM64_REG_X0)
            if address == firmware_get:
                uc.reg_write(UC_ARM64_REG_X0, settings[x0])
            else:
                self.assertEqual(x0, 0xa02848d0c)
                self.assertEqual(uc.reg_read(UC_ARM64_REG_X2), 3)
                values = uc.reg_read(UC_ARM64_REG_X1)
                if address == batch_get:
                    uc.mem_write(values, struct.pack('<3I', *(settings[k] for k in keys)))
                else:
                    settings.update(zip(keys, struct.unpack('<3I', uc.mem_read(values, 12))))
            uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_LR))

        for address in (firmware_get, batch_get, batch_set):
            emulator.hook_add(UC_HOOK_CODE, setting_thunk, begin=address, end=address)

        def call(address, arg=0):
            emulator.reg_write(UC_ARM64_REG_SP, stack)
            emulator.reg_write(UC_ARM64_REG_LR, ret)
            emulator.reg_write(UC_ARM64_REG_X0, arg)
            emulator.emu_start(address, ret, count=256)
            self.assertEqual(emulator.reg_read(UC_ARM64_REG_PC), ret)
            return emulator.reg_read(UC_ARM64_REG_X0)

        for index in range(13):
            with self.subTest(index=index):
                call(0x404fc5b8, index)
                self.assertEqual(call(0x40505ac0), index)
                self.assertEqual(settings[keys[1]], 0 if index < 6 else 1 if index == 6 else 3)
                if index < 6:
                    self.assertEqual((settings[keys[0]], settings[keys[2]]),
                                     (index // 2, 1 - index % 2))
                if index == 6:
                    self.assertEqual((settings[keys[0]], settings[keys[2]]), (2, 0))

    @unittest.skipUnless(os.environ.get('Z63_STOCK_EG_201'), 'requires stock C2.01 EG')
    def test_hsfc_selectors(self):
        from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN
        from unicorn import arm64_const as reg
        _, stock = load(Path(os.environ['Z63_STOCK_EG_201']))
        u = Uc(UC_ARCH_ARM64, UC_MODE_LITTLE_ENDIAN)
        u.mem_map(0x80000000, 0x2000)
        u.reg_write(reg.UC_ARM64_REG_SP, 0x80001000)
        for addr, slot, flag, delta in ((0x40ec13ac, 0x5c, 19, 10),
                                        (0x40ec2ed4, 0x50, 24, 9)):
            u.mem_write(0x80000000, stock[addr-BASE:addr-BASE+20])
            for i in range(6):
                value = i // 2 if flag == 19 else 1 - i % 2
                u.mem_write(0x80001000 + slot, struct.pack('<I', value))
                for enabled in (False, True):
                    u.reg_write(reg.UC_ARM64_REG_W0 + flag, 1)
                    u.reg_write(reg.UC_ARM64_REG_W9, 0)
                    u.reg_write(reg.UC_ARM64_REG_W0 + delta, 4 if enabled else 0)
                    u.emu_start(0x80000004, 0x80000014, count=4)
                    self.assertEqual(u.reg_read(reg.UC_ARM64_REG_W9),
                                     value if enabled else 0)
