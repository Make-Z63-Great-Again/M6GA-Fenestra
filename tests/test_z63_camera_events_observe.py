import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'host'))
sys.path.insert(0, str(ROOT / 'src'))


class CameraEventsObserveTests(unittest.TestCase):
    def test_observer_filtering_and_dedup(self):
        compiler = shutil.which('clang') or shutil.which('gcc')
        if not compiler:
            self.skipTest('clang or gcc required')
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='ev-obs-', dir=build) as tmp:
            folder = Path(tmp)
            src = folder / 'test.c'
            src.write_text(r'''
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
_Atomic uint32_t fx_z63_event_users;
static uint32_t kinds[64], keys[64], vals[64], published;
void fx_z63_events_publish(uint32_t kind, uint32_t session, uint32_t key, uint32_t value) {
    (void)session;
    kinds[published] = kind; keys[published] = key; vals[published] = value; ++published;
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    return (const volatile uint8_t *)(uintptr_t)at;
}
uint64_t fx_test_ticks(void) { return 0u; }
#include "../src/platform/z63_c201/services/camera_events/port_camera_events.h"
void fx_z63_obs_file_open(uint64_t, uint32_t, uint32_t, uint32_t);
void fx_z63_obs_file_close(uint32_t, uint32_t);
void fx_z63_obs_file_write(uint32_t, uint32_t, uint32_t, const uint32_t *);
void fx_z63_obs_shutter(uint32_t);
void fx_z63_obs_photo_req(const uint32_t *, uint32_t);
void fx_z63_obs_precap(const uint32_t *, uint32_t);
void fx_z63_obs_setting(uint32_t, uint32_t);

int main(void) {
    const char path[] = "A:\\DCIM\\100NCZ_6\\DSC_0001.NEF";
    uint32_t written = 4096u, mode = 7u;
    /* Zero subscribers: no event even on valid transitions. */
    fx_z63_obs_file_open((uint64_t)path, 5u, 1u, 0u);
    fx_z63_obs_shutter(1u);
    assert(published == 0u);
    fx_z63_event_users = 1u;
    /* Open failure (bit31) is not a created file. */
    fx_z63_obs_file_open((uint64_t)path, 0x80000005u, 1u, 0u);
    assert(published == 0u);
    fx_z63_obs_file_open((uint64_t)path, 12u, 1u, 0u);
    assert(published == 1u && kinds[0] == FX_Z63_EV_FILE_OPEN && keys[0] == 12u && vals[0] != 0u);
    fx_z63_obs_file_close(12u, 0u);
    assert(published == 2u && kinds[1] == FX_Z63_EV_FILE_CLOSE && keys[1] == 12u && vals[1] == 0u);
    fx_z63_obs_file_write(12u, 0u, 8192u, &written);
    assert(published == 3u && vals[2] == 4096u);
    fx_z63_obs_file_write(12u, 0x80000004u, 8192u, &written);
    assert(vals[3] == 0x80000000u);
    fx_z63_obs_shutter(1u);
    fx_z63_obs_shutter(1u); /* unchanged */
    fx_z63_obs_shutter(2u);
    assert(published == 6u && kinds[4] == FX_Z63_EV_SHUTTER_KEY && keys[4] == 1u && keys[5] == 2u && vals[5] == 1u);
    fx_z63_obs_photo_req(&mode, 0u);
    fx_z63_obs_precap(&mode, 1u);
    assert(published == 8u && kinds[6] == FX_Z63_EV_PHOTO_REQ && vals[6] == 0u &&
           kinds[7] == FX_Z63_EV_PRECAP && vals[7] == 1u);
    /* Setting dedup: same (key,value) twice -> one event; changed value -> second event. */
    fx_z63_obs_setting(0x06000206u, 3u);
    fx_z63_obs_setting(0x06000206u, 3u);
    fx_z63_obs_setting(0x06000206u, 4u);
    assert(published == 10u && kinds[8] == FX_Z63_EV_SETTING && vals[8] == 3u && vals[9] == 4u);
    return 0;
}
''', encoding='ascii')
            exe = folder / 'observe.exe'
            r = subprocess.run([compiler, '-std=c11', '-O2', '-I', str(ROOT / 'src'),
                                str(src), str(ROOT / 'src/platform/z63_c201/services/camera_events/observe.c'),
                                '-o', str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            r = subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)

    def test_linked_service_routes_and_gates(self):
        try:
            import unicorn  # noqa: F401
        except ImportError:
            self.skipTest('unicorn unavailable')
        if not os.environ.get('FENESTRA_OUT_DIR'):
            self.skipTest('set FENESTRA_OUT_DIR to a built Port to run linked checks')
        env = os.environ.copy()
        import build_card_fenestra as build
        import unicorn as uc
        from unicorn import arm64_const as reg

        build_dir = Path(os.environ['FENESTRA_OUT_DIR'])
        table = build.symbols(build_dir / 'port.elf')
        pie = build.extract_pie_image(build_dir / 'port.elf', table)
        import json, struct
        report = json.loads((build_dir / 'build.json').read_text(encoding='utf-8'))
        self.assertGreaterEqual(report['routes'], 349)
        ce = next(s for s in report['port_services'] if s['name'] == 'camera_events')
        self.assertEqual(ce['routes'], 10)
        self.assertEqual(report['plugin_catalog']['bindings']['camera.events'], 1)
        self.assertIn('camera.events', report['plugin_catalog']['portable_bindings'])

        image = bytearray(pie['image'])
        rx = pie['rx_bytes']
        base = 0x50000000
        for pos in pie['relocs']:
            struct.pack_into('<Q', image, pos, base + struct.unpack_from('<Q', image, pos)[0])
        cpu = uc.Uc(uc.UC_ARCH_ARM64, uc.UC_MODE_ARM)
        cpu.mem_map(base, (rx + 0xfffff) & ~0xfffff)
        cpu.mem_write(base, bytes(image))
        stack = 0x60000000
        fw_base = 0x70000000
        cpu.mem_map(stack, 0x100000)
        cpu.mem_map(fw_base, 0x100000)
        symbols = {k: base + v[0] for k, v in table.items()}
        users = symbols['fx_z63_event_users']
        recorded = []

        # Stub C observers with a Python hook so we test the real assembly gate ABI.
        def obs_hook(u, name):
            vals = tuple(u.reg_read(reg.UC_ARM64_REG_X0 + i) for i in range(4))
            recorded.append((name, vals))
            u.reg_write(reg.UC_ARM64_REG_PC, u.reg_read(reg.UC_ARM64_REG_X30))

        for name in ('fx_z63_obs_file_open', 'fx_z63_obs_file_close', 'fx_z63_obs_file_write',
                     'fx_z63_obs_shutter', 'fx_z63_obs_photo_req', 'fx_z63_obs_precap', 'fx_z63_obs_setting'):
            addr = symbols.get(name)
            if addr:
                cpu.hook_add(uc.UC_HOOK_CODE, lambda u, _a, _s, _d=None, n=name: obs_hook(u, n), begin=addr, end=addr)

        # Fake stock target that clobbers caller-saved x0..x17/x30 and sets a known return value.
        fake_stock = fw_base + 0x8000
        # mov w0, #0x1234; ret
        cpu.mem_write(fake_stock, struct.pack('<II', 0x52824680, 0xd65f03c0))
        target_patch = {
            'fx_z63_ev_file_open_gate': 0x40905b48,
            'fx_z63_ev_file_create_gate': 0x40905de0,
            'fx_z63_ev_file_close_gate': 0x409072ec,
            'fx_z63_ev_file_write_gate': 0x402e63b0,
            'fx_z63_ev_photo_req_gate': 0x40f8e66c,
            'fx_z63_ev_precap_gate': 0x40f65f34,
        }
        # Patch literal pool (last 8 bytes of each gate) to point at fake_stock.
        for gname in target_patch:
            gaddr = symbols[gname]
            # find .quad literal containing the stock target address in [gaddr, gaddr+0x100]
            for off in range(0, 0x100, 8):
                val, = struct.unpack('<Q', bytes(cpu.mem_read(gaddr + off, 8)))
                if val == target_patch[gname]:
                    cpu.mem_write(gaddr + off, struct.pack('<Q', fake_stock))
                    break
            else:
                self.fail(f'literal target not found in {gname}')

        def run_gate(name, args, zero_users=False):
            cpu.mem_write(users, struct.pack('<I', 0 if zero_users else 1))
            cpu.reg_write(reg.UC_ARM64_REG_SP, stack + 0x80000)
            caller_lr = stack
            cpu.reg_write(reg.UC_ARM64_REG_X30, caller_lr)
            for i, a in enumerate(args):
                cpu.reg_write(reg.UC_ARM64_REG_X0 + i, a)
            saved_callee = [cpu.reg_read(reg.UC_ARM64_REG_X19 + i) for i in range(10)]
            for i in range(10):
                cpu.reg_write(reg.UC_ARM64_REG_X19 + i, 0xabc000 + i)
            recorded.clear()
            entry = symbols[name]
            cpu.emu_start(entry, stack, count=10000)
            self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)
            return cpu.reg_read(reg.UC_ARM64_REG_X0), len(recorded)

        # With zero subscribers, all BL wrappers must tail-jump to stock without calling observers.
        rc, nrec = run_gate('fx_z63_ev_file_open_gate', (0x71000000, 0x301), zero_users=True)
        self.assertEqual((rc, nrec), (0x1234, 0))
        rc, nrec = run_gate('fx_z63_ev_file_open_gate', (0x71000000, 0x301))
        self.assertEqual((rc, nrec), (0x1234, 1))
        self.assertEqual(recorded[0][0], 'fx_z63_obs_file_open')
        self.assertEqual(recorded[0][1][0], 0x71000000)

        rc, nrec = run_gate('fx_z63_ev_file_close_gate', (0x2a,))
        self.assertEqual((rc, nrec), (0x1234, 1))
        rc, nrec = run_gate('fx_z63_ev_file_write_gate', (0x2a, 0x123456, 4096, 0x71000020))
        self.assertEqual((rc, nrec), (0x1234, 1))
        self.assertEqual(recorded[0][1], (0x2a, 0x1234, 4096, 0x71000020))
        rc, nrec = run_gate('fx_z63_ev_photo_req_gate', (0x71000040,))
        self.assertEqual(nrec, 1)
        rc, nrec = run_gate('fx_z63_ev_precap_gate', (0x71000040,))
        self.assertEqual(nrec, 1)

        # Mid-function gates (shutter, dsid_ret) must preserve registers and NZCV and jump to resume literal.
        for name in ('fx_z63_ev_shutter_gate', 'fx_z63_ev_dsid_ret_gate'):
            gaddr = symbols[name]
            resume_lit = None
            for off in range(0, 0x180, 8):
                val, = struct.unpack('<Q', bytes(cpu.mem_read(gaddr + off, 8)))
                if val in (0x403f8dd8, 0x410df474):
                    resume_lit = gaddr + off
                    break
            self.assertIsNotNone(resume_lit)
            cpu.mem_write(resume_lit, struct.pack('<Q', fake_stock + 4))
            cpu.mem_write(users, struct.pack('<I', 1))
            cpu.reg_write(reg.UC_ARM64_REG_SP, stack + 0x80000)
            cpu.reg_write(reg.UC_ARM64_REG_X8, 2)
            cpu.reg_write(reg.UC_ARM64_REG_X9, stack + 0x70000)
            cpu.reg_write(reg.UC_ARM64_REG_X20, 0x11)
            cpu.reg_write(reg.UC_ARM64_REG_SP, stack + 0x80000)
            cpu.mem_write(stack + 0x80000 + 8, struct.pack('<II', 0x06000206, 99))  # [sp,#8]=val, [sp,#0xc]=key? no: stp w1,w0 -> [sp+8]=w1, [sp+0xc]=w0
            cpu.mem_write(stack + 0x80000 + 8, struct.pack('<II', 99, 0x06000206))
            cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
            cpu.emu_start(gaddr, stack, count=10000)
            self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)
            if name == 'fx_z63_ev_dsid_ret_gate':
                self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_X0) & 1, 1)
                self.assertTrue(any(r[0] == 'fx_z63_obs_setting' and r[1][:2] == (0x06000206, 99) for r in recorded))


if __name__ == '__main__':
    unittest.main()
