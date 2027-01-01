"""C2.01 SDR menu replay with the external Alpha 5 joint fixtures (no QEMU)."""
import json
import os
from pathlib import Path
import runpy
import subprocess
import sys


def check_text(elf, binary):
    sections = subprocess.check_output(['llvm-readelf', '-S', str(elf)], text=True)
    fields = next(line.split('PROGBITS')[1].split() for line in sections.splitlines() if '] .text ' in line)
    addr, off, size = (int(v, 16) for v in fields[:3])
    assert size and len(binary) >= addr + size
    assert elf.read_bytes()[off:off + size] == binary[addr:addr + size], elf


def install(joint):
    core = Path(os.environ['JOINT_CORE']).resolve(strict=True)
    for name, path in [('JOINT_SDK', joint.ROOT), ('JOINT_WLM', joint.WLM), ('JOINT_PORT', joint.BUILD),
                       ('JOINT_CORE', core)]:
        assert path.resolve(strict=True) == Path(os.environ[name]).resolve(strict=True)
        print(name, path)
    port = json.loads((joint.BUILD / 'build.json').read_text())
    frozen = json.loads((core / 'core.json').read_text())
    assert frozen['abi'] == port['port_abi'] == 3 and port['port_version'] == 'v0.4.0-alpha.5'
    assert all(frozen[k] == port[k] for k in ('core_sha256', 'core_abi_sha256'))
    code = (core / 'main.bin').read_bytes()
    check_text(core / 'main.elf', code)
    check_text(joint.BUILD / 'port.elf', (joint.BUILD / port['port_file']).read_bytes())
    symbols = subprocess.check_output(['llvm-nm', '--defined-only', str(core / 'main.elf')], text=True)
    base = 0xa13000000
    imports = {p[2]: base + int(p[0], 16) for p in map(str.split, symbols.splitlines())
               if len(p) == 3 and p[2] in ('fx_native_menu_link', 'fx_native_menu_build')}
    assert len(imports) == 2
    from joint import S, BUF, PAGE, QUALITY, TONE, arm, uc, pack, q

    class Native(joint.Replay):
        def start(self):
            self.frozen = {}
            super().start()
            self.vm.mem_map(base, frozen['total_mem_bytes'])
            self.vm.mem_write(base, code)
            self.frozen = {self.sy[k]: v for k, v in imports.items()}
            self.alt = 1
            self.focus = None
            self.marks = {}
            # Keep the installed setter route. Stub only the leaf, UI state and drawing.
            self.hooks[0x410df3d0] = 'set'
            for pc in (0x410df3d0, 0x403a2f14, 0x403bf168, 0x403c153c, 0x403c0ffc, 0x40625844):
                self.vm.hook_add(uc.UC_HOOK_CODE, self.external, begin=pc, end=pc)

        def external(self, u, pc, size, data):
            if pc == 0x403ffcd4:
                return
            if pc in self.frozen:
                u.reg_write(arm.UC_ARM64_REG_PC, self.frozen[pc])
                return
            if pc == 0x403a2f14:
                self.put(self.reg(0) + 3, self.alt, 1)  # stock 0x403c2d14 checks UI state
            elif pc == 0x403c0ffc:
                self.marks[self.reg(1)] = self.reg(2)
                if self.reg(2):
                    self.focus = self.reg(1)
            elif pc not in (0x403bf168, 0x403c153c, 0x40625844):
                return super().external(u, pc, size, data)
            u.reg_write(arm.UC_ARM64_REG_X0, 0)
            u.reg_write(arm.UC_ARM64_REG_PC, u.reg_read(arm.UC_ARM64_REG_LR))

        def ui(self):
            super().ui()
            # The fixture supplies the root shell. Core copies a real descriptor/header.
            self.put(PAGE + 0x2000, 0x70000002)
            self.put(PAGE + 0x2000 + 80, 0xa028d8600, 8)
            self.put(S + 0x48, 1)  # menu_attached in this Alpha 5 Port

        def text(self, tid, language=0):
            buf = BUF + 0x2820
            assert self.call('fx_z63_lookup_text_lang', S, language, tid, buf, buf + 8) == 1
            return bytes(self.vm.mem_read(self.get(buf, 8), self.get(buf + 8))).decode('utf-16le')

        def label(self, key='sdr'):
            label = super().label(key)
            if key == 'sdr' and self.slots()['phototls.sdr'][4] and 'fx_z63_photo_sdr_bind' in self.sy:
                assert self.text(0xd1d) == label
            return label

        def menu(self, pid):
            page = self.call('fx_port_menu_page', 2, pid)
            assert page and self.get(page) == (pid << 16 | 2)
            self.current = page
            d = self.get(page + 80, 8)
            rows, handlers = self.get(d + 16, 8), self.get(d + 24, 8)
            return [(self.get(rows + 44*i), self.get(rows + 44*i + 24), self.get(handlers + 8*i, 8))
                    for i in range(self.get(d + 32, 2))]

        def tone(self):
            rows = self.menu(45)
            assert [r[1] for r in rows] == [0x2e18, 0x2e19] and rows[1] == (0x715, 0x2e19, 0x43f0b880)
            assert self.get(self.current + 40, 8) == 0xa028f36f0
            desc = self.get(self.current + 80, 8)
            assert self.vm.mem_read(desc + 64, 16) == self.vm.mem_read(0xa028d8640, 16)
            self.call(self.get(0xa028f36f0, 8), self.current)
            assert self.focus == 0x2e18 + self.settings[TONE]
            assert self.get(self.current + 50, 2) == self.settings[TONE]
            return rows

        def chain(self, ptr):
            events = {}
            for i in range(18):
                ev, cb, cond, nxt = q('4Q', self.vm.mem_read(ptr + 32*i, 32))
                events[ev] = (cb, cond, nxt)
                if ev == 0x3f2:
                    return events
            raise AssertionError('missing terminator')

        def fire(self, rows, index, ev):
            self.put(self.current + 50, index, 2)
            self.put(self.current + 88, 0, 2)
            ctx = BUF + 0x2900
            self.vm.mem_write(ctx, pack('QQ', self.current, ev))
            cb, cond, nxt = self.chain(rows[index][2])[ev]
            if cond and not (self.call(cond, ctx) & 1):
                return None
            if cb:
                self.call(cb, ctx)
            return nxt

        def open_sdr(self, ev=0x2b3):
            before = self.slots()['phototls.sdr'], self.settings[TONE], self.armval()
            rows = self.tone()
            assert self.text(rows[0][0]) == self.label()
            desc = self.get(self.current + 80, 8)
            assert self.get(self.get(desc + 16, 8) + 16) & 0x40
            nxt = self.fire(rows, 0, ev)
            assert nxt == 0x700d, nxt
            child = self.menu(nxt)
            header = self.get(self.get(self.current + 80, 8) + 8, 8)
            title = self.get(header + 68)
            assert self.text(title) == self.text(title, 9) == 'SDR 格式'
            count = self.get(self.slot(before[0][0]) + 36)  # FxZ63Menu2Slot.option_count
            assert count in (2, 3)
            expected = [('JPEG', 0x7f73), ('HEIF', 0x7f74), ('HEIF 超精细', 0x7f75)]
            assert [(self.text(t), i) for t, i, _ in child] == expected[:count]
            if count == 3:
                assert self.text(child[2][0], 9) == 'HEIF 超高畫質'
            callbacks = self.get(self.current + 40, 8)
            assert self.get(callbacks + 16, 8) == 0x403c32c8
            assert self.call(self.get(callbacks, 8), self.current) == 1
            heif = self.slots()['phototls.sdr'][3]
            assert self.get(self.current + 50, 2) == heif
            assert self.focus == 0x7f73 + heif
            assert all(self.marks[0x7f73 + i] == (i == heif) for i in range(count))
            assert before == (self.slots()['phototls.sdr'], self.settings[TONE], self.armval())
            return child

        def choose(self, value, ev=0x2b8):
            child = self.open_sdr()
            assert self.fire(child, value, ev) == 45
            sl = self.slots()['phototls.sdr']
            assert sl[3] == value and sl[6] == 1 and not self.armval()
            assert self.text(self.tone()[0][0]) == (
                'SDR: JPEG', 'SDR: HEIF (应用中)', 'SDR: HEIF 超精细 (应用中)')[value]
            # Reopening before even one worker tick must keep the absolute pick.
            child = self.open_sdr()
            assert self.fire(child, value, 0x2ab) == 45
            assert not self.armval() and self.slots()['phototls.sdr'][6] == 1
            self.current = 0

        def click(self, key):
            if key != 'sdr':
                return super().click(key)
            self.choose(int(not self.slots()['phototls.sdr'][3]))

        def stale(self, mode):
            # The external stale case expects the removed third row on restoration.
            self.boot_plugin(120)
            self.click('sdr')
            self.step(20)
            if mode == 'gate':
                self.click('gate')
            else:
                self.settings[QUALITY] = 1
            self.step(112)
            assert not self.slots()['phototls.sdr'][4] and not self.slots()['phototls.sdr'][6]
            assert self.tone()[0][2] == 0x43f0b660
            if mode == 'gate':
                self.click('gate')
            else:
                self.settings[QUALITY] = 3
            mark = len(self.trace)
            for _ in range(320):
                self.step(1)
                assert not self.armval()
            assert not any(m[2] == 'camera.photo.tools' and m[4] == 2 for m in self.trace[mark:])
            self.capture(0, 50)
            self.on()
            self.capture(1, 51)
            self.sync()

    joint.Replay = Native


def check_menu(joint, case):
    r = joint.Replay()
    if case == 'mixed':
        # An incompatible WLM can omit the selector entirely.
        r.start()
        r.ui()
        r.step(45)
        r.click('gate')
        r.step(100)
    else:
        r.boot_plugin()
    rows = r.menu(45)
    stock = r.chain(0x43f0b660)
    assert len(stock) == 17 and stock[0x2b3] == stock[0x2b8] == stock[0x2db] == (0x406259e8, 0, 0x713)
    assert stock[0x2cc] == (0x403c2c5c, 0x403c2d14, 0x712)
    assert not r.call('fx_port_menu_page', 2, 0x700d)
    print('Tone rows', [hex(i) for _, i, _ in rows])
    if case in ('before', 'mixed'):
        assert rows[0][2] == 0x43f0b660 and rows[1][2] == 0x43f0b880
        assert r.fire(rows, 0, 0x2b3) == 0x713 and r.fire(rows, 0, 0x2cc) == 0x712
        assert len(rows) == (3 if case == 'before' else 2)
        slot = r.slots().get('phototls.sdr')
        assert bool(slot and slot[4]) == (case == 'before')
        # Older fixture modules expose the separate RAW crop switch.
        raw = r.slots().get('phototls.raw')
        assert (raw is None or raw[4]) and not (slot and slot[6])
        r.step(100)
        r.capture(0, 90)
        return
    live = r.chain(rows[0][2])
    # Stock split-action row: the right pair enters a child, the confirmation pair returns.
    split = r.chain(0x43e69c98)
    assert [split[e][2] for e in (0x2b3, 0x2cc, 0x2b8, 0x2db)] == [0x2d6, 0x2d6, 0x713, 0x713]
    assert split[0x2cc][1] == stock[0x2cc][1]
    assert live.keys() == stock.keys()
    assert {ev for ev in live if live[ev] != stock[ev]} == {0x2b3, 0x2cc}
    assert r.chain(rows[1][2])[0x2b8] == (0x406259f8, 0, 0x713)
    r.alt = 0
    assert r.fire(rows, 0, 0x2cc) is None
    r.alt = 1
    child = r.open_sdr(0x2cc)
    assert r.fire(child, 1, 0x2ab) == 45 and not r.slots()['phototls.sdr'][6]
    r.on()
    r.capture(1, 91)
    if len(child) == 3:
        r.choose(2)
        r.step(130)
        assert r.armval() and r.label() == 'SDR: HEIF 超精细'
        arm = r.armval()
        assert r.fire(r.open_sdr(), 2, 0x2b8) == 45
        assert r.armval() == arm and not r.slots()['phototls.sdr'][6]
        r.choose(1)
        r.choose(2)
        r.choose(1)
        r.step(130)
        assert r.armval() and r.label() == 'SDR: HEIF'
    arm = r.armval()
    assert r.fire(r.open_sdr(), 1, 0x2b8) == 45
    assert arm and r.armval() == arm and not r.slots()['phototls.sdr'][6]
    assert r.fire(r.open_sdr(), 0, 0x2b2) == 45 and r.armval()
    r.choose(0, 0x2db)
    r.capture(0, 92)
    r.step(120)
    r.stock_sdr()
    r.choose(1)
    r.choose(1)  # absolute target, never a toggle
    r.step(110)
    assert r.armval()
    assert r.fire(r.tone(), 1, 0x2b8) == 0x713
    assert r.settings[joint.TONE] == 1 and not r.armval()
    r.capture(1, 93)
    r.step(120)
    assert r.fire(r.tone(), 0, 0x2db) == 0x713
    r.stock_sdr()
    child = r.open_sdr()
    old = r.current
    choice = r.slot(r.slots()['phototls.sdr'][0])
    for off, size in [(8, 4), (12, 4), (16, 8), (44, 4), (48, 4)]:
        saved = r.get(choice + off, size)
        r.put(choice + off, saved + 1 if off < 44 else 0, size)
        assert r.fire(child, 1, 0x2b8) is None
        r.put(choice + off, saved, size)
    r.put(old + 50, 0, 2)
    assert not r.call(r.chain(child[1][2])[0x2b8][1], old)  # callback for the other row
    r.tone()
    assert r.fire(child, 1, 0x2b8) is None
    r.current = old
    r.settings[joint.QUALITY] = 1
    r.step(100)
    r.settings[joint.QUALITY] = 3
    r.step(110)
    assert r.fire(child, 1, 0x2b8) is None and not r.slots()['phototls.sdr'][6]
    child = r.open_sdr()
    for value in (0, 1):
        assert r.call('fx_z63_gate_set_feature', joint.S, 21, value) == 0
    assert r.fire(child, 1, 0x2b8) is None
    r.step(120)
    r.stock_sdr()
    r.on()
    child = r.open_sdr()
    r.put(r.fs + 0x39d8, 1)
    assert r.fire(child, 0, 0x2b8) is None and not r.armval()
    r.put(r.fs + 0x39d8, 0)
    r.step(150)
    r.stock_sdr()
    r.capture(0, 94)
    # Corrupt only the guest copy of the alternate-right condition. Even a live
    # WLM slot must not add a third row when the stock binding is unrecognized.
    cond = 0x43f0b660 + 9*32 + 16
    assert r.get(cond, 8) == 0x403c2d14
    r.put(cond, 0, 8)
    assert not r.call('init_photo_menu')
    assert r.tone()[0][2] == 0x43f0b660 and not r.call('fx_port_menu_page', 2, 0x700d)
    r.step(120)
    assert not r.slots()['phototls.sdr'][4] and not r.armval()


def main():
    if not __debug__ or len(sys.argv) not in (2, 3):
        raise SystemExit('python -B tests/replay_photo_sdr_native.py <fixtures> [native|joint|busy|sweep|before|mixed]')
    fixtures = Path(sys.argv[1]).resolve(strict=True)
    case = sys.argv[2] if len(sys.argv) == 3 else 'native'
    sys.path.insert(0, str(fixtures))
    import joint
    install(joint)
    sys.argv = [str(fixtures / 'joint.py')]
    if case == 'joint':
        return joint.main()
    if case in ('busy', 'sweep'):
        runpy.run_path(str(fixtures / (case + '.py')), run_name='__main__')
    elif case in ('native', 'before', 'mixed'):
        check_menu(joint, case)
    else:
        raise ValueError(case)
    print('PASS', case)


if __name__ == '__main__':
    sys.exit(main())
