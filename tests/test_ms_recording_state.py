"""Run the recorder gates and adjacent C2.01 instructions in host memory only.

The verified local image supplies the dispatch and completion branches. RTOS
calls and the body of each displaced call are boundaries, not device tests.
"""
import os
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
sys.path.insert(0, str(ROOT / 'host'))
import build_card_fenestra as build  # noqa: E402

try:
    from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
    from unicorn.arm64_const import UC_ARM64_REG_X0 as X0, UC_ARM64_REG_LR as LR
    from unicorn.arm64_const import UC_ARM64_REG_SP as SP, UC_ARM64_REG_PC as PC
except ImportError:
    Uc = None

PIE, STACK = 0x42000000, 0x50008000
IDLE, PREPARE, ACTIVE, FINISHING = range(4)


@unittest.skipUnless(Uc and os.getenv('FENESTRA_Z63_ORIGINAL'), 'needs Unicorn and local original')
class RecorderReplay(unittest.TestCase):
    @classmethod
    def extra_hooks(cls, out):
        return [], []

    @classmethod
    def setUpClass(cls):
        if not all(shutil.which(t) for t in ('clang', 'ld.lld', 'llvm-nm')):
            raise unittest.SkipTest('needs AArch64 LLVM tools')
        _, cls.image = build.load('z63-c201', Path(os.environ['FENESTRA_Z63_ORIGINAL']))
        routes = build._load_z63_module_service_routes(cls.image)
        cls.routes = [r for r in routes if r['symbol'].startswith('fx_z63_recording_')]
        with tempfile.TemporaryDirectory(dir=ROOT) as directory:
            out = Path(directory)
            objs = build.compile_pie_sources(out, 'rec', [MS / 'recording_state.c', MS / 'recording_state_gates.S'],
                                             defines=('FX_CARD_PORT_INPUTS=1',))
            extra, symbols = cls.extra_hooks(out)
            symbols.append('fx_z63_recording_snapshot')
            _, cls.pie, cls.symbols = build.link_pie(out, 'rec', objs + extra, 'fx_z63_recording_start_gate',
                                                     flags=['--undefined=' + name for name in symbols])

    def setUp(self):
        # The rate fixture also links the native menu registry and its .bss.
        extent = getattr(self, 'pie_extent', 0x10000)
        self.assertLessEqual(self.pie['total_mem_bytes'], extent - 4096)
        self.cpu = u = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        u.mem_map(PIE, extent)
        u.mem_write(PIE, self.pie['image'])
        for offset in self.pie['relocs']:  # service descriptors contain pointers to their handlers
            value, = struct.unpack_from('<Q', self.pie['image'], offset)
            self.assertLess(value, self.pie['total_mem_bytes'])
            u.mem_write(PIE + offset, struct.pack('<Q', PIE + value))
        u.mem_map(STACK - 0x8000, 0x10000)
        u.reg_write(SP, STACK)
        for page in (0xa0331b000, 0xa03325000, 0xa048bb000, 0xa048c2000, 0xa048c3000):
            u.mem_map(page, 0x1000)
        # Keep the recorder, writer and callback switch tables in memory only.
        for page, size in ((0x40755000, 0x10000), (0x40d0b000, 0x2000), (0x40d25000, 0x2000),
                           (0x441c2000, 0x2000), (0x40c00000, 0x1000), (0x40ca2000, 0x1000),
                           (0x40cab000, 0x1000), (0x40d32000, 0x1000)):
            u.mem_map(page, size)
            u.mem_write(page, self.image[page - build.BASE:page - build.BASE + size])
        self.targets = {}
        for row in self.routes:
            site = row['site']
            word, = struct.unpack_from('<I', self.image, site - build.BASE)
            self.assertTrue(row['link'] and word >> 26 == 0b100101)
            self.targets[site] = site + ((word & 0x1ffffff) - (word & 0x2000000)) * 4
            u.mem_write(site, build.branch(site, PIE + self.symbols[row['symbol']][0], True))
        self.assertEqual(len(self.targets), 8)

    def run_to(self, start, end, count=400):
        # A previous run may have translated through this run's stop address.
        self.cpu.ctl_flush_tb()
        self.cpu.emu_start(start, end, count=count)
        self.assertEqual(self.cpu.reg_read(PC), end)

    def snapshot(self):
        u = self.cpu
        saved = u.context_save()
        u.reg_write(LR, PIE + 0x2000)
        self.run_to(PIE + self.symbols['fx_z63_recording_snapshot'][0], PIE + 0x2000)
        value = u.reg_read(X0)
        u.context_restore(saved)
        return value & 0xffffffff, value >> 32

    def gate(self, site, args=(), during=None):
        u = self.cpu
        saved = [u.reg_read(X0 + i) for i in range(18, 29)]
        sp = u.reg_read(SP)
        self.run_to(site, self.targets[site])
        self.assertEqual(tuple(u.reg_read(X0 + i) for i in range(len(args))), args)
        if during:
            during()
        u.reg_write(X0, 0x12345678)  # deliberately unrelated to acceptance
        if u.reg_read(LR) != site + 4:  # a tail call already returns directly to stock
            self.run_to(u.reg_read(LR), site + 4)
        self.assertEqual(u.reg_read(X0), 0x12345678)
        self.assertEqual(u.reg_read(SP), sp)
        self.assertEqual(saved, [u.reg_read(X0 + i) for i in range(18, 29)])

    def begin(self):
        self.run_to(0x40756590, 0x407565ac)
        self.gate(0x407565ac, (2,))
        session, phase = self.snapshot()
        self.assertTrue(session and phase == PREPARE)
        return session

    def reply(self, dispatched, writers=1):
        self.cpu.reg_write(X0 + 25, 0xa048bb044)
        if dispatched:
            self.cpu.reg_write(X0 + 26, 0xa048c26ac)
            self.cpu.mem_write(0xa048c26ac, struct.pack('<I', writers))
            # Follow the actual mode switch, stopping at each encoder boundary.
            self.run_to(0x40757cf8, {1: 0x40757d34, 2: 0x40757d20, 3: 0x40757d2c}[writers])
            if writers == 3:
                self.run_to(0x40757d30, 0x40757d34)
        else:
            self.cpu.reg_write(X0 + 26, 0)  # not live on early rejection
        self.run_to(0x40757d70 if dispatched else 0x40756628, 0x40756640)
        self.gate(0x40756640, (7, 0, 0, 0))
        self.run_to(0x40756644, 0x4075665c)
        self.assertEqual(self.cpu.reg_read(X0 + 21), int(dispatched))

    def writer(self, prores, result=0, event=True, during=None):
        u = self.cpu
        callback, submit, wait, flags, fail, success, handle = (
            (0x40d26ab0, 0x40d255dc, 0x40d255fc, 0x64, 0x40d25628, 0x40d25654, 0xa03325bb4) if prores else
            (0x40d0cb40, 0x40d0b8cc, 0x40d0b8ec, 0x28, 0x40d0b918, 0x40d0b944, 0xa0331b7c4))
        u.mem_write(STACK + 0x100, struct.pack('<II', 23, result))
        u.reg_write(X0 + 1, STACK + 0x100)
        self.run_to(callback, 0x40d325a0)  # original callback stores handle and result
        group = u.reg_read(X0)
        self.assertEqual(u.reg_read(X0 + 1), 1 << 16)
        u.reg_write(X0 + 20, group & 0xffff)
        u.reg_write(X0, 0)
        self.run_to(submit, wait)
        u.mem_write(STACK + flags, struct.pack('<I', (1 << 16) if event else 0))
        self.gate(wait, (group, 1 << 16, STACK + flags), during)
        self.run_to(wait + 4, 0x40d325dc)  # clear event
        self.assertEqual(u.reg_read(X0 + 1), (1 << 16) if event else 0)
        self.run_to(u.reg_read(LR), fail if result else success)
        if not result:
            self.assertEqual(u.mem_read(handle, 2), b'\x17\x00')

    def stop(self, state=2, during=None):
        self.cpu.reg_write(X0 + 21, state)
        self.run_to(0x4075691c, 0x40756924)
        self.gate(0x40756924, (state, STACK + 0x4c), during)


class RecordingGates(RecorderReplay):
    def setUp(self):
        self.assertFalse(self.pie['relocs'])
        super().setUp()

    def test_writer_ack_and_final_stop(self):
        for prores in (False, True):
            session = self.begin()
            self.writer(prores)
            self.assertEqual(self.snapshot(), (session, PREPARE))
            self.reply(True, 2 if prores else 1)
            self.assertEqual(self.snapshot(), (session, ACTIVE))
            # A second start with the stock state already set skips both gates.
            self.cpu.reg_write(X0 + 27, 0xb044)
            self.run_to(0x40755d04, 0x4075665c)
            self.assertEqual(self.snapshot(), (session, ACTIVE))
            self.run_to(0x407566a0, 0x407566d4)
            self.gate(0x407566d8)
            self.assertEqual(self.snapshot(), (session, FINISHING))
            self.stop(during=lambda: self.assertEqual(self.snapshot(), (session, FINISHING)))
            self.assertEqual(self.snapshot(), (0, IDLE))

    def test_rejections_without_stop(self):
        self.begin()
        self.reply(False)
        self.assertEqual(self.snapshot(), (0, IDLE))
        self.run_to(0x4075666c, 0x40756698)
        self.assertEqual(self.cpu.reg_read(X0 + 1), 0x4000)
        self.cpu.reg_write(X0 + 19, 0x4000)
        self.cpu.reg_write(X0 + 27, 0xb044)
        self.run_to(0x40756aac, 0x40756b98)
        self.gate(0x40756b9c)
        self.assertEqual(self.snapshot(), (0, IDLE))
        for prores in (False, True):
            for result, event in ((7, True), (0, False)):
                with self.subTest(prores=prores, result=result, event=event):
                    session = self.begin()
                    self.writer(prores, result, event)
                    self.reply(True, 2 if prores else 1)
                    self.assertEqual(self.snapshot(), (session, PREPARE))
                    self.error_drain(prores, session)
                    self.assertEqual(self.snapshot(), (0, IDLE))

    def error_drain(self, prores, session):
        # Trace the codec error event through the stock callback and mailbox
        # switch, ending in the common drain before a final stop is requested.
        u = self.cpu
        saved = u.context_save()
        slot, callback, message = ((0xa048c3c20, 0x407582cc, 0x43060106) if prores else
                                   (0xa048c3bd0, 0x40758228, 0x43050109))
        u.mem_write(slot, struct.pack('<Q', callback))
        u.reg_write(X0, message)
        u.reg_write(X0 + 1, 3)
        self.run_to(0x4075f3a8 if prores else 0x4075e73c, 0x40c00298)
        self.assertEqual(u.reg_read(X0 + 1), 0x1000 if prores else 0x400)
        u.reg_write(X0 + 19, u.reg_read(X0 + 1))
        u.reg_write(X0 + 27, 0xb044)
        if prores:
            self.run_to(0x40756aac, 0x4075a950)
        else:
            self.run_to(0x40756aac, 0x40756ad8)
            self.run_to(0x40756adc, 0x4075a950)
        self.gate(0x4075a950, during=lambda: self.assertEqual(self.snapshot(), (session, FINISHING)))
        u.context_restore(saved)

    def test_dual_writer_needs_both_handles(self):
        for failed in (False, True):
            session = self.begin()
            self.writer(True, result=int(failed))
            self.writer(False)
            self.reply(True, 3)
            self.assertEqual(self.snapshot(), (session, PREPARE if failed else ACTIVE))
            self.gate(0x4075a950)
            self.assertEqual(self.snapshot(), (session, FINISHING))
            self.stop()
            self.assertEqual(self.snapshot(), (0, IDLE))

    def test_alternate_stop_does_not_own_a_writer(self):
        session = self.begin()
        self.writer(False)
        self.reply(True)
        self.stop(4)
        self.assertEqual(self.snapshot(), (session, ACTIVE))
        self.stop()
        self.assertEqual(self.snapshot(), (0, IDLE))

    def test_late_wait_and_stop(self):
        def next_take():
            saved = self.cpu.context_save()
            self.cpu.reg_write(SP, STACK + 0x2000)
            self.new = self.begin()
            self.cpu.context_restore(saved)
        old = self.begin()
        self.writer(False, during=next_take)
        self.assertNotEqual(old, self.new)
        self.reply(True)
        self.assertEqual(self.snapshot(), (self.new, PREPARE))
        self.stop(during=next_take)
        self.assertEqual(self.snapshot(), (self.new, PREPARE))
