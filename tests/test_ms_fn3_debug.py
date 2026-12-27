"""Host and AArch64 PIE build verification for camera.controls.fn3.

Note: camera.debug.control moved to the thin v2 provider (z63_debug_control*.c),
covered by tests/test_z63_debug_control_host.py.
"""
from __future__ import annotations

import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'

CLANG_FALLBACK = Path(os.environ.get('FENESTRA_LLVM_BIN', '')) / 'clang.exe'
NM_FALLBACK = Path(os.environ.get('FENESTRA_LLVM_BIN', '')) / 'llvm-nm.exe'

MS_INCLUDES = [
    ROOT / 'include',
    ROOT / 'src',
    ROOT / 'src/platform/z63_c201',
    MS,
    MS / 'port_abi',
    MS / 'core',
]

HARNESS = r'''
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "fn3_addrs.h"
#include "port_fn3.h"

extern const FxZ63ModuleService fx_z63_fn3_service;

static int g_master_on = 1;
int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }

static uint8_t g_ram_buf[4096];
static uint32_t g_code_buf[64];
static uint64_t g_ram_base = UINT64_C(0xa00010000);
static uint64_t g_fn3_read_base = Z63_FN3_READ_MIN + 0x20000u;

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    if (at >= g_ram_base && at + bytes <= g_ram_base + sizeof(g_ram_buf))
        return (const volatile uint8_t *)(g_ram_buf + (at - g_ram_base));
    if (at >= g_fn3_read_base && at + bytes <= g_fn3_read_base + sizeof(g_code_buf))
        return (const volatile uint8_t *)((const uint8_t *)g_code_buf + (at - g_fn3_read_base));
    return 0;
}

/* --- Fn3 mock ops --- */
static int g_fn3_ready = 0;
static uint32_t g_fn3_settings[3] = {9u, 0u, 18u};
static uint32_t fail_key, writes, reject_undo;
static const uint32_t allowed_keys[] = {Z63_FN3_KEY_F2, Z63_FN3_KEY_F3, Z63_FN3_KEY_G2};
static uint32_t key_slot(uint32_t key) {
    for (uint32_t i = 0; i < 3; ++i) if (allowed_keys[i] == key) return i;
    assert(0 && "unknown setting reached the camera"); return 0;
}
static uint8_t g_fn3_cfg[64];
static uint32_t g_fn3_cfg_len = 0u;
static uint32_t g_fn3_code_writes = 0u;
static unsigned g_probes, g_cfg_loads;

static int fn3_mock_ready(void *ctx) { (void)ctx; return g_fn3_ready; }
static int fn3_mock_writable(void *ctx, uint64_t va, uint32_t bytes) {
    (void)ctx;
    ++g_probes;
    return fx_test_view(va, bytes) != 0;
}
static int32_t fn3_mock_write(void *ctx, uint64_t va, const void *data, uint32_t bytes) {
    (void)ctx;
    const volatile uint8_t *v = fx_test_view(va, bytes);
    if (!v) return -1;
    memcpy((void *)(uintptr_t)v, data, bytes);
    ++g_fn3_code_writes;
    return 0;
}
static int fn3_mock_cfg_load(void *ctx, uint8_t *out, uint32_t cap, uint32_t *out_bytes) {
    (void)ctx;
    ++g_cfg_loads;
    if (!g_fn3_cfg_len) return 1;
    if (g_fn3_cfg_len > cap) return -1;
    memcpy(out, g_fn3_cfg, g_fn3_cfg_len);
    *out_bytes = g_fn3_cfg_len;
    return 0;
}
static int fn3_mock_cfg_store(void *ctx, const uint8_t *data, uint32_t bytes, FxZ63Fn3SaveDiag *diag) {
    (void)ctx;
    memcpy(g_fn3_cfg, data, bytes);
    g_fn3_cfg_len = bytes;
    diag->step = 0u;
    diag->rc = 0u;
    diag->bytes = bytes;
    diag->age_ms = 123u;
    return 0;
}
static uint32_t fn3_mock_get(void *ctx, uint32_t key) {
    (void)ctx;
    return g_fn3_settings[key_slot(key)];
}
static uint32_t fn3_mock_set(void *ctx, uint32_t key, uint32_t value) {
    (void)ctx;
    ++writes;
    if (reject_undo && key == allowed_keys[0] && value == 9) return 0u;
    g_fn3_settings[key_slot(key)] = value;
    if (key == fail_key) { fail_key = 0; return 0; }
    return 1u;
}

static FxResult fn3_call(FxPlatformOwner *owner, uint32_t op, const void *data, uint32_t bytes, FxServiceReply *rep) {
    FxServiceRequest req;
    memset(&req, 0, sizeof(req));
    memset(rep, 0, sizeof(*rep));
    if (op == FX_Z63_FN3_REPORT_SIZE) rep->value[0] = rep->value[1] = UINT64_MAX;
    req.arg[2] = op;
    req.bytes = bytes;
    if (bytes) memcpy(req.data, data, bytes);
    return fx_z63_fn3_service.call(owner, op, &req, rep);
}

static void test_fn3(void) {
    FxPlatformOwner o1 = {.owner = 1u, .generation = 1u};
    FxPlatformOwner o2 = {.owner = 2u, .generation = 1u};
    FxServiceReply rep;

    fx_z63_fn3_test_reset();
    g_master_on = 1;
    g_fn3_ready = 0;
    g_fn3_cfg_len = 0u;
    g_fn3_code_writes = 0u;
    memset(g_code_buf, 0, sizeof(g_code_buf));
    g_code_buf[0] = 0x11223344u;
    g_code_buf[1] = 0x55667788u;

#ifdef TEST_FN3_WITH_SITES
    assert(fx_z63_fn3_sites_present() == 1u);
#else
    assert(fx_z63_fn3_sites_present() == 0u);
#endif

    /* Master off fails closed */
    g_master_on = 0;
    assert(fn3_call(&o1, FX_Z63_FN3_REPORT_SIZE, 0, 0u, &rep) == FX_INTERRUPTED);
    assert(!rep.value[0] && !rep.value[1]);
    g_master_on = 1;

    /* A missing site table cannot advertise a usable layout. */
#ifdef TEST_FN3_WITH_SITES
    assert(fn3_call(&o1, FX_Z63_FN3_REPORT_SIZE, 0, 0u, &rep) == FX_OK);
#else
    assert(fn3_call(&o1, FX_Z63_FN3_REPORT_SIZE, 0, 0u, &rep) == FX_CAPABILITY);
#endif
    assert(!rep.value[0] && !rep.value[1]);
    assert(fn3_call(&o1, FX_Z63_FN3_REPORT_SIZE, "x", 1u, &rep) == FX_ARGUMENT);
    assert(!rep.value[0] && !rep.value[1]);

    /* READ words */
    FxZ63Fn3Range rng = {.va = g_fn3_read_base, .count = 2u, .reserved = 0u};
    assert(fn3_call(&o1, FX_Z63_FN3_READ, &rng, sizeof(rng), &rep) == FX_OK);
    assert(rep.bytes == 8u);
    uint32_t w0 = 0u, w1 = 0u;
    memcpy(&w0, rep.data, 4u);
    memcpy(&w1, rep.data + 4u, 4u);
    assert(w0 == 0x11223344u && w1 == 0x55667788u);

    /* READ invalid alignment/count/unmapped */
    rng.va = g_fn3_read_base + 1u;
    assert(fn3_call(&o1, FX_Z63_FN3_READ, &rng, sizeof(rng), &rep) == FX_ARGUMENT);
    rng.va = Z63_FN3_READ_MIN + 0x100u;
    assert(fn3_call(&o1, FX_Z63_FN3_READ, &rng, sizeof(rng), &rep) == FX_STATE);

    /* BLOCK_STATE */
    uint8_t blk_req[16 + 8];
    FxZ63Fn3Block blk = {.va = g_fn3_read_base, .offset = 8u, .size = 8u};
    memcpy(blk_req, &blk, sizeof(blk));
    memset(blk_req + 16, 0, 8u);
    assert(fn3_call(&o1, FX_Z63_FN3_BLOCK_STATE, blk_req, sizeof(blk_req), &rep) == FX_OK);
    assert(rep.value[0] == 3u); /* zero | same */
    blk_req[16] = 0xAAu;
    assert(fn3_call(&o1, FX_Z63_FN3_BLOCK_STATE, blk_req, sizeof(blk_req), &rep) == FX_OK);
    assert(rep.value[0] == 1u); /* zero only */

    /* SET_REPORT + stop() clears report state */
    FxZ63Fn3ReportState rs = {.enabled = 1u, .latch = 1u, .reserved = {0u, 0u}};
#ifdef TEST_FN3_WITH_SITES
    assert(fn3_call(&o1, FX_Z63_FN3_SET_REPORT, &rs, sizeof(rs), &rep) == FX_OK);
    assert(fx_z63_fn3_report_slot()[0] == 1u && fx_z63_fn3_report_slot()[1] == 1u);
#else
    assert(fn3_call(&o1, FX_Z63_FN3_SET_REPORT, &rs, sizeof(rs), &rep) == FX_CAPABILITY);
    rs.enabled = 0u;
    assert(fn3_call(&o1, FX_Z63_FN3_SET_REPORT, &rs, sizeof(rs), &rep) == FX_CAPABILITY);
    rs.latch = 0u;
    assert(fn3_call(&o1, FX_Z63_FN3_SET_REPORT, &rs, sizeof(rs), &rep) == FX_OK);
    assert(!fx_z63_fn3_report_slot()[0] && !fx_z63_fn3_report_slot()[1]);
#endif
    rs.enabled = 2u;
    assert(fn3_call(&o1, FX_Z63_FN3_SET_REPORT, &rs, sizeof(rs), &rep) == FX_ARGUMENT);

    /* PUBLISH_STATUS updates save_diag */
    FxZ63Fn3Status st;
    memset(&st, 0, sizeof(st));
    st.state = 2;
    st.applied = 1u;
    st.diag_step = 7u;
    st.diag_rc = 0x12u;
    st.diag_bytes = 24u;
#ifndef TEST_FN3_WITH_SITES
    assert(fn3_call(&o1, FX_Z63_FN3_PUBLISH_STATUS, &st, sizeof(st), &rep) == FX_CAPABILITY);
    st.applied = 0u;
    assert(fn3_call(&o1, FX_Z63_FN3_PUBLISH_STATUS, &st, sizeof(st), &rep) == FX_CAPABILITY);
    st.state = -1;
#endif
    assert(fn3_call(&o1, FX_Z63_FN3_PUBLISH_STATUS, &st, sizeof(st), &rep) == FX_OK);
    FxZ63Fn3Status snap;
    fx_z63_fn3_status_snapshot(&snap);
    assert(snap.state == st.state && snap.applied == st.applied);
    assert(fx_z63_fn3_save_diag()->step == 7u);
    assert(fx_z63_fn3_save_diag()->rc == 0x12u);
    assert(fx_z63_fn3_save_diag()->bytes == 24u);

    /* Unwired ops fail closed */
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_LOAD, 0, 0u, &rep) == FX_STATE);
    const FxZ63Fn3Ops ops = {
        .app_ready = fn3_mock_ready,
        .code_writable = fn3_mock_writable,
        .code_write = fn3_mock_write,
        .cfg_load = fn3_mock_cfg_load,
        .cfg_store = fn3_mock_cfg_store,
        .setting_get = fn3_mock_get,
        .setting_set = fn3_mock_set,
    };
    fx_z63_fn3_set_ops(&ops);
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_LOAD, 0, 0u, &rep) == FX_STATE);
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_STORE, "1", 1u, &rep) == FX_STATE);
    assert(!g_cfg_loads && !g_fn3_cfg_len);
    g_fn3_ready = 1;
    rng.va = g_fn3_read_base + 16u;
    rng.count = 4u;
#ifdef TEST_FN3_WITH_SITES
    assert(fn3_call(&o1, FX_Z63_FN3_CODE_WRITABLE, &rng, sizeof(rng), &rep) == FX_OK);
    assert(g_probes == 1u);
#else
    assert(fn3_call(&o1, FX_Z63_FN3_CODE_WRITABLE, &rng, sizeof(rng), &rep) == FX_CAPABILITY);
    assert(!g_probes);
#endif
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_LOAD, 0, 0u, &rep) == FX_EMPTY);
    const uint8_t cfg_data[4] = {1u, 2u, 3u, 4u};
#ifdef TEST_FN3_WITH_SITES
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_STORE, cfg_data, sizeof(cfg_data), &rep) == FX_OK);
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_LOAD, 0, 0u, &rep) == FX_OK);
    assert(rep.bytes == 4u && memcmp(rep.data, cfg_data, 4u) == 0);
#else
    assert(fn3_call(&o1, FX_Z63_FN3_CFG_STORE, cfg_data, sizeof(cfg_data), &rep) == FX_CAPABILITY);
    assert(!g_fn3_cfg_len);
#endif

    uint32_t keys[3] = {Z63_FN3_KEY_F2, Z63_FN3_KEY_F3, Z63_FN3_KEY_G2};
    keys[0] = 1u;
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_GET, keys, sizeof(keys), &rep) == FX_ARGUMENT);
    keys[0] = allowed_keys[0];
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_GET, keys, sizeof(keys), &rep) == FX_OK);
    assert(rep.value[0] == 9u && rep.value[1] == 0u && rep.value[2] == 18u);
    FxZ63Fn3Setting sets[3] = {{keys[0], 4u}, {keys[1], 24u}, {keys[2], 34u}};
#ifdef TEST_FN3_WITH_SITES
    sets[1].key = keys[2];
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_ARGUMENT);
    sets[1].key = keys[1];
    sets[2].value = 24;
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_ARGUMENT);
    sets[2].value = 34;
    assert(writes == 0);
    fail_key = keys[1];
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_IO);
    assert(writes == 4 && g_fn3_settings[0] == 9 && g_fn3_settings[1] == 0 && g_fn3_settings[2] == 18);
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_GET, keys, sizeof(keys), &rep) == FX_OK);
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_OK);
    assert(fn3_call(&o2, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_BUSY);
    FxPlatformOwner next = {.owner = 1u, .generation = 2u};
    assert(fn3_call(&next, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_BUSY);
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_GET, keys, sizeof(keys), &rep) == FX_OK);
    assert(rep.value[0] == 4u && rep.value[1] == 24u && rep.value[2] == 34u);
#else
    assert(fn3_call(&o1, FX_Z63_FN3_SETTINGS_SET, sets, sizeof(sets), &rep) == FX_CAPABILITY);
    assert(g_fn3_settings[0] == 9u && g_fn3_settings[1] == 0u && g_fn3_settings[2] == 18u);
#endif

    /* Layout-gated ops */
    uint8_t cw[16 + 4];
    uint64_t cw_va = g_fn3_read_base + 16u;
    uint32_t cw_len = 4u, cw_rsv = 0u, cw_val = 0xDEADBEEFu;
    memcpy(cw, &cw_va, 8u);
    memcpy(cw + 8, &cw_len, 4u);
    memcpy(cw + 12, &cw_rsv, 4u);
    memcpy(cw + 16, &cw_val, 4u);
    FxZ63Fn3Word sw = {.va = g_ram_base, .value = 0x22222222u, .reserved = 0u};
    FxZ63Fn3Patch pt = {.va = (uint32_t)(g_fn3_read_base + 20u), .expected = 0x11111111u, .target = 0x99999999u};
#ifdef TEST_FN3_WITH_SITES
    assert(fn3_call(&o1, FX_Z63_FN3_CODE_WRITE, cw, sizeof(cw), &rep) == FX_OK);
    assert(g_code_buf[4] == 0xDEADBEEFu);
    uint32_t stock_ram = 0x12345678u;
    memcpy(g_ram_buf, &stock_ram, 4u);
    assert(fn3_call(&o1, FX_Z63_FN3_STORE_WORDS, &sw, sizeof(sw), &rep) == FX_OK);
    uint32_t cur_ram = 0u;
    memcpy(&cur_ram, g_ram_buf, 4u);
    assert(cur_ram == 0x22222222u);
    /* Foreign owner rejected */
    assert(fn3_call(&o2, FX_Z63_FN3_STORE_WORDS, &sw, sizeof(sw), &rep) == FX_BUSY);
    /* Preimage stale check */
    g_code_buf[5] = 0xBAD0BAD0u;
    assert(fn3_call(&o1, FX_Z63_FN3_PATCH_MANY, &pt, sizeof(pt), &rep) == FX_STALE);
    g_code_buf[5] = 0x11111111u;
    assert(fn3_call(&o1, FX_Z63_FN3_PATCH_MANY, &pt, sizeof(pt), &rep) == FX_OK);
    assert(g_code_buf[5] == 0x99999999u);
    assert(g_fn3_code_writes == 2u);
    /* stop() restores code site first, then RAM word, and clears report slot */
    g_fn3_settings[2] = 0; /* An external reassignment must survive stop. */
    reject_undo = 1;
    fx_z63_fn3_service.stop();
    assert(!fx_z63_fn3_report_slot()[0] && g_fn3_settings[0] == 4 && g_fn3_settings[1] == 0);
    reject_undo = 0;
    fx_z63_fn3_service.stop();
    assert(g_fn3_settings[0] == 9 && g_fn3_settings[1] == 0 && g_fn3_settings[2] == 0);
    assert(g_fn3_code_writes == 3u);
    assert(g_code_buf[5] == 0x11111111u);
    memcpy(&cur_ram, g_ram_buf, 4u);
    assert(cur_ram == stock_ram);
    assert(fx_z63_fn3_report_slot()[0] == 0u && fx_z63_fn3_report_slot()[1] == 0u);
#else
    (void)o2;
    assert(fn3_call(&o1, FX_Z63_FN3_CODE_WRITE, cw, sizeof(cw), &rep) == FX_CAPABILITY);
    assert(fn3_call(&o1, FX_Z63_FN3_STORE_WORDS, &sw, sizeof(sw), &rep) == FX_CAPABILITY);
    assert(fn3_call(&o1, FX_Z63_FN3_PATCH_MANY, &pt, sizeof(pt), &rep) == FX_CAPABILITY);
    rng.va = Z63_FN3_REPORT_CAVE;
    assert(fn3_call(&o1, FX_Z63_FN3_INSTALL_REPORT, &rng, sizeof(rng), &rep) == FX_CAPABILITY);
    assert(g_fn3_code_writes == 0u && writes == 0u);
    fx_z63_fn3_service.stop();
    assert(fx_z63_fn3_report_slot()[0] == 0u && fx_z63_fn3_report_slot()[1] == 0u);
#endif
    fx_z63_fn3_status_snapshot(&snap);
    assert(!snap.applied && !snap.state && !snap.cfg_ready);
    puts("PASS fn3");
}

int main(void) {
    test_fn3();
    return 0;
}
'''


def _tool(name: str, fallback: Path) -> str | None:
    found = shutil.which(name)
    if found:
        return found
    return str(fallback) if fallback.exists() else None


class Fn3AndDebugControlTests(unittest.TestCase):
    def test_r_arch_11_and_no_committed_fn3_sites(self) -> None:
        raw_addr = re.compile(r'\b0x(?:4[0-9a-fA-F]{7}|a0[0-9a-fA-F]{7})\b')
        for rel in (
            'fn3_svc.c',
            'fn3_ops.c',
            'fn3_settings.c',
            'fn3_legacy.h',
            'fn3_internal.h',
            'fn3_gates.S',
            'port_abi/port_fn3.h',
        ):
            text = (MS / rel).read_text(encoding='utf-8')
            hits = raw_addr.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {rel}: {hits}')
        self.assertFalse((MS / 'fn3_sites.h').exists(), 'fn3_sites.h must not be committed')
        fn3_src = (MS / 'fn3_svc.c').read_text(encoding='utf-8')
        self.assertIn('__has_include("fn3_sites.h")', fn3_src)
        gates_src = (MS / 'fn3_gates.S').read_text(encoding='utf-8')
        self.assertIn('.quad   Z63_FN3_REPORT_CONSUME', gates_src)

    def test_aarch64_pie_freestanding_compile_and_symbols(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        nm = _tool('llvm-nm', NM_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            objs = []
            for rel, is_c in (
                ('fn3_svc.c', True),
                ('fn3_ops.c', True),
                ('fn3_settings.c', True),
                ('fn3_gates.S', False),
            ):
                out = Path(tmp) / f'{Path(rel).name}.o'
                flags = [
                    '-target', 'aarch64-none-elf',
                    '-fPIE', '-ffreestanding', '-DFX_FREESTANDING',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                ]
                if is_c:
                    flags += ['-std=c11', '-fvisibility=hidden', '-fno-builtin',
                              '-mgeneral-regs-only', '-Wconversion', '-Wshadow']
                cmd = [cc, *flags, *(f'-I{p}' for p in MS_INCLUDES), '-c', str(MS / rel), '-o', str(out)]
                res = subprocess.run(cmd, capture_output=True, text=True)
                self.assertEqual(res.returncode, 0, f'{rel} failed:\n{res.stderr}')
                objs.append(out)
            if nm:
                syms = subprocess.run([nm, '--defined-only', *(str(o) for o in objs)],
                                      capture_output=True, text=True, check=True).stdout
                for sym in (
                    'fx_z63_fn3_service',
                    'fx_z63_fn3_set_ops',
                    'fx_z63_fn3_save_diag',
                    'fx_z63_fn3_status_snapshot',
                    'fx_z63_fn3_sites_present',
                    'fx_z63_fn3_report_slot',
                    'fx_z63_fn3_report',
                    'fx_z63_fn3_report_consume',
                    'fx_z63_fn3_report_end',
                ):
                    self.assertIn(f' {sym}', syms, f'missing exported symbol {sym}')

    def test_host_fail_closed_without_fn3_sites(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                *(f'-I{p}' for p in MS_INCLUDES),
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/sha256.c'),
                str(MS / 'fn3_svc.c'),
                str(MS / 'fn3_ops.c'),
                str(MS / 'fn3_settings.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'host compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'host test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS fn3', run.stdout)

    def test_host_fn3_with_synthetic_sites(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            syn = Path(tmp) / 'fn3_sites.h'
            syn.write_text(
                '#include <stdint.h>\n'
                'static const FxZ63Fn3Site fn3_sites[] = {\n'
                '    {0x40020014u, 0x11111111u, 0x99999999u},\n'
                '};\n'
                'static const struct { uint64_t va; uint32_t stock, target; } fn3_page_words[] = {\n'
                '    {0xa00010000ull, 0x12345678u, 0x22222222u},\n'
                '};\n'
                'static const struct { uint32_t va, bytes; } fn3_blobs[] = {\n'
                '    {0x40020010u, 16u},\n'
                '};\n'
                '#define FN3_REPORT_SITE 0x416f6000u\n',
                encoding='utf-8',
            )
            src = Path(tmp) / 'harness.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('harness_sites.exe' if os.name == 'nt' else 'harness_sites')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                '-DTEST_FN3_WITH_SITES=1',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tmp}',
                *(f'-I{p}' for p in MS_INCLUDES),
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/sha256.c'),
                str(MS / 'fn3_svc.c'),
                str(MS / 'fn3_ops.c'),
                str(MS / 'fn3_settings.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'host compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'host test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS fn3', run.stdout)


if __name__ == '__main__':
    unittest.main()
