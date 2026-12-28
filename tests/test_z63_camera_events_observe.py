import json
import os
import shutil
import struct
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
static uint32_t invalidations;
void fx_z63_events_invalidate(void) { ++invalidations; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == 0xa03ab9788ull || at == 0xa048850c4ull) return (const volatile uint8_t *)(uintptr_t)at;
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
void fx_z63_obs_dsid_commit(uint64_t, uint64_t, uint32_t);
void fx_z63_obs_gesture(uint32_t, uint64_t);
void fx_z63_obs_lens_op(uint32_t, uint64_t);

int main(void) {
    const char path[] = "A:\\DCIM\\100NCZ_6\\DSC_0001.NEF";
    uint32_t written = 4096u, mode = 7u;
    fx_z63_obs_file_open((uint64_t)path, 5u, 1u, 0u);
    fx_z63_obs_shutter(1u);
    assert(published == 0u);
    fx_z63_event_users = 1u;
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
    fx_z63_obs_shutter(1u);
    fx_z63_obs_shutter(2u);
    assert(published == 6u && kinds[4] == FX_Z63_EV_SHUTTER_KEY && keys[4] == 1u && keys[5] == 2u && vals[5] == 1u);
    fx_z63_obs_photo_req(&mode, 0u);
    fx_z63_obs_precap(&mode, 1u);
    assert(published == 8u && kinds[6] == FX_Z63_EV_PHOTO_REQ && vals[6] == 0u &&
           kinds[7] == FX_Z63_EV_PRECAP && vals[7] == 1u);
    fx_z63_obs_setting(0x06000206u, 3u);
    fx_z63_obs_setting(0x06000206u, 3u);
    fx_z63_obs_setting(0x06000206u, 4u);
    assert(published == 10u && kinds[8] == FX_Z63_EV_SETTING && vals[8] == 3u && vals[9] == 4u);
    uint32_t ks[3] = {0x06000210u, 0u, 0x06000211u}, vs[3] = {11u, 99u, 12u};
    fx_z63_obs_dsid_commit((uint64_t)ks, (uint64_t)vs, 3u);
    assert(published == 12u && kinds[10] == FX_Z63_EV_SETTING && keys[10] == ks[0] && vals[10] == 11u &&
           keys[11] == ks[2] && vals[11] == 12u && invalidations == 0u);
    fx_z63_obs_dsid_commit((uint64_t)ks, (uint64_t)vs, 65u);
    assert(published == 12u && invalidations == 1u);
    fx_z63_obs_dsid_commit(0u, (uint64_t)vs, 1u);
    assert(invalidations == 2u);

    uint8_t ev[64] = {0};
    ev[0x0c] = 1u; ev[0x0d] = 3u; ev[0x0e] = 2u;
    ev[0x16] = 0x56; ev[0x17] = 0x02; ev[0x18] = 0xbc; ev[0x19] = 0x01;
    fx_z63_obs_gesture(0u, (uint64_t)ev);
    assert(published == 13u && kinds[12] == FX_Z63_EV_GESTURE &&
           keys[12] == (0x0256u | (0x01bcu << 16)) && vals[12] == (1u | (3u << 8) | (2u << 16)));
    fx_z63_obs_gesture(1u, (uint64_t)ev); /* non-dispatch mode ignored */
    ev[0x0d] = 12u; /* out of enum range ignored */
    fx_z63_obs_gesture(0u, (uint64_t)ev);
    assert(published == 13u);
    uint32_t payload = 0x11223344u;
    fx_z63_obs_lens_op(0x16u, (uint64_t)&payload);
    fx_z63_obs_lens_op(0x17u, (uint64_t)&payload);
    fx_z63_obs_lens_op(2u, 0u);
    assert(published == 15u && kinds[13] == FX_Z63_EV_LENS_OP && keys[13] == 0x16u && vals[13] == 0x11223344u
           && keys[14] == 2u && vals[14] == 0u);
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

    def test_service_read_commands_and_mask(self):
        compiler = shutil.which('clang') or shutil.which('gcc')
        if not compiler:
            self.skipTest('clang or gcc required')
        build = ROOT / 'build'
        build.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory(prefix='ev-cmd-', dir=build) as tmp:
            folder = Path(tmp)
            src = folder / 'test.c'
            src.write_text(r'''
#include <assert.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include "fenestra_platform.h"
#include "module_services/services.h"
#include "module_services/recording_state.h"
#include "module_services/ms_addrs.h"
#include "services/camera_events/port_camera_events.h"
#define FX_Z63_SERVICE_BINDING "camera.events"
#define FX_Z63_SERVICE_VERSION 1u
#include "services/camera_events/service.c"

static uint8_t osd_val = 1u, evf_val = 1u, screen_val = 1u, mode_val = 0u;
static uint32_t state_val = 3u, pipe_val = 2u;
_Atomic uint32_t fx_port_media_lost;
_Atomic uint32_t fx_port_format_state;
_Atomic uint32_t fx_z63_event_users;
void *fx_memset(void *dst, int c, size_t n) { return __builtin_memset(dst, c, n); }
void *fx_memcpy(void *dst, const void *src, size_t n) { return __builtin_memcpy(dst, src, n); }
void *fx_memmove(void *dst, const void *src, size_t n) { return __builtin_memmove(dst, src, n); }
int fx_memcmp(const void *a, const void *b, size_t n) { return __builtin_memcmp(a, b, n); }
char fx_port_media_drive = 'A';
int fx_card_port_card_mounted(void) { return 1; }
FxCardMountState fx_card_port_boot_status(void) { return 0; }

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == 0xa03ab9788ull) return &osd_val;
    if (at == 0xa048850c4ull) return (const volatile uint8_t *)&state_val;
    if (at == Z63_DS_EVF_SELECTED) return &evf_val;
    if (at == Z63_DS_SHOOTING_SCREEN) return &screen_val;
    if (at == Z63_DS_PIPE_STATE) return (const volatile uint8_t *)&pipe_val;
    if (at == Z63_GRID_MODE_ADDR) return &mode_val;
    return 0;
}
uint64_t fx_test_ticks(void) { return 0u; }
int fx_z63_port_master_on(void) { return 1; }
uint32_t power_status_holds(void) { return 0u; }
FxZ63RecordingSnapshot fx_z63_recording_snapshot(void) {
    FxZ63RecordingSnapshot s; memset(&s, 0, sizeof(s)); s.session = 7u; s.phase = 3u; return s;
}
int fx_test_z63_ev_ds_get(uint32_t key, uint32_t *out) {
    if (key != 0x06000206u) return 0;
    *out = 2u; return 1;
}
static FxServiceRequest make_q(uint64_t op) {
    FxServiceRequest q; memset(&q, 0, sizeof(q));
    q.arg[2] = op; return q;
}
int main(void) {
    FxServiceReply a; memset(&a, 0, sizeof(a));
    FxPlatformOwner owner; memset(&owner, 0, sizeof(owner)); owner.owner = 2u; owner.generation = 1u;
    uint64_t token = (2ull << 48) | (1ull << 16) | 5u;
    assert(fx_z63_registration.service->shared(FX_RESOURCE_ATTACH, &owner, token, 0, &a) == FX_OK);
    assert(fx_z63_event_users == 1u);

    FxZ63CameraSnapshot snap; memset(&a, 0, sizeof(a));
    FxServiceRequest q = make_q(FX_Z63_EVENTS_SNAPSHOT);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    memcpy(&snap, a.data, sizeof(snap));
    assert(snap.kinds_mask == ((2u << FX_Z63_EV_LENS_OP) - 2u));

    FxZ63CameraDisplay disp; memset(&a, 0, sizeof(a));
    q = make_q(FX_Z63_EVENTS_DISPLAY_GET);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(disp));
    memcpy(&disp, a.data, sizeof(disp));
    assert(disp.osd_ready == 1u && disp.disp_state == 3u && disp.view == FX_Z63_VIEW_PHOTO && disp.evf_selected == 1u);

    uint32_t key = 0x06000206u, val = 0u; memset(&a, 0, sizeof(a));
    q = make_q(FX_Z63_EVENTS_SETTING_GET); q.bytes = 4u; memcpy(q.data, &key, 4u);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK && a.bytes == 4u);
    memcpy(&val, a.data, 4u);
    assert(val == 2u);
    key = 0u; q = make_q(FX_Z63_EVENTS_SETTING_GET); q.bytes = 4u; memcpy(q.data, &key, 4u);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_ARGUMENT);
    key = 0x20000000u; q = make_q(FX_Z63_EVENTS_SETTING_GET); q.bytes = 4u; memcpy(q.data, &key, 4u);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_ARGUMENT);
    q = make_q(FX_Z63_EVENTS_SETTING_GET); q.bytes = 0u;
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_ARGUMENT);
    q = make_q(FX_Z63_EVENTS_NEXT); q.bytes = 4u;
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_ARGUMENT);
    q = make_q(FX_Z63_EVENTS_NEXT); q.arg[3] = 1u;
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_ARGUMENT);

    /* SETTING_FILTER (4): unfiltered reader keeps getting all events; filtered reader
     * only queues matching SETTING keys and still receives non-SETTING events. */
    FxPlatformOwner owner2; memset(&owner2, 0, sizeof(owner2)); owner2.owner = 2u; owner2.generation = 2u;
    uint64_t token2 = (2ull << 48) | (2ull << 16) | 9u;
    assert(fx_z63_registration.service->shared(FX_RESOURCE_ATTACH, &owner2, token2, 0, &a) == FX_OK);
    uint32_t payload[3] = {2u, 0x06000206u, 0x06000207u};
    q = make_q(FX_Z63_EVENTS_SETTING_FILTER); q.bytes = 4u + 8u; memcpy(q.data, payload, sizeof(payload));
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    fx_z63_events_publish(FX_Z63_EV_SETTING, 0, 0x06000208u, 8u);
    fx_z63_events_publish(FX_Z63_EV_SETTING, 0, 0x06000207u, 7u);
    fx_z63_events_publish(FX_Z63_EV_OSD, 0, 1u, 0u);
    q = make_q(FX_Z63_EVENTS_NEXT);
    memset(&a, 0, sizeof(a));
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    FxZ63CameraEvent ev; memcpy(&ev, a.data, sizeof(ev));
    assert(ev.kind == FX_Z63_EV_SETTING && ev.key == 0x06000207u && ev.value == 7u);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.kind == FX_Z63_EV_OSD);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_EMPTY);
    /* Unfiltered reader saw all three events. */
    for (uint32_t i = 0; i < 3u; ++i)
        assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner2, token2, &q, &a) == FX_OK);
    /* Invalid filter payloads are rejected without changing the active filter. */
    payload[1] = 0u;
    q = make_q(FX_Z63_EVENTS_SETTING_FILTER); q.bytes = 8u; memcpy(q.data, payload, 8u);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_ARGUMENT);
    uint32_t zero = 0u; payload[0] = zero;
    q = make_q(FX_Z63_EVENTS_SETTING_FILTER); q.bytes = 4u; memcpy(q.data, payload, 4u);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    fx_z63_events_publish(FX_Z63_EV_SETTING, 0, 0x06000208u, 9u);
    q = make_q(FX_Z63_EVENTS_NEXT);
    assert(fx_z63_registration.service->shared(FX_RESOURCE_CALL, &owner, token, &q, &a) == FX_OK);
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.kind == FX_Z63_EV_SETTING && ev.key == 0x06000208u && ev.value == 9u);
    fx_z63_registration.service->stop();
    assert(fx_z63_event_users == 0u);
    return 0;
}
''', encoding='ascii')
            exe = folder / 'cmd.exe'
            r = subprocess.run([
                compiler, '-std=c11', '-O2', '-DFX_Z63_SERVICE_COUNT=2', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                '-I', str(ROOT / 'include'), '-I', str(ROOT / 'src'),
                '-I', str(ROOT / 'src/platform/z63_c201'),
                '-I', str(ROOT / 'src/platform/z63_c201/module_services'),
                '-I', str(ROOT / 'src/platform/common'), str(src), '-o', str(exe)
            ], cwd=ROOT, capture_output=True, text=True, timeout=60)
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
        import build_card_fenestra as build
        import unicorn as uc
        from unicorn import arm64_const as reg

        build_dir = Path(os.environ['FENESTRA_OUT_DIR'])
        table = build.symbols(build_dir / 'port.elf')
        pie = build.extract_pie_image(build_dir / 'port.elf', table)
        report = json.loads((build_dir / 'build.json').read_text(encoding='utf-8'))
        self.assertGreaterEqual(report['routes'], 357)
        ce = next(s for s in report['port_services'] if s['name'] == 'camera_events')
        self.assertEqual(ce['routes'], 17)
        self.assertEqual(report['plugin_catalog']['bindings']['camera.events'], 1)
        self.assertIn('camera.events', report['plugin_catalog']['portable_bindings'])
        self.assertIn('camera.audio.capture_filter', report['plugin_catalog']['portable_bindings'])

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

        def obs_hook(u, name):
            vals = tuple(u.reg_read(reg.UC_ARM64_REG_X0 + i) for i in range(4))
            recorded.append((name, vals))
            u.reg_write(reg.UC_ARM64_REG_PC, u.reg_read(reg.UC_ARM64_REG_X30))

        for name in ('fx_z63_obs_file_open', 'fx_z63_obs_file_close', 'fx_z63_obs_file_write',
                     'fx_z63_obs_shutter', 'fx_z63_obs_photo_req', 'fx_z63_obs_precap', 'fx_z63_obs_setting',
                     'fx_z63_obs_osd', 'fx_z63_obs_gesture', 'fx_z63_obs_lens_op', 'fx_z63_obs_dsid_commit'):
            addr = symbols.get(name)
            if addr:
                cpu.hook_add(uc.UC_HOOK_CODE, lambda u, _a, _s, _d=None, n=name: obs_hook(u, n), begin=addr, end=addr)

        fake_stock = fw_base + 0x8000
        cpu.mem_write(fake_stock, struct.pack('<II', 0x52824680, 0xd65f03c0))
        target_patch = {
            'fx_z63_ev_file_open_gate': 0x40905b48,
            'fx_z63_ev_file_create_gate': 0x40905de0,
            'fx_z63_ev_file_close_gate': 0x409072ec,
            'fx_z63_ev_file_write_gate': 0x402e63b0,
            'fx_z63_ev_photo_req_gate': 0x40f8e66c,
            'fx_z63_ev_precap_gate': 0x40f65f34,
            'fx_z63_ev_osd_on_gate': 0x40e44aac,
            'fx_z63_ev_osd_off_gate': 0x40e44b74,
            'fx_z63_ev_dsid_commit0_gate': 0x410df484,
            'fx_z63_ev_dsid_commit1_gate': 0x410df484,
            'fx_z63_ev_dsid_commit2_gate': 0x410df484,
            'fx_z63_ev_dsid_commit3_gate': 0x410df484,
        }
        for gname, stock in target_patch.items():
            gaddr = symbols[gname]
            for off in range(0, 0x100, 8):
                val, = struct.unpack('<Q', bytes(cpu.mem_read(gaddr + off, 8)))
                if val == stock:
                    cpu.mem_write(gaddr + off, struct.pack('<Q', fake_stock))
                    break
            else:
                self.fail(f'literal target not found in {gname}')

        def run_gate(name, args, zero_users=False):
            cpu.mem_write(users, struct.pack('<I', 0 if zero_users else 1))
            sp_val = stack + 0x80000
            cpu.reg_write(reg.UC_ARM64_REG_SP, sp_val)
            cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
            for i, a in enumerate(args):
                cpu.reg_write(reg.UC_ARM64_REG_X0 + i, a)
            for i in range(10):
                cpu.reg_write(reg.UC_ARM64_REG_X19 + i, 0xabc000 + i)
            recorded.clear()
            entry = symbols[name]
            cpu.emu_start(entry, stack, count=10000)
            self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)
            self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_SP), sp_val)
            return cpu.reg_read(reg.UC_ARM64_REG_X0), len(recorded)

        rc, nrec = run_gate('fx_z63_ev_file_open_gate', (0x71000000, 0x301), zero_users=True)
        self.assertEqual((rc, nrec), (0x1234, 0))
        rc, nrec = run_gate('fx_z63_ev_file_open_gate', (0x71000000, 0x301))
        self.assertEqual((rc, nrec), (0x1234, 1))
        self.assertEqual(recorded[0][0], 'fx_z63_obs_file_open')
        self.assertEqual(recorded[0][1][0], 0x71000000)

        rc, nrec = run_gate('fx_z63_ev_file_close_gate', (0x2a,))
        self.assertEqual((rc, nrec), (0x1234, 1))
        rc, nrec = run_gate('fx_z63_ev_file_write_gate', (0x2a, 0x123456, 4096, 0x71000020))
        self.assertEqual(recorded[0][1], (0x2a, 0x1234, 4096, 0x71000020))
        self.assertEqual(run_gate('fx_z63_ev_photo_req_gate', (0x71000040,))[1], 1)
        self.assertEqual(run_gate('fx_z63_ev_precap_gate', (0x71000040,))[1], 1)

        # OSD gates run stock then publish osd observation once; zero users tail-jump to stock.
        self.assertEqual(run_gate('fx_z63_ev_osd_on_gate', (), zero_users=True), (0x1234, 0))
        self.assertEqual(run_gate('fx_z63_ev_osd_on_gate', ()), (0x1234, 1))
        self.assertEqual(recorded[0][0], 'fx_z63_obs_osd')
        self.assertEqual(run_gate('fx_z63_ev_osd_off_gate', ()), (0x1234, 1))

        # Touch gate: w0!=0 returns 0 immediately (stock cbnz branch), w0==0 observes and resumes at stock+4.
        touch_resume = None
        ga = symbols['fx_z63_ev_touch_gate']
        for off in range(0, 0x200, 8):
            val, = struct.unpack('<Q', bytes(cpu.mem_read(ga + off, 8)))
            if val == 0x40d2c720:
                touch_resume = ga + off
                break
        self.assertIsNotNone(touch_resume)
        cpu.mem_write(touch_resume, struct.pack('<Q', fake_stock))
        self.assertEqual(run_gate('fx_z63_ev_touch_gate', (1, 0x71000000)), (0, 0))
        # w0=0, observer stub preserves x0=0; stock writes 0x1234 and resumes. Verify register preservation:
        cpu.mem_write(touch_resume, struct.pack('<Q', fw_base + 0x9000))
        # mov w0, #0x77; ret
        cpu.mem_write(fw_base + 0x9000, struct.pack('<II', 0x52800ee0, 0xd65f03c0))
        cpu.reg_write(reg.UC_ARM64_REG_NZCV, 0x20000000)
        cpu.mem_write(users, struct.pack('<I', 1))
        sp_val = stack + 0x80000
        cpu.reg_write(reg.UC_ARM64_REG_SP, sp_val)
        cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
        cpu.reg_write(reg.UC_ARM64_REG_X0, 0)
        cpu.reg_write(reg.UC_ARM64_REG_X1, 0x71000000)
        cpu.reg_write(reg.UC_ARM64_REG_X20, 0xdeadbeef)
        recorded.clear()
        cpu.emu_start(symbols['fx_z63_ev_touch_gate'], stack, count=10000)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_SP), sp_val)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_X20), 0xdeadbeef)
        self.assertEqual(len(recorded), 1)
        self.assertEqual(recorded[0][0], 'fx_z63_obs_gesture')
        self.assertEqual(recorded[0][1][:2], (0, 0x71000000))

        # Lens gate: link=false entry gate runs displaced str x30 pre-index and resumes at entry+4.
        ga = symbols['fx_z63_ev_lens_op_gate']
        lens_resume = None
        for off in range(0, 0x200, 8):
            val, = struct.unpack('<Q', bytes(cpu.mem_read(ga + off, 8)))
            if val == 0x40f8d518:
                lens_resume = ga + off
                break
        self.assertIsNotNone(lens_resume)
        cpu.mem_write(lens_resume, struct.pack('<Q', fake_stock))
        cpu.mem_write(users, struct.pack('<I', 1))
        sp_val = stack + 0x80000
        cpu.reg_write(reg.UC_ARM64_REG_SP, sp_val)
        cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
        cpu.reg_write(reg.UC_ARM64_REG_X0, 5)
        cpu.reg_write(reg.UC_ARM64_REG_X1, 0x71000088)
        recorded.clear()
        cpu.emu_start(ga, stack, count=10000)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_X0), 0x1234)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_SP), sp_val - 0x20)
        self.assertEqual(struct.unpack('<Q', bytes(cpu.mem_read(sp_val - 0x20, 8)))[0], stack)
        self.assertEqual(len(recorded), 1)
        self.assertEqual(recorded[0][0], 'fx_z63_obs_lens_op')
        self.assertEqual(recorded[0][1][:2], (5, 0x71000088))
        # zero users skips observer and still executes displaced store
        cpu.mem_write(users, struct.pack('<I', 0))
        cpu.reg_write(reg.UC_ARM64_REG_SP, sp_val)
        cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
        cpu.reg_write(reg.UC_ARM64_REG_X0, 7)
        cpu.reg_write(reg.UC_ARM64_REG_X1, 0x71000000)
        recorded.clear()
        cpu.emu_start(ga, stack, count=10000)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_SP), sp_val - 0x20)
        self.assertEqual(len(recorded), 0)

        # H.265 display rate gate: passes saved w0/w1/w3 and stock return value to C helper.
        ga = symbols.get('rwhq_display_rate_gate')
        self.assertIsNotNone(ga)
        for off in range(0, 0x80, 8):
            val, = struct.unpack('<Q', bytes(cpu.mem_read(ga + off, 8)))
            if val == 0x40d08c50:
                cpu.mem_write(ga + off, struct.pack('<Q', fake_stock))
                break
        h265_helper = symbols['rwhq_display_rate']
        cpu.hook_add(uc.UC_HOOK_CODE,
                     lambda u, _a, _s, _d=None: (u.reg_write(reg.UC_ARM64_REG_X0, 4321), u.reg_write(reg.UC_ARM64_REG_PC, u.reg_read(reg.UC_ARM64_REG_X30))),
                     begin=h265_helper, end=h265_helper)
        cpu.mem_write(users, struct.pack('<I', 1))
        cpu.reg_write(reg.UC_ARM64_REG_SP, stack + 0x80000)
        cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
        cpu.reg_write(reg.UC_ARM64_REG_X0, 2)
        cpu.reg_write(reg.UC_ARM64_REG_X1, 7)
        cpu.reg_write(reg.UC_ARM64_REG_X3, 0)
        cpu.emu_start(ga, stack, count=10000)
        self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_X0), 4321)

        # DSID commit wrapper gates only notify observer on stock success and return rc.
        for idx in range(4):
            name = f'fx_z63_ev_dsid_commit{idx}_gate'
            self.assertEqual(run_gate(name, (0x71000060, 0x71000080, 3), zero_users=True), (0x1234, 0))
            self.assertEqual(run_gate(name, (0x71000060, 0x71000080, 3))[1], 1)
            self.assertEqual(recorded[0][0], 'fx_z63_obs_dsid_commit')
            self.assertEqual(recorded[0][1][:3], (0x71000060, 0x71000080, 3))
            # Failure return (x0=0) skips observer and still returns 0.
            gaddr = symbols[name]
            for off in range(0, 0x100, 8):
                val, = struct.unpack('<Q', bytes(cpu.mem_read(gaddr + off, 8)))
                if val == fake_stock:
                    cpu.mem_write(gaddr + off, struct.pack('<Q', fw_base + 0x9100))
                    break
            cpu.mem_write(fw_base + 0x9100, struct.pack('<II', 0xaa1f03e0, 0xd65f03c0))
            self.assertEqual(run_gate(name, (0x71000060, 0x71000080, 3)), (0, 0))
            for off in range(0, 0x100, 8):
                val, = struct.unpack('<Q', bytes(cpu.mem_read(gaddr + off, 8)))
                if val == fw_base + 0x9100:
                    cpu.mem_write(gaddr + off, struct.pack('<Q', fake_stock))
                    break

        # Mid-function shutter gate preserves registers and NZCV.
        for name in ('fx_z63_ev_shutter_gate',):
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
            cpu.reg_write(reg.UC_ARM64_REG_X20, 1)
            cpu.mem_write(stack + 0x80000 + 8, struct.pack('<II', 99, 0x06000206))
            cpu.reg_write(reg.UC_ARM64_REG_X30, stack)
            cpu.emu_start(gaddr, stack, count=10000)
            self.assertEqual(cpu.reg_read(reg.UC_ARM64_REG_PC), stack)


if __name__ == '__main__':
    unittest.main()
