"""Run the recorder gates and adjacent C2.01 instructions in host memory only.

The verified local image supplies the dispatch and completion branches.
The RTOS, device I/O and omitted calls remain boundaries. These are partial
instruction replays, not a device trace or proof of cross-task timing.
"""
import os
from pathlib import Path
import shutil
import subprocess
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


class CameraEvents(unittest.TestCase):
    def test_shared_readers_and_recorder(self):
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc:
            self.skipTest('needs host C compiler')
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'events.exe'
            subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DFX_Z63_SERVICE_COUNT=1',
                            '-DFX_Z63_SHUTDOWN_CLEANUP=1', '-Iinclude', '-Isrc/platform/common', '-I', MS,
                            'tests/z63_camera_events_fixture.c', MS / 'recording_state.c',
                            MS / 'core/power_status.c', 'src/memory.c', '-o', exe], cwd=ROOT, check=True)
            subprocess.run([exe], check=True, timeout=10)

    @unittest.skipUnless(Uc and all(shutil.which(t) for t in ('clang', 'ld.lld', 'llvm-nm')),
                         'needs Unicorn and AArch64 LLVM')
    def test_file_create_gate_preserves_stock_result_and_pre_wait_ticket(self):
        with tempfile.TemporaryDirectory(dir=ROOT) as tmp:
            out = Path(tmp)
            helper = out / 'probe.c'
            helper.write_text('''
#include <stdint.h>
uint32_t fx_z63_gyro_hook_armed, fx_z63_recording_word, fx_z63_event_users;
uint64_t seen[4];
uint32_t fxi_gyro_clip;
uint64_t fxi_gyro_lease;
void fx_z63_gyro_evr_mode_hook(void) {}
void fx_z63_gyro_packet_hook(void) {}
void fx_z63_gyro_result_hook(void) {}
void fx_z63_movie_created(uint64_t path, uint32_t ticket, uint64_t lease, uint32_t ordinary) {
    seen[0] = path; seen[1] = ticket; seen[2] = lease; seen[3] = ordinary;
}
''', encoding='ascii')
            objs = build.compile_pie_sources(out, 'file', [MS / 'gyro_gates.S', helper],
                                             defines=('FX_Z63_SERVICE_COUNT=1',))
            _, pie, symbols = build.link_pie(out, 'file', objs, 'fx_z63_gyro_create_gate',
                                             flags=['--undefined=fx_z63_gyro_movie_open_gate'])
        lease = 0xabcdef123456789
        # Kind, armed, event readers, ticket, flags, attributes, stock result, observe.
        cases = ((0, 0, 0, 17, 101, 102, 0, False),
                 (0, 0, 1, 0, 101, 102, 0, False),
                 (0, 1, 0, 0, 101, 102, 7, True),
                 (0, 0, 1, 17, 101, 102, 9, True),
                 (0, 1, 1, 17, 101, 102, 0x80000001, True),
                 (1, 0, 1, 17, 0x101, 0x20, 9, False),
                 (1, 1, 1, 0, 0x101, 0x20, 9, False),
                 (1, 1, 0, 17, 0, 0x20, 9, False),
                 (1, 1, 0, 17, 0x302, 0x20, 9, False),
                 (1, 1, 0, 17, 0x101, 0, 9, False),
                 (1, 1, 0, 17, 0x101, 0x20, 0, True),
                 (1, 1, 1, 18, 0x101, 0x20, 0x38, True),
                 (1, 1, 0, 17, 0x101, 0x20, 0x80000001, True))
        for ordinary, gyro, users, ticket, flags, attr, result, wrapped in cases:
            name = 'fx_z63_gyro_movie_open_gate' if ordinary else 'fx_z63_gyro_create_gate'
            start, size, _ = symbols[name]
            stock, = struct.unpack_from('<Q', pie['image'], start + size - 8)
            self.assertEqual(stock, 0x402e3674 if ordinary else 0x40905b4c)
            cpu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
            cpu.mem_map(PIE, 0x10000)
            cpu.mem_write(PIE, pie['image'])
            cpu.mem_map(STACK - 0x8000, 0x10000)
            cpu.mem_map(stock & ~4095, 4096)
            def put(symbol, word):
                cpu.mem_write(PIE + symbols[symbol][0], struct.pack('<I', word))
            put('fx_z63_gyro_hook_armed', gyro)
            put('fx_z63_event_users', users)
            put('fx_z63_recording_word', ticket)
            cpu.mem_write(PIE + symbols['fxi_gyro_lease'][0], struct.pack('<Q', lease))
            for i, arg in enumerate((100, flags, attr, 103)):
                cpu.reg_write(X0 + i, arg)
            cpu.reg_write(SP, STACK)
            cpu.reg_write(LR, STACK + 256)
            cpu.reg_write(X0 + 19, 0xabcdef)
            cpu.emu_start(PIE + start, stock, count=64)
            self.assertEqual(cpu.reg_read(PC), stock)
            self.assertEqual([cpu.reg_read(X0 + i) for i in range(4)],
                             [100, flags, attr, 103 if ordinary else 1])
            self.assertEqual(cpu.reg_read(LR) != STACK + 256, wrapped)
            put('fx_z63_recording_word', 33)  # The recorder advanced during the stock call.
            cpu.mem_write(PIE + symbols['fxi_gyro_lease'][0], struct.pack('<Q', lease + 1))
            for i in range(1, 18):
                cpu.reg_write(X0 + i, 0xdeadbeef)
            cpu.reg_write(X0, result)
            if wrapped:
                cpu.emu_start(cpu.reg_read(LR), STACK + 256, count=64)
                self.assertEqual(cpu.reg_read(PC), STACK + 256)
            seen = struct.unpack('<4Q', cpu.mem_read(PIE + symbols['seen'][0], 32))
            observed = (100, ticket, lease, ordinary) if wrapped and result < 1 << 31 else (0,) * 4
            self.assertEqual(seen, observed)
            self.assertEqual(cpu.reg_read(LR), STACK + 256)
            self.assertEqual((cpu.reg_read(SP), cpu.reg_read(X0 + 19), cpu.reg_read(X0)),
                             (STACK, 0xabcdef, result))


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

    def writer(self, prores, result=0, event=True, during=None, file_id=23):
        u = self.cpu
        callback, submit, wait, flags, fail, success, handle = (
            (0x40d26ab0, 0x40d255dc, 0x40d255fc, 0x64, 0x40d25628, 0x40d25654, 0xa03325bb4) if prores else
            (0x40d0cb40, 0x40d0b8cc, 0x40d0b8ec, 0x28, 0x40d0b918, 0x40d0b944, 0xa0331b7c4))
        u.mem_write(STACK + 0x100, struct.pack('<II', file_id, result))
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
            self.assertEqual(u.mem_read(handle, 2), struct.pack('<H', file_id))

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

    def stock_pages(self, *regions):
        for page, pages in regions:
            size = pages * 0x1000
            # The controller objects and opcode table live in initialized RAM.
            source = 0x451ed000 + (page - 0xa02800000) if page >= 0xa02800000 else page
            self.cpu.mem_map(page, size)
            self.cpu.mem_write(page, self.image[source - build.BASE:source - build.BASE + size])

    def test_body_and_remote_record_commands(self):
        self.stock_pages((0x40d3c000, 1), (0x40d43000, 3), (0x40d56000, 10), (0x40d60000, 1),
                         (0x40d63000, 2), (0x40f8d000, 2), (0x40fa1000, 1), (0x40fc2000, 1), (0x4185f000, 1),
                         (0x42b74000, 3), (0xa0282e000, 2), (0xa02b0c000, 2))
        u = self.cpu
        for page in (0xa03389000, 0xa03380000, 0xa03d85000):
            u.mem_map(page, 0x1000)
        controller = 0xa0282e8c8
        u.reg_write(X0 + 19, controller)
        self.run_to(0x40d5b778, 0x40d5b784)  # register switch callback
        self.run_to(0x40d5b858, 0x40d5b860)  # register remote callback
        u.reg_write(X0 + 21, controller)
        u.reg_write(X0 + 22, 4)
        self.run_to(0x40d5b9f0, 0x40d5ba20)  # select mode 4 from the stock table
        mode = u.reg_read(X0)
        u.reg_write(X0 + 1, controller)
        self.run_to(0x40d605fc, 0x40d60600)
        saved = u.context_save()
        # Begin after switch scanning / remote authorization. At the queue
        # boundary pass the original message into the mode dispatcher.
        for key, action, origin in ((10, 0, 1), (11, 0, 6), (None, 1, 2), (None, 2, 2)):
            with self.subTest(key=key, action=action):
                u.context_restore(saved)
                if key:
                    u.reg_write(X0 + 27, key)
                    u.reg_write(X0 + 24, 1)
                    u.reg_write(X0 + 21, STACK + 0x400)
                    self.run_to(0x40d43e14, 0x40d5f790)
                else:
                    entry, log = (0x40f8e3e8, 0x40f8d748) if action == 1 else (0x40f8e56c, 0x40f8d7bc)
                    self.run_to(entry, log)
                    self.run_to(log + 4, 0x40d5ec58)
                msg = u.reg_read(X0)
                self.assertEqual(struct.unpack('<I20xII', u.mem_read(msg + 0x20, 32)),
                                 (0x05000000, action, origin))
                u.reg_write(X0, controller)
                u.reg_write(X0 + 1, msg)
                self.run_to(0x40d5a6b0, 0x40d63b28)
                self.assertEqual((u.reg_read(X0), u.reg_read(X0 + 1)), (mode, msg + 0x38))
                self.run_to(0x40d63b28, 0x40d63b4c)
                ready = u.context_save()  # assume no mode veto
                for recording in ((0, 1) if key else (action - 1,)):
                    u.context_restore(ready)
                    u.mem_write(mode + 0x244, bytes([recording]))
                    self.run_to(0x40d63c04, 0x40d64374 if recording else 0x40d63c4c)
                    self.assertEqual(u.reg_read(X0 + 1), origin)
                    # Accepted mode path, omitting device queries and logging.
                    if recording:
                        self.run_to(0x40d64374, 0x40d643a4)
                        self.run_to(0x40d643a8, 0x40d643bc)
                        self.run_to(0x40d643c0, 0x40d56e44)
                        self.run_to(0x40d56e48, 0x40fa1684)
                    else:
                        self.run_to(0x40d63d68, 0x40d63d7c)
                        self.run_to(0x40d63d80, 0x40d56ddc)
                        self.run_to(0x40d56de0, 0x40fa150c)
                    self.assertEqual(u.mem_read(u.reg_read(X0), 4), struct.pack('<I', origin == 6))

    def posted_task(self, registration, bit, end):
        # Replay an RTOS handoff only if the receiver actually registered
        # for the posted bit on the same mailbox. No scheduler is modeled.
        u = self.cpu
        self.assertEqual(u.reg_read(PC), 0x40c00298)
        box, mask = u.reg_read(X0), u.reg_read(X0 + 1)
        saved = u.context_save()
        self.run_to(registration, 0x40c00204)
        self.assertEqual((box, mask, mask & u.reg_read(X0 + 2)), (u.reg_read(X0), bit, bit))
        task = u.reg_read(X0 + 1)
        u.context_restore(saved)
        u.reg_write(X0, mask)
        self.run_to(task, end)

    def phase_message(self, start, stage):
        # Pass the original callback packet across the queue boundary.
        u = self.cpu
        self.run_to(start, 0x40f5bf14)
        packet = u.reg_read(X0 + 1)
        self.assertEqual(struct.unpack('<Q12xI', u.mem_read(packet, 24)), (0x40f6cc9c, stage))
        u.reg_write(X0, packet)

    def test_recorder_cannot_dispatch_around_prepare(self):
        # Check the preflight branches skipped by the replay. Intraprocedural
        # only: calls return, and both indexed branches have nine byte entries.
        from capstone import Cs, CS_ARCH_ARM64, CS_MODE_ARM
        start, end = 0x40755a54, 0x40757d9c
        code = self.image[start - build.BASE:end - build.BASE]
        decoder = Cs(CS_ARCH_ARM64, CS_MODE_ARM)
        edges = {}
        for pc, _, op, args in decoder.disasm_lite(code, start):
            edges[pc] = [] if op in ('ret', 'b', 'br') else [pc + 4]
            if op == 'br':
                table = {0x407560cc: 0x441c2c18, 0x40756200: 0x441c2c21}[pc] - build.BASE
                edges[pc] = [pc + 4 + 4 * n for n in self.image[table:table + 9]]
            if op in ('b', 'cbz', 'cbnz', 'tbz', 'tbnz') or op.startswith('b.'):
                edges[pc].append(int(args.rsplit('#', 1)[1], 0))

        def reachable(blocked=None):
            seen, work = set(), [start]
            while work:
                pc = work.pop()
                if pc != blocked and pc not in seen:
                    seen.add(pc)
                    work.extend(edges[pc])
            return seen

        calls = {0x40757d20, 0x40757d2c, 0x40757d34}  # ProRes, dual, H.26x
        self.assertTrue(calls <= reachable())
        self.assertTrue(calls.isdisjoint(reachable(0x407565ac)))

    def test_prepare_before_encoder_requests(self):
        self.stock_pages((0x40f6c000, 2), (0x40d06000, 5), (0x40d1f000, 6),
                         (0x4163b000, 1), (0x402fd000, 3), (0x42b71000, 2),
                         (0x40f58000, 2), (0x40f5b000, 1), (0xa02b0d000, 1))
        u = self.cpu
        for page in (0xa03317000, 0xa03318000, 0xa03319000, 0xa03323000, 0xa03324000, 0xa02fcd000,
                     0xa03d80000, 0xa03d81000):
            u.mem_map(page, 0x1000)
        for prores in (False, True):
            with self.subTest(prores=prores):
                u.reg_write(SP, STACK)
                self.phase_message(0x40f59814, 2)
                self.run_to(0x40f6cc9c, 0x40f6cddc)
                self.run_to(0x40f6cde0, 0x40f6cffc)
                # After successful resource acquisition and parameter setup.
                self.run_to(0x40f6d378, 0x40c00298)
                self.posted_task(0x40755a20, 8, 0x40755d34)
                self.assertEqual(self.snapshot(), (0, IDLE))
                # Assume recorder preflight accepts. Skip property reads,
                # notifications and device-specific parameter construction.
                session = self.begin()
                u.reg_write(X0 + 26, 0xa048c26ac)
                u.mem_write(0xa048c26ac, struct.pack('<I', 2 if prores else 1))
                self.run_to(0x40757cf8, 0x407600c4 if prores else 0x4075edd4)
                self.run_to(0x407602a8 if prores else 0x4075efcc, 0x40d20968 if prores else 0x40d07314)
                self.run_to(0x40d2099c if prores else 0x40d073b4, 0x40c00298)
                self.posted_task(0x40d1ff14 if prores else 0x40d0652c, 1,
                                 0x40d1ffc0 if prores else 0x40d065e8)
                # Fixture format fields at the input to the two stock copies.
                if prores:
                    u.mem_write(0xa03323cf0 + 0x60, struct.pack('<6I', 4, 6, 0, 0, 1, 1))
                else:
                    u.mem_write(0xa03317eb0 + 0xb0, struct.pack('<4I', 2, 6, 0, 2))
                # Accepted codec path posts writer and encoder independently.
                self.run_to(0x40d2055c if prores else 0x40d0684c, 0x40c00298)
                writer = u.context_save()
                self.posted_task(0x40d250c4 if prores else 0x40d0b40c, 1,
                                 0x40d251d0 if prores else 0x40d0b51c)
                u.context_restore(writer)
                self.run_to(u.reg_read(LR), 0x40c00298)
                self.posted_task(0x40d2265c if prores else 0x40d08e80, 1,
                                 0x40d227b4 if prores else 0x40d08fa4)
                # Stop where the separate rate replay takes over. Assume
                # successful format validation and omit driver setup.
                if prores:
                    self.run_to(0x40d227cc, 0x40d22860)
                    self.assertEqual(struct.unpack('<II', u.mem_read(0xa03324d70, 8)), (1, 1))
                else:
                    self.run_to(0x40d08fb8, 0x40d08ff8)
                    self.run_to(0x40d08ffc, 0x40d09144)
                    self.run_to(0x40d0a0a8, 0x40c00298)
                    self.posted_task(0x402fd44c, 1, 0x402fd584)
                    self.assertEqual(struct.unpack('<4I', u.mem_read(0xa02fcd270, 16)), (1, 1, 2, 6))
                self.assertEqual(self.snapshot(), (session, PREPARE))
                u.reg_write(SP, STACK)
                self.stop()

    def pending_wait(self, mask):
        # Follow the sender past the post to its wait, then run the receiver
        # with the original post registers and a separate stack frame.
        u = self.cpu
        sent = u.context_save()
        self.run_to(u.reg_read(LR), 0x40d32618)
        self.assertEqual(u.reg_read(X0 + 1), mask)
        waiting = u.context_save()
        u.context_restore(sent)
        return waiting

    def check_signal(self, waiting):
        u = self.cpu
        self.assertEqual(u.reg_read(PC), 0x40d325a0)
        signal = u.reg_read(X0), u.reg_read(X0 + 1)
        u.context_restore(waiting)
        self.assertEqual(signal, (u.reg_read(X0), u.reg_read(X0 + 1)))

    def test_final_stop_waits_for_mov(self):
        self.stock_pages((0x40f6c000, 3), (0x40d06000, 2), (0x40d1a000, 7),
                         (0x40353000, 5), (0x40cf0000, 6), (0x40ce5000, 1), (0x42b71000, 2),
                         (0x40f61000, 1), (0x40f58000, 1), (0x40f5b000, 1), (0x4163b000, 1), (0xa02b0d000, 1))
        u = self.cpu
        for page in (0xa03317000, 0xa03318000, 0xa03323000, 0xa032e1000, 0xa032e2000,
                     0xa02822000, 0xa03d80000, 0xa03d81000, 0xa03d84000):
            u.mem_map(page, 0x1000)
        for prores, early in ((False, False), (True, False), (False, True), (True, True)):
            with self.subTest(prores=prores, early=early):
                u.reg_write(SP, STACK)
                session = self.begin()
                self.writer(prores, file_id=0)
                self.reply(True, 2 if prores else 1)
                self.assertEqual(self.snapshot(), (session, ACTIVE))
                # Initialized codec, open writer, one live primary MOV.
                files, obj = STACK + 0x2000, STACK + 0x1000
                u.mem_write(0xa033239a0 if prores else 0xa032e20b0, struct.pack('<Q', files))
                u.mem_write(0xa033230f8 if prores else 0xa032e12d8, struct.pack('<I', 1))
                slot = files + (0x3d8 if prores else 0x490)
                u.mem_write(slot, struct.pack('<II40xQ', 1, 1, obj))
                u.mem_write(0xa048c3c58 if prores else 0xa048c3c08, bytes([1, 0]))
                u.mem_write(0xa03323ce8 if prores else 0xa03317ea8, struct.pack('<II', 3, 0))
                u.mem_write(0xa03325a78 if prores else 0xa0331b640, struct.pack('<II', 2, 0))
                u.mem_write(0xa03325bb6 if prores else 0xa0331b7d8, bytes(1))
                u.mem_write(0xa02822fd0 if prores else 0xa02822ef0, struct.pack('<I', 1))
                self.run_to(0x40d26848 if prores else 0x40d0c8e0, 0x40d2685c if prores else 0x40d0c8f4)
                # Controller source codes are independent of switch origins.
                # Pair immediate drain with fallback close and deferred drain
                # with early close as fixtures, not a causal relationship.
                u.mem_write(0xa03d8111a, bytes(1))
                u.reg_write(X0 + 2, int(early))
                u.mem_write(0xa03d849c4, struct.pack('<I', int(early)))
                self.phase_message(0x40f61350, 4)
                if early:
                    self.run_to(0x40f6cc9c, 0x40f6d414)  # deferred drain
                    self.assertEqual(self.snapshot(), (session, ACTIVE))
                    self.assertEqual(u.mem_read(0xa03d8111a, 1), bytes([1]))
                    self.run_to(0x40f58108, 0x40c00298)
                else:
                    self.run_to(0x40f6cc9c, 0x40c00298)
                self.posted_task(0x40755a20, 0x10, 0x407566d4)
                self.gate(0x407566d8)
                self.run_to(0x407566dc, 0x40756724)
                self.run_to(0x40756728, 0x40756734)
                self.assertEqual(self.snapshot(), (session, FINISHING))
                if early:
                    self.early_close(prores, session)
                u.reg_write(X0 + 19, 0xa03d81148)
                self.phase_message(0x40f6e5dc if early else 0x40f6e39c, 7)
                self.run_to(0x40f6cc9c, 0x40c00298)
                self.posted_task(0x40755a20, 0x40, 0x40756918)
                self.run_to(0x4075691c, 0x4075a55c)  # enter actual displaced stop
                self.run_to(0x4075a5bc, 0x40c00298)
                recorder = self.pending_wait(0x10)
                self.posted_task(0x40d1ff14 if prores else 0x40d0652c, 0x10,
                                 0x40d2031c if prores else 0x40d06b20)
                self.run_to(0x40d20348 if prores else 0x40d06b4c, 0x40c00298)
                codec = self.pending_wait(8)
                self.posted_task(0x40d250c4 if prores else 0x40d0b40c, 8,
                                 0x40d25904 if prores else 0x40d0bc8c)
                if early:
                    # Already closed: the final writer request skips the file task.
                    self.run_to(0x40d25908 if prores else 0x40d0bc90, 0x40d25994 if prores else 0x40d0bd3c)
                else:
                    self.close_writer(prores, session, 0x40d25908 if prores else 0x40d0bc90)
                    self.run_to(0x40d2597c if prores else 0x40d0bd28, 0x40d25994 if prores else 0x40d0bd3c)
                self.run_to(0x40d259c4 if prores else 0x40d0bd6c, 0x40d325a0)
                self.check_signal(codec)
                self.run_to(0x40d26e08 if prores else 0x40d0cec8, 0x40d20370 if prores else 0x40d06bb4)
                self.run_to(0x40d20390 if prores else 0x40d06bcc, 0x40ca2f44)
                # The fallback close sets a status flag even after the file
                # callback. Finishing a session does not certify a good clip.
                self.assertEqual(u.reg_read(X0 + 2), int(not early))
                u.reg_write(X0, u.reg_read(X0 + 1))
                u.reg_write(X0 + 1, u.reg_read(X0 + 2))
                self.run_to(0x4075f3a8 if prores else 0x4075e73c, 0x40d325a0)
                self.check_signal(recorder)
                self.assertEqual(self.snapshot(), (session, FINISHING))
                # Omit event clear, buffer cleanup and hardware teardown.
                if prores:
                    self.run_to(0x407604f8, 0x40760538)
                self.run_to(0x407605bc if prores else 0x4075f220, 0x4075a778)
                self.assertEqual(u.reg_read(X0 + 23), int(not early))
                self.run_to(0x4075a92c, 0x40756928)
                self.assertEqual(self.snapshot(), (0, IDLE))
                self.run_to(0x4075693c, 0x40756954)

    def early_close(self, prores, session):
        u = self.cpu
        saved = u.context_save()
        u.reg_write(X0, STACK + 0x400)
        self.run_to(0x40760464 if prores else 0x4075f18c, 0x40c00298)
        self.posted_task(0x40d1ff14 if prores else 0x40d0652c, 8, 0x40d202a4 if prores else 0x40d06a90)
        self.run_to(0x40d202a8 if prores else 0x40d06a94, 0x40c00298)
        codec = self.pending_wait(4)
        self.posted_task(0x40d250c4 if prores else 0x40d0b40c, 4, 0x40d257b8 if prores else 0x40d0bb04)
        self.close_writer(prores, session, 0x40d257bc if prores else 0x40d0bb08)
        self.run_to(0x40d25848 if prores else 0x40d0bb88, 0x40d258b8 if prores else 0x40d0bc40)
        self.run_to(0x40d258bc if prores else 0x40d0bc44, 0x40d325a0)
        self.check_signal(codec)
        u.context_restore(saved)

    def close_writer(self, prores, session, start):
        self.run_to(start, 0x40d1cfd8 if prores else 0x40355dac)
        self.assertEqual(self.cpu.reg_read(X0), 0)  # primary file slot
        entry = self.file_lock(0x40d1cfd8 if prores else 0x40355dac)
        self.run_to(self.file_lock(entry), 0x40c00298)
        writer = self.pending_wait(0x80000)
        self.file_completion(prores, session)
        self.check_signal(writer)
        u = self.cpu
        u.mem_write(u.reg_read(X0 + 2), struct.pack('<I', u.reg_read(X0 + 1)))
        self.run_to(u.reg_read(LR), 0x40d325dc)
        self.assertEqual(u.reg_read(X0 + 1), 0x80000)

    def file_lock(self, start):
        # Assume the RTOS mutex is acquired, run the protected stock code.
        self.run_to(start, 0x40d32f74)
        self.cpu.reg_write(X0, 1)
        self.run_to(self.cpu.reg_read(LR), 0x40d32f60)
        return self.cpu.reg_read(LR)

    def file_completion(self, prores, session):
        u = self.cpu
        self.posted_task(0x40d1b238 if prores else 0x4035356c, 0x20,
                         0x40d1d1b4 if prores else 0x40355f8c)
        entry = self.file_lock(u.reg_read(PC))
        self.run_to(entry, 0x40cf57e8)
        # Successful container path. Inspect the tag at the copy boundary,
        # without performing any file I/O or claiming durable completion.
        obj = STACK + 0x1000
        u.mem_write(obj + 0x558, bytes([1, 1]))
        self.assertEqual(u.reg_read(X0), obj)
        u.reg_write(X0, 0)
        self.run_to(0x40d1d3a0 if prores else 0x4035617c, 0x40cf07c4)
        self.assertEqual(u.reg_read(X0), obj)
        u.reg_write(X0, 0)
        container = u.context_save()
        self.run_to(0x40cf0854, 0x40cf3184)
        self.run_to(0x40cf3188, 0x40ce5d5c)
        self.assertEqual(u.mem_read(u.reg_read(X0 + 1), 4), b'moov')
        self.assertEqual(self.snapshot(), (session, FINISHING))
        u.context_restore(container)
        self.run_to(0x40cf0860, 0x40cf0878)
        self.run_to(0x40cf087c, 0x40d1d404 if prores else 0x403561dc)
        # Assume device close succeeds. Return through the file task to the
        # registered writer callback with the actual slot and completion code.
        entry = self.file_lock(0x40d1d420 if prores else 0x40356218)
        self.run_to(entry, 0x40d1bfcc if prores else 0x403547ac)
        self.run_to(0x40d1bfd0 if prores else 0x403547b0, 0x40d325a0)
        self.assertEqual(u.mem_read(0xa033230f8 if prores else 0xa032e12d8, 4), bytes(4))
