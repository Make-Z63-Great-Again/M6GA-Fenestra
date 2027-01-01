"""Optional read-only C2.01 replay. No card, hardware codec, Port or Core build."""
from __future__ import annotations

import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

from tests.test_ms_photo_af_overlay import MS, MS_INCLUDES, ROOT

try:
    import unicorn as uc
    from unicorn import arm64_const as arm
except ImportError:
    uc = None

IMAGE = os.environ.get('FENESTRA_Z63_ORIGINAL')
BASE, TEXT, END = 0x40160000, 0x100000, 0x1ffff0
JOB, CTX, PLAN, FRAME, FILE, WORK, STACK = (0x200000, 0x202000, 0x207000, 0x208000,
                                          0x209000, 0x210000, 0x22f000)
# Link the SDR and playback gates and reachable photo_tools helpers. Stock
# settings, gate admission and recording state use the host service seams.
STUBS = r'''
#include "photo_tools_internal.h"
#include "photo_ready.h"
static FxPortState port;
FxPortState *fx_port_state(void) { port.feature_state = &port; return &port; }
int fx_z63_port_master_on(void) { return 1; }
int fx_z63_app_ready(void) { return 1; }
int fx_card_port_boot_aborted(void) { return 0; }
int fx_z63_gate_get_feature(struct FxZ63FeatureState *s, uint32_t id) { return !!s && id == Z63_FEATURE_PHOTO_TOOLS; }
uint32_t fx_z63_recording_phase(void) { return 0; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t n) {
    static const uint8_t still;
    return n == 1 ? &still : 0;
}
uint32_t quality, tone;
uint32_t fx_test_z63_pt_setting_get(uint32_t k) {
    return k == Z63_PT_KEY_QUALITY ? quality : k == Z63_PT_KEY_TONE_MODE ? tone : 0;
}
void arm_choice(unsigned ready) {
    fx_z63_pt_state.sdr_revoked = 0;
    fx_z63_pt_state.sdr_arm = ready ? PT_SDR_ARMED : 0;
}
unsigned failed(void) { return fx_z63_pt_state.sdr_arm == PT_SDR_FAILED; }
'''


def build_gates(tmp):
    from tests.test_z63_milestone2_host import STUB_PROFILE
    (tmp / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
    objects = []
    stub = tmp / 'seams.c'
    stub.write_text(STUBS, encoding='ascii')
    for src in [stub, MS / 'photo_tools_svc.c', MS / 'photo_tools_ops.c', MS / 'photo_sdr_frame.c',
                MS / 'photo_sdr_codec.c', MS / 'photo_tools_gates.S']:
        obj = tmp / (src.name + '.o')
        subprocess.run(['clang', '-target', 'aarch64-none-elf', '-O2', '-ffreestanding',
                        '-ffunction-sections', '-fdata-sections', '-DFX_CARD_PORT_INPUTS=1',
                        '-DFX_Z63_ROUTE_B_PRODUCTION=0', '-mgeneral-regs-only',
                        f'-I{tmp}', *(f'-I{p}' for p in MS_INCLUDES), '-c', src, '-o', obj], check=True)
        objects.append(obj)
    elf, binary = tmp / 'fixture.elf', tmp / 'fixture.bin'
    subprocess.run([shutil.which('ld.lld'), '-flavor', 'gnu', '-m', 'aarch64elf', '--gc-sections',
                    '-e', 'arm_choice', '-u', 'failed', '-u', 'fx_z63_photo_sdr_shot_gate',
                    '--image-base=0', f'-Ttext={TEXT:#x}', *objects, '-o', elf], check=True)
    subprocess.run(['llvm-objcopy', '-O', 'binary', elf, binary], check=True)
    symbols = subprocess.check_output(['llvm-nm', '--defined-only', elf], text=True)
    return binary.read_bytes(), {s: int(a, 16) for a, _, s in map(str.split, symbols.splitlines())}


@unittest.skipUnless(IMAGE, 'set FENESTRA_Z63_ORIGINAL for C2.01 stock replay')
class SdrStockTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.stock = Path(IMAGE).read_bytes()
        cls.addClassCleanup(delattr, cls, 'stock')
        cls.route_table = json.loads((ROOT / 'targets/z63-c201-module-services.json').read_text(encoding='utf-8'))['routes']

    def test_route_and_stock_words(self):
        header = (MS / 'photo_tools_addrs.h').read_text(encoding='utf-8')
        words = {k: int(v, 16) for k, v in re.findall(r'#define Z63_PT_(\w+)\s+PT_U\d+\((0x\w+)\)', header)}
        table = (MS / 'photo_tools_svc.c').read_text(encoding='utf-8')
        pairs = re.findall(r'\{Z63_PT_(SDR_\w+),\s*Z63_PT_(\w+)\}', table)
        pairs.append(('SDR_NAMING_RANGE_SITE', 'SDR_NAMING_RANGE_WORD'))
        for key, tag in [('CTX', 'CTX'), ('SHOT', 'SHOT'), ('SYNC', 'JOB_DISP'), ('COPY', 'JOB_COPY')]:
            site = f'SDR_{tag}_SITE'
            stock = f'SDR_{tag}_STOCK' if key == tag else f'SDR_{tag}_WORD'
            self.assertIn(f'pt_installed(Z63_PT_{site}, Z63_PT_{stock}, 1u)', table)
            self.assertEqual([r for r in self.route_table if int(r['site'], 16) == words[site]], [dict(
                site=hex(words[site]), before=hex(words[stock]), link=True, symbol=f'fx_z63_photo_sdr_{key.lower()}_gate')])
            self.assertEqual(words[site] + ((words[stock] & 0x3ffffff) ^ 0x2000000) * 4 - 0x8000000,
                             words[f'SDR_STOCK_{key}'])
            pairs.append((site, stock))
        self.assertEqual({k for k in words if k.startswith('SDR_') and k.endswith('_SITE')},
                         {site for site, _ in pairs})
        for site, word in pairs:
            i = words[site] - BASE
            self.assertEqual(self.stock[i:i+4], words[word].to_bytes(4, 'little'), site)

    def test_sdr_color_routes_and_snapshot_inputs(self):
        headers = '\n'.join((MS / h).read_text(encoding='utf-8') for h in
                            ('photo_tools_addrs.h', 'photo_sdr_frame_addrs.h', 'photo_sdr_codec_addrs.h'))
        words = {k: int(v, 16) for k, v in re.findall(
            r'#define (Z63_PT\w+)\s+PT_U\d+\((0x[0-9a-fA-F]+)\)', headers)}
        precheck = (MS / 'photo_sdr_routes.h').read_text(encoding='utf-8')
        checks = re.findall(r'\{(Z63_PT\w+_SITE),\s*(Z63_PT\w+_WORD),\s*([01])u\}', precheck)
        snapshot = re.findall(r'\{(Z63_PTF_SNAP_\w+_SITE),\s*(Z63_PTF_\w+_WORD)\}', precheck)
        self.assertEqual((len(checks), len(snapshot)), (31, 5))
        self.assertEqual(len({words[k] for k, _, _ in checks}), len(checks))
        routes = {int(r['site'], 16): r for r in self.route_table
                  if r['symbol'].startswith(('fx_z63_sdr_frame_', 'fx_z63_sdr_codec_'))}
        self.assertEqual(set(routes), {words[k] for k, _, _ in checks})
        calls = {k.lower(): int(v, 16) for k, v in re.findall(
            r'#define SC_([A-Z]+)\s+(0x[0-9a-fA-F]+)', headers)}
        calls['again'] = calls['quality']
        calls['prepare'] = words['Z63_PTF_PREPARE_STOCK']
        for key, before, link in checks:
            at, word = words[key], words[before]
            route = routes[at]
            self.assertEqual((int(route['before'], 16), route['link']), (word, link == '1'))
            self.assertEqual(self.stock[at-BASE:at-BASE+4], word.to_bytes(4, 'little'), key)
            if link == '1':
                self.assertEqual(word >> 26, 0x25)
                name = route['symbol'].split('_')[-2]
                target = at + ((word & 0x3ffffff) ^ 0x2000000) * 4 - 0x8000000
                self.assertEqual(target, calls[name], key)
            else:
                self.assertEqual(route['symbol'], f"fx_z63_sdr_frame_{key[8:-5].lower()}_gate")
        guards = {k for k in words if k.startswith('Z63_PTF_SNAP_') and k.endswith('_SITE')}
        self.assertEqual(guards, {a for a, _ in snapshot})
        for key, before in snapshot:
            at, word = words[key], words[before]
            self.assertEqual(self.stock[at-BASE:at-BASE+4], word.to_bytes(4, 'little'), key)

    def replay(self):
        if not uc or not all(shutil.which(t) for t in ('clang', 'ld.lld', 'llvm-nm', 'llvm-objcopy')):
            self.skipTest('requires Unicorn and LLVM')
        if not hasattr(type(self), 'gates'):
            with tempfile.TemporaryDirectory() as tmp:
                type(self).gates = build_gates(Path(tmp))
        code, self.symbol = self.gates
        self.vm = vm = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        vm.mem_map(TEXT, 0x130000)
        vm.mem_write(TEXT, code)
        # Firmware text is read-only. Only the original windows exercised here are mapped.
        for a, n in [(0x406f7000, 0x1000), (0x40f78000, 0x1000),
                     (0x408bb000, 0x2000), (0x40e80000, 0x30000), (0x41050000, 0x10000),
                     (0x40e5f000, 0x1000), (0x40c96000, 0x1000), (0x44276000, 0x1000)]:
            vm.mem_map(a, n, uc.UC_PROT_READ | uc.UC_PROT_EXEC)
            vm.mem_write(a, self.stock[a-BASE:a-BASE+n])
        vm.mem_map(0xa03d52000, 0x6000)
        vm.mem_map(0xa03d21000, 0x1000)
        # Relocated constant pages for the setting vectors and container jump table.
        for a in (0xa02b13000, 0xa02b14000, 0xa02b60000, 0xa0293b000, 0xa02b86000):
            i = 0x455018ac - BASE + a - 0xa02b148ac
            vm.mem_map(a, 4096, uc.UC_PROT_READ)
            vm.mem_write(a, self.stock[i:i + 4096])
        self.stub = {}
        self.calls = []
        self.routes = {int(r['site'], 16): self.symbol[r['symbol']] for r in self.route_table
                       if r['symbol'].startswith('fx_z63_photo_sdr_')}
        vm.hook_add(uc.UC_HOOK_CODE, self.intercept)

    def put(self, a, v, n=4):
        self.vm.mem_write(a, v.to_bytes(n, 'little'))

    def get(self, a, n=4):
        return int.from_bytes(self.vm.mem_read(a, n), 'little')

    def run_code(self, a, stop=END, **regs):
        for name, v in dict(sp=STACK, lr=END, **regs).items():
            self.vm.reg_write(getattr(arm, 'UC_ARM64_REG_' + name.upper()), v)
        self.vm.emu_start(a, stop, count=8000)
        self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_PC), stop)
        return self.vm.reg_read(arm.UC_ARM64_REG_X0)

    def intercept(self, vm, pc, size, _):
        if pc < BASE:
            return
        word = self.get(pc)
        if word >> 26 != 0x25:
            return
        # Model the installed BLs without patching any input bytes.
        if pc in self.routes:
            vm.reg_write(arm.UC_ARM64_REG_LR, pc + 4)
            vm.reg_write(arm.UC_ARM64_REG_PC, self.routes[pc])
            return
        if pc == 0x40eaa4e0:
            return  # execute the still quality builder, including its original jump table
        if pc in (0x40eaa42c, 0x40eab964):
            vector, dest, n = [vm.reg_read(arm.UC_ARM64_REG_X0 + i) for i in range(3)]
            self.assertIn(n, (170, 15))
            for i in range(n):
                key = self.get(vector + 4 * i)
                self.put(dest + 4 * i, self.settings.get(key, 0))
            result = 0
        elif pc in self.stub:
            result = self.stub[pc]
        elif 0x40eaa3d8 <= pc < 0x40eab8f8:
            result = int(pc in (0x40eaa4bc, 0x40eab0d4, 0x40eab49c, 0x40eab5f4, 0x40eab608, 0x40eab620))
        else:
            return
        self.calls.append(pc)
        if pc in (0x40e818d8, 0x40e94188, 0x40e5fc10, 0x40e5fb7c):
            x0, x1, n = [vm.reg_read(arm.UC_ARM64_REG_X0 + i) for i in range(3)]
            self.assertLessEqual(n, 512)
            vm.mem_write(x0, bytes(vm.mem_read(x1, n)) if x1 else bytes(n))
        vm.reg_write(arm.UC_ARM64_REG_X0, result)
        vm.reg_write(arm.UC_ARM64_REG_PC, pc + 4)

    def shot(self, combo, ready, mode=0, fail=False, selected=None):
        self.put(self.symbol['quality'], combo if selected is None else selected)
        self.put(self.symbol['tone'], mode)
        self.run_code(self.symbol['arm_choice'], x0=ready)
        self.put(JOB, 7)
        self.run_code(0x40f78034, 0x40f78038, x19=JOB, x21=CTX)
        self.settings = {0x272b: combo, 0x040020e7: mode}
        self.stub = {0x40eab620: 0} if fail else {}
        rc = self.run_code(0x40f7845c, 0x40f7847c, x8=FRAME, x9=FILE, x19=JOB, x21=CTX)
        self.assertEqual(rc, int(not fail))
        self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_X8), CTX)
        self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_SP), STACK)
        self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_X19), JOB)
        self.assertEqual(self.get(CTX + 0x294), combo)
        return self.get(CTX + 0x2fc)

    def test_hif_preview_size_is_local_to_native_sdr(self):
        self.replay()
        events = self.symbol['fx_z63_hif_events']
        for number, name in enumerate(('list', 'one'), start=5):
            gate = 'fx_z63_hif_size_' + name
            route, = [r for r in self.route_table if r['symbol'] == gate]
            at, word = int(route['site'], 16), int(route['before'], 16)
            self.assertTrue(route['link'])
            self.assertEqual(word >> 26, 0x25)
            self.assertEqual(self.stock[at-BASE:at-BASE+4], word.to_bytes(4, 'little'))
            for kind, key, fmt, flags, tone, hit in [
                (3, 1, 64, 5, 0, True),   # Native SDR sRGB HEIF.
                (3, 1, 64, 13, 0, True),  # Legacy SDR with mixed colour tags.
                (3, 1, 64, 13, 1, False),  # HLG keeps its native selector.
                (3, 1, 64, 5, 1, False),  # HLG already chooses the smaller preview.
                (3, 1, 64, 5, 2, False),
                (1, 2, 64, 5, 0, True),   # HEIF-paired NEF, sRGB.
                (1, 2, 64, 9, 0, True),   # HEIF-paired NEF, Adobe RGB.
                (1, 2, 0, 5, 0, False),   # JPEG-paired NEF.
                (1, 2, 64, 13, 1, False), # Native HLG pair.
                (1, 1, 64, 5, 0, False),  # Not a NEF key.
                (2, 1, 0, 5, 0, False),
                (3, 2, 64, 5, 0, False),
                (3, 1, 0, 5, 0, False),
                (3, 1, 64, 4, 0, False),
                (3, 1, 64, 9, 0, False),
            ]:
                self.put(JOB, 0xabcd0000 | key)
                self.put(JOB + 4, kind)
                self.put(CTX + 3, fmt, 1)
                self.put(CTX + 0x16, flags, 2)
                self.put(CTX + 0x18, (tone << 12) | 0x87, 2)
                before = self.vm.mem_read(CTX, 0x60)
                seq = self.get(events + 4)
                result = self.run_code(self.symbol[gate], x0=CTX, x19=JOB, x20=CTX)
                self.assertEqual(result, 1 if hit else tone)
                self.assertEqual(self.vm.mem_read(CTX, 0x60), before)
                self.assertEqual(self.get(events + 4), seq + hit)
                if hit:
                    self.assertEqual(self.get(events + 8 + 8 * seq), (number << 24) | key)

    def test_snapshot_arguments_and_stock_mode(self):
        self.replay()
        self.run_code(self.symbol['arm_choice'], x0=1)
        self.put(self.symbol['quality'], 3)
        self.put(FRAME + 0x3d0, 3)
        self.put(JOB, 19)
        self.put(JOB + 0x710, CTX, 8)
        self.put(STACK + 0x50, JOB, 8)
        for mode, caller, expected in [(0, 0x40f5b2e4, 1), (0, 0x40f6d150, 0),
                                       (1, 0x40f5b2e4, 1), (2, 0x40f5b2e4, 2)]:
            self.put(STACK + 0x10, caller, 8)
            self.put(FRAME + 0x3e0, mode)
            self.run_code(0x41051cb8, 0x410520b0, x0=CTX + 0x26c, x1=CTX + 0x270,
                          x8=CTX + 0x200, x19=CTX, x20=FRAME, x26=FILE)
            self.assertEqual(self.get(CTX + 0x2fc), expected)
            self.assertEqual(self.get(FRAME + 0x3e0), mode)
            self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_X0), CTX + 0x26c)
            self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_X1), CTX + 0x270)
            self.assertEqual(self.vm.reg_read(arm.UC_ARM64_REG_LR), 0x41051ce0)

    def test_special_work_keeps_its_original_format(self):
        self.replay()
        self.run_code(self.symbol['arm_choice'], x0=1)
        self.put(self.symbol['quality'], 3)
        self.put(JOB, 19)
        self.put(JOB + 0x710, CTX, 8)
        self.put(CTX + 0x294, 3)
        for flag in (6, 0x71, 0x12e, 0x2ce, 0x2578, 0x9c):
            for entry in ('fx_z63_photo_tools_sdr_apply_shot', 'pt_sdr_snapshot'):
                with self.subTest(flag=flag, entry=entry):
                    self.put(CTX + 0x2fc, 0)
                    self.put(CTX + flag, 1, 1)
                    self.put(CTX + 0xa0, 3 if flag == 0x9c else 0)
                    self.run_code(self.symbol[entry], x0=CTX, x1=JOB, x2=0x40f5b2e4)
                    self.assertEqual(self.get(CTX + 0x2fc), 0)
                    self.put(CTX + flag, 0, 1)
                    self.put(CTX + 0xa0, 0)
                    self.run_code(self.symbol[entry], x0=CTX, x1=JOB, x2=0x40f5b2e4)
                    self.assertEqual(self.get(CTX + 0x2fc), 1)

    def test_builder_and_file_plan(self):
        self.replay()
        # With only the old snapshot hook, the independent still builder keeps JPEG.
        gate = self.routes.pop(0x40f78474)
        self.assertEqual(self.shot(3, 1), 0)
        self.routes[0x40f78474] = gate
        for combo, ready, mode, fail, expected, files in (
            (3, 0, 0, False, 0, [0]), (3, 1, 0, False, 1, [1]),
            (0, 0, 0, False, 0, [0, 2]), (0, 1, 0, False, 1, [1, 2]),
            (1, 1, 0, False, 0, [2]), (3, 1, 1, False, 1, [1]),
            (3, 1, 0, True, 0, None),
        ):
            with self.subTest(combo=combo, ready=ready, mode=mode, fail=fail):
                self.assertEqual(self.shot(combo, ready, mode, fail), expected)
                if fail:
                    continue
                # C2.01 DCF uses ctx + 0x26c. Stub only the capacity estimates and memset.
                self.stub = {0x40e818d8: 0, 0x40e819dc: 100, 0x40e81a14: 110,
                             0x40e81a40: 120, 0x40e81acc: 130}
                self.run_code(0x40e818a0, x0=CTX, x1=CTX + 0x26c, x2=0, x3=PLAN)
                self.assertEqual(self.get(PLAN), len(files))
                actual = [self.get(PLAN + 8 + i * 16) for i in range(len(files))]
                self.assertEqual(actual, files)
                self.stub = dict.fromkeys((0x40e91eb8, 0x40e91ee0, 0x40e91eec, 0x40e91ef8,
                                           0x40e91f04, 0x40e91fa8), 64)
                self.put(JOB + 0x620, FILE, 8)
                for kind in actual:
                    suffix = self.run_code(0x408bc518, x0=kind)
                    self.assertEqual(self.vm.mem_read(suffix, 3), [b'JPG', b'HIF', b'NEF'][kind])
                    self.run_code(0x40e91e44, x0=kind, x1=JOB, x2=FILE, x3=FRAME, x4=0, x5=WORK)
                    self.assertEqual(self.get(WORK + 0x2b8), [0, 3, 1][kind])
                self.put(JOB + 0x620, 0, 8)
                self.run_code(0x41056790, 0x410567c0, x19=FRAME, x20=CTX)
                self.assertEqual(self.get(FRAME + 4), 3 if expected else 0)
        self.assertEqual(self.shot(0, 1, selected=3), 0)
        self.assertEqual(self.shot(3, 1, selected=0), 0)

    def test_stock_sync_success_and_failure(self):
        self.replay()
        for result, copy_error, hlg in ((1, 0, 0), (0, 1, 0), (1, 0, 1), (0, 0, 0)):
            self.vm.mem_write(JOB, bytes(STACK - JOB))
            self.assertEqual(self.shot(3, 1, hlg), 1)
            self.put(WORK + 0x18, JOB, 8)
            self.put(WORK + 0x68b0, PLAN, 8)
            self.put(PLAN + 8, PLAN + 0x100, 8)
            self.put(JOB + 0x600, FRAME, 8)
            self.put(JOB + 0x620, FILE, 8)
            self.run_code(0x41056790, 0x410567c0, x19=FRAME + 0x30, x20=CTX)
            # Exercise the original synchronous wrapper, initializer, return check,
            # stream-copy wrapper and cleanup. Mock codec, RTOS, allocation and I/O.
            self.stub = dict.fromkeys((0x40e94188, 0x40e941d4, 0x40e5fb04, 0x4105cc74,
                                       0x40e5fc10, 0x40e5fb20, 0x40e5fb4c, 0x40e5fb7c,
                                       0x40e5fb90, 0x40e5ff04, 0x40e5ff24, 0x40e94224,
                                       0x40e942d8, 0x40e942e0), 0)
            self.stub[0x4105cc74] = 10  # leave hardware tuning at initializer defaults
            self.calls.clear()
            self.stub[0x40e5fb20] = result
            self.stub[0x40e5ff04] = copy_error
            self.run_code(0x40e940a0, x0=WORK)
            self.assertEqual(self.run_code(self.symbol['failed']), int((result or copy_error) and not hlg))
            self.assertEqual(self.calls.count(0x40e5fb20), 1)
            self.assertEqual(self.get(WORK + 4, 1), result)
            # Stock marks this field even on copy error. It cannot prove a file was saved.
            self.assertEqual(self.get(FILE + 0x24, 1), 1 - result)
            self.assertEqual(self.calls.count(0x40e5ff04), 1 - result)
            param = 0xa03d21d10
            self.assertEqual(self.get(param + 0x18), 1)
            self.run_code(0x40c96e30, 0x40c96e64, x19=param, x22=PLAN)
            self.assertEqual(self.get(STACK + 0x108, 1), 1)

    def test_bmff_handoff(self):
        self.replay()
        # Isolated writer window. Synthetic payload, no actual bitstream or card I/O.
        self.put(WORK + 0x30, PLAN, 8)
        self.put(FILE, FRAME, 8)
        self.put(FILE + 8, 971)
        for error, stop in [(1, 0x406f780c), (0, 0x406f7804)]:
            self.stub = {0x406f77e0: error}
            self.run_code(0x406f77d4, stop, x19=WORK, x20=CTX, x23=FILE)
        payload = self.vm.reg_read(arm.UC_ARM64_REG_X1)
        self.assertEqual(self.get(payload, 8), FRAME)
        self.assertEqual(self.get(payload + 8), 971)
