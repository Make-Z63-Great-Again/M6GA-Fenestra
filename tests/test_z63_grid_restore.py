"""Exercise the C2.01 grid service and relocated UI profile without a camera image."""
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
sys.path.insert(0, str(ROOT / 'host'))
import build_card_fenestra as build

FIXTURE = r'''
#include "grid.h"
#include "fenestra_memory.h"
void *fx_port_allocate(uint32_t bytes) { (void)bytes; return 0; } /* menu not ready */
void *fx_z63_current_page(void) { return 0; }
int master = 1;
int fx_z63_port_master_on(void) { return master; }
uint32_t unlock(uint32_t photo, uint32_t video, uint32_t enable) {
    FxServiceRequest q = {0};
    FxServiceReply a;
    GridUnlock u = {enable, photo, video, 0};
    q.bytes = sizeof u;
    memcpy(q.data, &u, sizeof u);
    return (uint32_t)fx_grid_call(0, GRID_SET_UNLOCK, &q, &a);
}
'''


class GridRestore(unittest.TestCase):
    def test_one_refresh_on_the_first_live_ui_poll(self):
        try:
            import unicorn as uc
            from unicorn import arm64_const as r
        except ImportError:
            self.skipTest('needs Unicorn')
        if not all(shutil.which(t) for t in ('clang', 'ld.lld', 'llvm-nm')):
            self.skipTest('needs LLVM AArch64 tools')
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp).resolve()
            fixture = out / 'fixture.c'
            fixture.write_text(FIXTURE, encoding='ascii')
            sources = [fixture, MS/'grid.c', MS/'core/grid.c', MS.parent/'ui_dispatch_profile.c', ROOT/'src/memory.c']
            objects = build.compile_pie_sources(out, 'grid', sources, includes=[MS, MS/'core', MS/'port_abi'])
            keep = ('fx_native_ui_dispatch_profile', 'fx_z63_grid_property', 'fx_grid_stop', 'fx_z63_grid_tick')
            _, pie, symbols = build.link_pie(out, 'grid', objects, 'unlock',
                                             flags=['--undefined=' + name for name in keep])

        cpu = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        base, stack, flags = 0x50000000, 0x500f0000, 0x500f1000
        cpu.mem_map(base, 0x100000)
        cpu.mem_map(0x403e0000, 0x180000)
        cpu.mem_map(0xa03000000, 0x1000000)
        cpu.reg_write(r.UC_ARM64_REG_CPACR_EL1, 0x300000)
        image = bytearray(pie['image'])
        for pos in pie['relocs']:
            struct.pack_into('<Q', image, pos, base + struct.unpack_from('<Q', image, pos)[0])
        cpu.mem_write(base, bytes(image))
        addr = {name: base + entry[0] for name, entry in symbols.items()}
        poll, = struct.unpack('<Q', cpu.mem_read(addr['fx_native_ui_dispatch_profile'] + 8, 8))
        routes = json.loads((ROOT/'targets/z63-c201-module-services.json').read_bytes())['routes']
        for row in routes:
            if row['symbol'].startswith('fx_z63_grid_'):
                cpu.mem_write(int(row['site'], 0), struct.pack('<I', 0x94000000))

        def normal_ram(vm, reg, cp, _):
            # Supply the memory attributes missing from Unicorn's identity mapping.
            if (cp.op0, cp.op1, cp.crn, cp.crm, cp.op2) != (3, 0, 7, 4, 0):
                return 0
            par = vm.cpr_read(3, 0, 7, 4, 0)
            if par & 1 or not 0xa03000000 <= par < 0xa04000000:
                return 0
            vm.reg_write(reg, par | (0xff << 56))
            return 1

        cpu.hook_add(uc.UC_HOOK_INSN, normal_ram, aux1=r.UC_ARM64_INS_MRS)

        def call(pc, *args):
            for i, value in enumerate(args):
                cpu.reg_write(r.UC_ARM64_REG_X0 + i, value)
            cpu.reg_write(r.UC_ARM64_REG_SP, stack)
            cpu.reg_write(r.UC_ARM64_REG_LR, stack)
            cpu.emu_start(pc, stack, count=50000)
            self.assertEqual(cpu.reg_read(r.UC_ARM64_REG_PC), stack)
            return cpu.reg_read(r.UC_ARM64_REG_X0)

        def stub(pc, fn):
            def run(vm, *_):
                vm.reg_write(r.UC_ARM64_REG_X0, fn(vm.reg_read(r.UC_ARM64_REG_X0)) or 0)
                vm.reg_write(r.UC_ARM64_REG_PC, vm.reg_read(r.UC_ARM64_REG_LR))
            cpu.hook_add(uc.UC_HOOK_CODE, run, begin=pc, end=pc)

        events = []
        cpu.mem_write(flags, struct.pack('<Q', 1))
        stub(0x403eddf0, lambda _: flags)
        stub(0x403edebc, lambda group: events.append(('wake', group, cpu.reg_read(r.UC_ARM64_REG_W1))))
        stub(0x403e9510, lambda arg: events.append(('poll', arg)) or 0x45)
        stub(0x403ffcd0, lambda key: stock[key])
        switch_mode = False

        def check_eligible(_):
            events.append('eligible')
            if switch_mode:
                cpu.mem_write(mode, bytes([1]))
            return eligible

        stub(0x40439370, check_eligible)
        stub(0x40438f94, lambda enable: events.append(('redraw', enable)))
        screen, pipe, mode = 0xa03f28edc, 0xa03d42100, 0xa0343bdb0
        cpu.mem_write(pipe, struct.pack('<I', 2))
        evf, lcd_grid, evf_grid = 0xa03395080, 0xa0306c5fc, 0xa0306f86c
        eligible = 1
        for old, finder in ((7, False), (0, True)):  # 16:9 or 3x3 drawn before restoring d16 4:3
            stock = {0x2001801: old, 0x2001869: 5}
            cpu.mem_write(evf, bytes([finder]))
            cpu.mem_write(lcd_grid, bytes([not finder]))
            cpu.mem_write(evf_grid, bytes([finder]))
            cpu.mem_write(screen, bytes([0]))
            self.assertEqual(call(addr['fx_z63_grid_property'], 0x2001801), old)
            events.clear()
            for _ in range(2):
                self.assertEqual(call(addr['unlock'], 5, 5, 1), 0)
                call(addr['fx_z63_grid_tick'])
            self.assertEqual(events, [('wake', flags, 0x200000)])
            self.assertEqual(call(poll, flags), 0x45)
            self.assertEqual(events[1:], [('poll', flags)])
            cpu.mem_write(screen, bytes([1]))
            self.assertEqual(call(poll, flags), 0x45)
            self.assertEqual(call(addr['fx_z63_grid_property'], 0x2001801), 5)
            self.assertEqual(call(addr['unlock'], 5, 5, 1), 0)
            call(poll, flags)
            self.assertEqual(events[2:], [('poll', flags), 'eligible', ('redraw', 1), ('poll', flags)])
            call(addr['fx_grid_stop'])

        cpu.mem_write(evf, bytes([0]))
        for case in ('stop', 'master_off', 'same_video_grid', 'hidden', 'ineligible'):
            with self.subTest(case=case):
                eligible = int(case != 'ineligible')
                cpu.mem_write(mode, bytes([case == 'same_video_grid']))
                cpu.mem_write(lcd_grid, bytes([case != 'hidden']))
                self.assertEqual(call(addr['unlock'], 5, 5, 1), 0)
                if case == 'stop':
                    call(addr['fx_grid_stop'])
                cpu.mem_write(addr['master'], bytes([case != 'master_off']))
                events.clear()
                call(poll, flags)
                cpu.mem_write(addr['master'], bytes([1]))
                cpu.mem_write(lcd_grid, bytes([1]))
                eligible = 1
                call(poll, flags)
                expected = ['eligible'] if case == 'ineligible' else []
                retry = ['eligible', ('redraw', 1)] if case in ('hidden', 'ineligible') else []
                call(poll, flags)
                call(addr['fx_grid_stop'])
                self.assertEqual(events, [('poll', flags), *expected, ('poll', flags), *retry, ('poll', flags)])

        photo, video = 0x2001801, 0x2001869
        stock = {photo: 7, video: 5}
        for saved_video in (5, 7):
            with self.subTest(saved_video=saved_video):
                # First visible view is g17. It must not consume d16's saved 4:3.
                events.clear()
                self.assertEqual(call(addr['unlock'], 5, saved_video, 1), 0)
                for movie in (1, 0, 1, 0):
                    cpu.mem_write(mode, bytes([movie]))
                    self.assertEqual(call(poll, flags), 0x45)
                    self.assertEqual(call(addr['fx_z63_grid_property'], photo), 7 if movie else 5)
                    self.assertEqual(call(addr['fx_z63_grid_property'], video), saved_video if movie else 5)
                call(addr['fx_grid_stop'])
                first = ['eligible', ('redraw', 1)] if saved_video != 5 else []
                self.assertEqual(events, [('wake', flags, 0x200000), ('poll', flags), *first,
                                          ('poll', flags), 'eligible', ('redraw', 1), ('poll', flags), ('poll', flags)])

        # The mode can change while the stock eligibility routine is running.
        self.assertEqual(call(addr['unlock'], 5, 7, 1), 0)
        events.clear()
        switch_mode = True
        call(poll, flags)
        switch_mode = False
        self.assertEqual(events, [('poll', flags), 'eligible'])
        call(poll, flags)
        cpu.mem_write(mode, bytes([0]))
        call(poll, flags)
        self.assertEqual(events[2:], [('poll', flags), 'eligible', ('redraw', 1)] * 2)
        call(addr['fx_grid_stop'])

        # Disable while hidden, then re-enable with a different saved selection.
        cpu.mem_write(lcd_grid, bytes([0]))
        self.assertEqual(call(addr['unlock'], 4, 7, 1), 0)
        self.assertEqual(call(addr['fx_z63_grid_property'], photo), 4)
        call(poll, flags)
        self.assertEqual(call(addr['unlock'], 255, 255, 0), 0)
        self.assertEqual(call(addr['fx_z63_grid_property'], photo), 7)
        events.clear()
        self.assertEqual(call(addr['unlock'], 5, 5, 1), 0)
        call(poll, flags)
        cpu.mem_write(evf, bytes([1]))
        cpu.mem_write(evf_grid, bytes([1]))
        call(poll, flags)
        self.assertEqual(call(addr['fx_z63_grid_property'], photo), 5)
        call(poll, flags)
        self.assertEqual(events, [('wake', flags, 0x200000), ('poll', flags), ('poll', flags),
                                  'eligible', ('redraw', 1), ('poll', flags)])
        call(addr['fx_grid_stop'])
        self.assertEqual(call(addr['fx_z63_grid_property'], photo), 7)
