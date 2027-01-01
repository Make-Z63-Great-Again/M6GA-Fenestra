"""Host unit tests for Milestone 2B Z6III module_services dispatcher & 8 services."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "port_language.h"
#include "port_grid.h"
#include "port_wav_shutter.h"
#include "port_orientation.h"
#include "port_power_status.h"
#include "port_highlight_metering.h"
#include "port_subjects.h"
#include "port_subject_prefer.h"
#include "ms_addrs.h"

static int g_master_on = 1;
static uint8_t g_fake_mem[16384];
static uint32_t g_lang_prop = 0u, g_lang_locale = 0u;
static uint8_t g_grid_mode = 0u;
static uint32_t g_power_rec[35];

int fx_z63_port_master_on(void) { return g_master_on; }
int fx_z63_app_ready(void) { return 1; }
FxResult fx_platform_module_range(FxPlatformOwner *o, uint64_t a, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)b; (void)w; return FX_OK;
}
FxResult fx_platform_module_transfer(FxPlatformOwner *o, uint64_t a, void *d, uint32_t b, uint32_t w) {
    (void)o; (void)a; (void)d; (void)b; (void)w; return FX_OK;
}
uint64_t fx_test_ticks(void) { return 24000000u; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == Z63_LANG_PROP_ADDR) return (const volatile uint8_t *)&g_lang_prop;
    if (at == Z63_LANG_LOCALE_ADDR) return (const volatile uint8_t *)&g_lang_locale;
    if (at == Z63_GRID_MODE_ADDR) return (const volatile uint8_t *)&g_grid_mode;
    if (at == Z63_POWER_RECORD_ADDR) return (const volatile uint8_t *)g_power_rec;
    /* Route check bytes: return non-stock branch word (b -> 0x14000000) */
    g_fake_mem[0] = 0x00; g_fake_mem[1] = 0x00; g_fake_mem[2] = 0x00; g_fake_mem[3] = 0x14;
    return g_fake_mem;
}

extern uint32_t fx_shutter_split_single;
extern uint32_t fx_lang_unlock_active;
extern uint32_t fx_z63_grid_property(uint32_t id);

static FxNamedBinding make_b(uint32_t id) {
    FxNamedBinding b;
    memset(&b, 0, sizeof(b));
    b.bytes = id;
    return b;
}

int main(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q; FxServiceReply a;
    uint64_t cookie = 0u, cookie2 = 0u;

    /* 1. Master switch gating */
    FxNamedBinding b_lang = make_b(FX_Z63_MS_LANGUAGE);
    g_master_on = 0;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 1u, &cookie, 0, 0) == FX_INTERRUPTED);
    g_master_on = 1;

    /* 2. Single-user lease + language unlock + stop rollback */
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 1u, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 2u, &cookie2, 0, 0) == FX_BUSY);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    LanguageSet ls = {LANG_PRESET_ZHCN, 0u};
    q.arg[2] = LANG_SET; q.bytes = sizeof(ls); memcpy(q.data, &ls, sizeof(ls));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_lang, &own, 1u, &cookie, &q, &a) == FX_OK);
    assert(fx_lang_unlock_active == 1u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b_lang, &own, 1u, &cookie, 0, 0) == FX_OK);
    assert(fx_lang_unlock_active == 0u);
    /* Second user can attach cleanly after detach; verify LANG_SET_CUSTOM validation & rollback */
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_lang, &own, 2u, &cookie2, 0, 0) == FX_OK);
    uint32_t orig_prop = g_lang_prop, orig_loc = g_lang_locale;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    LanguageCustom bad_c = {0x40u, 0u};
    q.arg[2] = LANG_SET_CUSTOM; q.bytes = sizeof(bad_c); memcpy(q.data, &bad_c, sizeof(bad_c));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_lang, &own, 2u, &cookie2, &q, &a) == FX_ARGUMENT);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    LanguageCustom good_c = {0x08u, 3u};
    q.arg[2] = LANG_SET_CUSTOM; q.bytes = sizeof(good_c); memcpy(q.data, &good_c, sizeof(good_c));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_lang, &own, 2u, &cookie2, &q, &a) == FX_OK);
    LanguageStatus st;
    assert(a.bytes == sizeof(st));
    memcpy(&st, a.data, sizeof(st));
    assert(st.preset == LANG_PRESET_CUSTOM && st.unlocked == 1u && st.prop == 0x08u && st.locale == 3u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_PANIC, &b_lang, &own, 2u, &cookie2, 0, 0) == FX_OK);
    assert(fx_lang_unlock_active == 0u && g_lang_prop == orig_prop && g_lang_locale == orig_loc);

    /* 3. Grid override + native unlock (GRID_SET_UNLOCK) + stop rollback */
    FxNamedBinding b_grid = make_b(FX_Z63_MS_GRID);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_grid, &own, 3u, &cookie, 0, 0) == FX_OK);
    memset(&q, 0, sizeof(q));
    GridSet gs = {5u, 3u};
    q.arg[2] = GRID_SET; q.bytes = sizeof(gs); memcpy(q.data, &gs, sizeof(gs));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_grid, &own, 3u, &cookie, &q, &a) == FX_OK);
    assert(fx_z63_grid_property(0x2001801u) == 5u);
    g_grid_mode = 1u;
    assert(fx_z63_grid_property(0x2001869u) == 3u);
    g_grid_mode = 0u;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    GridUnlock gu = {1u, 2u, 4u, 0u}; /* photo 2.35:1 (ext), video 5:4 (ext) */
    q.arg[2] = GRID_SET_UNLOCK; q.bytes = sizeof(gu); memcpy(q.data, &gu, sizeof(gu));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_grid, &own, 3u, &cookie, &q, &a) == FX_OK);
    GridStatus gst;
    assert(a.bytes == sizeof(gst));
    memcpy(&gst, a.data, sizeof(gst));
    assert(gst.unlocked == 1u && gst.photo == 2u && gst.video == 4u);
    assert(fx_z63_grid_property(0x2001801u) == 2u);
    g_grid_mode = 1u;
    assert(fx_z63_grid_property(0x2001869u) == 4u);
    g_grid_mode = 0u;
    /* Select stock grid (0 = 3x3) from menu: property returns stock (0), status reflects 0 */
    extern void fx_grid_select_from_menu(uint32_t mode, uint32_t value);
    fx_grid_select_from_menu(0u, 0u);
    assert(fx_z63_grid_property(0x2001801u) == 0u);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = GRID_STATUS;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_grid, &own, 3u, &cookie, &q, &a) == FX_OK);
    memcpy(&gst, a.data, sizeof(gst));
    assert(gst.unlocked == 1u && gst.photo == 0u && gst.video == 4u);
    fx_z63_module_services_stop_all();
    assert(fx_z63_grid_property(0x2001801u) == 0u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_grid, &own, 3u, &cookie, 0, 0) == FX_OK);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = GRID_STATUS;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_grid, &own, 3u, &cookie, &q, &a) == FX_OK);
    memcpy(&gst, a.data, sizeof(gst));
    assert(gst.unlocked == 0u && gst.photo == GRID_OFF && gst.video == GRID_OFF);
    fx_z63_module_services_stop_all();

    /* 4. Power status shared service */
    FxNamedBinding b_pwr = make_b(FX_Z63_MS_POWER_STATUS);
    memset(g_power_rec, 0, sizeof(g_power_rec));
    g_power_rec[0] = 1u; g_power_rec[1] = 1u; g_power_rec[0x34 / 4] = 88u; g_power_rec[0x20 / 4] = 1u;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b_pwr, &own, 4u, &cookie, 0, 0) == FX_OK);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = PORT_POWER_READ;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_pwr, &own, 4u, &cookie, &q, &a) == FX_OK);
    assert(a.bytes >= sizeof(PortPowerInfo));
    PortPowerInfo ps; memcpy(&ps, a.data, sizeof(ps));
    assert(ps.source == PORT_POWER_BATTERY && ps.percent == 88u && (ps.flags & PORT_POWER_EXHAUSTED) == 0u);
    PortPowerFloor floor = {20u, 0u};
    q.arg[2] = PORT_POWER_FLOOR; q.bytes = sizeof(floor); memcpy(q.data, &floor, sizeof(floor));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_pwr, &own, 4u, &cookie, &q, &a) == FX_OK);
    fx_z63_module_services_stop_all();
    q.arg[2] = PORT_POWER_READ; q.bytes = 0u;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &b_pwr, &own, 4u, &cookie, &q, &a) == FX_OK);
    memcpy(&ps, a.data, sizeof(ps));
    assert(ps.floor == 0u);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b_pwr, &own, 4u, &cookie, 0, 0) == FX_OK);

    /* 5. Shutter sound, orientation, highlight, af_subjects, af_prefer attach/detach sanity */
    uint32_t rest[] = {FX_Z63_MS_SHUTTER_SOUND, FX_Z63_MS_ORIENTATION, FX_Z63_MS_HIGHLIGHT, FX_Z63_MS_AF_SUBJECTS, FX_Z63_MS_AF_PREFER};
    for (uint32_t i = 0u; i < 5u; ++i) {
        FxNamedBinding b = make_b(rest[i]);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b, &own, 10u + i, &cookie, 0, 0) == FX_OK);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b, &own, 10u + i, &cookie, 0, 0) == FX_OK);
    }

    /* Independent read leases for facereg and af_overlay. */
    FxNamedBinding af = make_b(FX_Z63_MS_AF_SUBJECTS);
    FxPlatformOwner second = {.owner = 2u, .generation = 1u};
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &af, &own, 21, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &af, &second, 22, &cookie2, 0, 0) == FX_OK);
    SubjectsBuffer buf = {0, sizeof(Subject), 0};
    q = (FxServiceRequest){.bytes = sizeof(buf)};
    q.arg[2] = SUBJECTS_LOOK;
    memcpy(q.data, &buf, sizeof(buf));
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &af, &own, 21, &cookie, &q, &a) == FX_OK);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &af, &second, 21, &cookie, &q, &a) == FX_STALE);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &af, &own, 21, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &af, &own, 21, &cookie, &q, &a) == FX_STALE);
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &af, &second, 22, &cookie2, &q, &a) == FX_OK);
    second.generation++;
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &af, &second, 22, &cookie2, &q, &a) == FX_STALE);
    second.generation--;
    fx_z63_module_services_stop_all();
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_CALL, &af, &second, 22, &cookie2, &q, &a) == FX_STALE);

    printf("Z63 MILESTONE 2B HOST TESTS PASS\n");
    return 0;
}
'''


class Z63Milestone2BHostTests(unittest.TestCase):
    def test_module_services_dispatch_and_rollback(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            stubs = (ROOT / 'tests/z63_extra_service_stubs.h').read_text(encoding='utf-8')
            src.write_text(HARNESS + stubs, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
            from tests.test_z63_milestone3a_host import ALL_MS_SOURCES, MS_INCLUDES
            sources = [str(src), str(ROOT / 'src/memory.c'), *(str(MS / s) for s in ALL_MS_SOURCES)]
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                *(f'-I{p}' for p in MS_INCLUDES),
                *sources, '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)

    def test_z63_features_merge_binding_and_first_boot_tick(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        from tests.test_z63_milestone2_host import STUB_PROFILE
        features_harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/platform/z63_c201/z63_features.h"

#include "core/power_status.h"
#include "ms_addrs.h"

static FxNamedBinding g_base_bindings[3];
static FxPortState st;
static FxSharedAccounts accounts;
void *fx_port_map_allocate(void *ctx, uint32_t n) { (void)ctx; return calloc(1u, n); }
void fx_port_map_release(void *ctx, void *p) { (void)ctx; free(p); }
FxSharedAccounts *fx_port_core_accounts(FxPortState *s) { (void)s; return &accounts; }
FxCapacityRegistry *fx_port_core_capacity(FxPortState *s) { (void)s; return 0; }
FxNativeUiDispatch *fx_port_core_ui_dispatch(FxPortState *s) { (void)s; return 0; }
FxResult fx_ui_dispatch_register(FxNativeUiDispatch *d, FxPlatformOwner *o) { (void)d; (void)o; return FX_OK; }
FxResult fx_port_services_init(FxPortServices *s, uint32_t i, uint32_t g, uint32_t c) {
    (void)s; (void)i; (void)g; (void)c; return FX_STATE;
}
static FxPtp g_ptp;
static int g_ptp_enable_calls;
static int g_ptp_last_on;
static uint32_t power[35], opens, writes, closes;
static int ready;
FxPortState *fx_port_state(void) { return &st; }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return &g_ptp; }
int fx_port_menu_ptp_active(void) { return 1; }
void fx_ptp_enable(FxPtp *p, int on) {
    (void)p;
    ++g_ptp_enable_calls;
    g_ptp_last_on = on;
    atomic_store(&g_ptp.enabled, on ? 1u : 0u);
}
int fx_z63_app_ready(void) { return ready; }
uint32_t fx_z63_gate_lookup_code(struct FxZ63FeatureState *state, const char *id) {
    (void)state; (void)id; return 0u;
}
int fx_z63_gate_get_feature(FxZ63FeatureState *state, uint32_t id) {
    (void)state; (void)id; return 0;
}
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    assert(at == Z63_POWER_RECORD_ADDR && bytes == sizeof(power));
    return (const volatile uint8_t *)power;
}
int32_t test_card_open(const char *p, uint32_t flags, uint32_t attr) {
    assert(p && ready && !attr);
    ++opens;
    return flags ? 8 : 9;
}
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    assert(fd == 9); memset(buf, 0, n); *done = n; return 0;
}
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x) {
    assert(fd == 8 && buf && !x); ++writes; *done = n; return 0;
}
uint32_t test_card_close(int32_t fd) { (void)fd; ++closes; return 0; }

static PortPowerInfo power_call(uint64_t token, uint32_t op, uint32_t floor) {
    FxServiceRequest q = {0};
    FxServiceReply a;
    q.arg[2] = op;
    if (op == PORT_POWER_FLOOR) {
        PortPowerFloor f = {floor, 0u};
        q.bytes = sizeof(f); memcpy(q.data, &f, sizeof(f));
    }
    assert(power_status_call(token, op, &q, &a) == FX_OK);
    PortPowerInfo info;
    assert(a.bytes == sizeof(info)); memcpy(&info, a.data, sizeof(info));
    return info;
}

static void test_power_writes(FxPlatformOwner *owner) {
    const FxNamedBinding *b = fx_platform_find(owner, "camera.card.open");
    assert(b && b->kind == FX_BIND_FUNCTION && b->abi == FX_CALL_U64_8);
    assert(g_base_bindings[2].address == (uintptr_t)test_card_open);
    int32_t (*open_file)(const char *, uint32_t, uint32_t) = (void *)(uintptr_t)b->address;
    const char *media = "A:\\DCIM\\100NV\\SIDE.TMP";
    FxServiceRequest q = {0};
    FxServiceReply a;
    uint64_t cookie = 1u;
    FxZ63CardConfigRecord cfg = {.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN, .bytes = FX_Z63_CARD_CONFIG_RECORD_BYTES};
    q.arg[2] = FX_Z63_CARD_CONFIG_WRITE;
    q.bytes = sizeof(cfg); memcpy(q.data, &cfg, sizeof(cfg));
    assert(open_file(media, 0x301u, 0u) < 0);
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, owner, 1u, &cookie, &q, &a) == FX_INTERRUPTED);
    assert(!opens);
    ready = 1;
    power[0] = power[1] = 1u;
    power[0x34/4] = 19u;
    assert(open_file(media, 0x301u, 0u) == 8);
    assert(power_status_attach(1u) == FX_OK);
    assert(power_call(1u, PORT_POWER_FLOOR, 20u).flags == PORT_POWER_HOLD_FILES);
    assert(open_file(media, 0x101u, 0u) < 0 && open_file(media, 0x301u, 0u) < 0);
    assert(open_file(media, 0x102u, 0u) < 0 && opens == 1u);
    assert(open_file(media, 0u, 0u) == 9);
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, owner, 1u, &cookie, &q, &a) == FX_OK);
    assert(opens == 3u && writes == 1u && closes == 1u);
    power[0x20/4] = 5u;
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, owner, 1u, &cookie, &q, &a) == FX_INTERRUPTED);
    assert(opens == 3u && writes == 1u && closes == 1u);
    q.arg[2] = FX_Z63_CARD_CONFIG_READ;
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, owner, 1u, &cookie, &q, &a) == FX_OK);
    assert(power_call(1u, PORT_POWER_READ, 0u).refused == 4u);
    power[0x20/4] = 1u;
    power[0x34/4] = 20u;
    assert(open_file(media, 0x301u, 0u) == 8);
    assert(power_status_attach(2u) == FX_OK);
    assert(power_call(2u, PORT_POWER_FLOOR, 30u).floor == 30u);
    assert(open_file(media, 0x301u, 0u) < 0);
    power[1] = 3u; assert(open_file(media, 0x301u, 0u) == 8);
    power[1] = 0u; assert(open_file(media, 0x301u, 0u) == 8);
    power[1] = 1u;
    power_status_detach(2u);
    assert(open_file(media, 0x301u, 0u) == 8);
    assert(power_call(1u, PORT_POWER_READ, 0u).refused == 5u);
    power_status_detach(1u);
    power[0x34/4] = 1u;
    assert(open_file(media, 0x301u, 0u) == 8);
    fx_port_media_lost = 1u;
    assert(open_file(media, 0x301u, 0u) < 0 && open_file(media, 0u, 0u) < 0);
    fx_port_media_lost = 0u;
}
static FxPlatform g_base_platform;
static FxStartupService g_startup;
static uint32_t g_last_startup_cmd;
_Atomic uint32_t fx_port_media_lost;
static int dir_opens, dir_closes;
uint32_t test_card_dir_open(const char *path, int32_t *fd) {
    assert(strstr(path, "PLUGINS"));
    ++dir_opens;
    *fd = 7;
    fx_port_media_lost = 1u;
    return 0u;
}
uint32_t test_card_dir_close(int32_t fd) { (void)fd; ++dir_closes; return 0u; }

/* The media guard also enables the resume entry point, unused by this test. */
_Atomic uint32_t fx_card_port_phase;
static unsigned mounted, gate_writes;
int fx_card_port_card_mounted(void) { return mounted; }
FxCardMountState fx_card_port_boot_status(void) { return ready && mounted ? FX_CARD_MOUNT_READY : FX_CARD_MOUNT_PENDING; }
void fx_z63_set_loader_exited(uint32_t v) { (void)v; }
void fx_startup_init_profile(FxStartup *s, int a, uint32_t id) { (void)s; (void)a; (void)id; }
void fx_card_port_cancel_shutdown(void) {}
FxWorkerWait *fx_port_core_loader_wait(FxPortState *s) { (void)s; return 0; }
void fx_worker_wait_signal(void *w) { (void)w; }

const FxPlatform *fx_platform_target(void) { return &g_base_platform; }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
void fx_port_refresh_core(FxPortState *s) { (void)s; }
static unsigned setup_calls;
void fx_port_try_install_menu(void) { ++setup_calls; }
FxResult fx_startup_service_request(FxStartupService *st, uint32_t cmd) {
    g_last_startup_cmd = cmd;
    atomic_store(&st->command, cmd);
    return FX_OK;
}
void fx_z63_gate_init(FxZ63FeatureState *fs) {
    memset(&fs->gate, 0, sizeof(fs->gate));
    atomic_store(&fs->gate.master_on, 1u);
}
void fx_z63_font_init(FxZ63FeatureState *fs) { (void)fs; }
void fx_z63_menu_svc_init(FxZ63FeatureState *fs) { (void)fs; }
void fx_z63_menu_svc_free(FxZ63FeatureState *fs) { (void)fs; }
int fx_z63_debug_ctrl_init(FxZ63FeatureState *fs) { (void)fs; return 1; }
void fx_z63_debug_ctrl_free(FxPortState *s, FxZ63FeatureState *fs) { (void)s; (void)fs; }
void fx_z63_debug_ctrl_shutdown(FxPortState *s) { (void)s; }
int fx_z63_debug_ctrl_quiesced(FxPortState *s) { (void)s; return 1; }
void fx_z63_debug_ctrl_on_disconnect(FxPortState *s) { (void)s; }
void fx_z63_debug_ctrl_on_revoke(FxPortState *s) { (void)s; }
void fx_z63_debug_ctrl_on_tick(FxPortState *s, uint64_t sess, uint32_t gen, int en) { (void)s; (void)sess; (void)gen; (void)en; }
uint32_t fx_z63_debug_ctrl_backend_extra(FxPortState *s, uint16_t op, const uint8_t *in, uint32_t b, uint8_t *out, uint32_t *c, int *h) { (void)s; (void)op; (void)in; (void)b; (void)out; (void)c; (void)h; return 0u; }
int fx_z63_debug_ctrl_owns_queued(FxPortState *s, FxPtp *p) { (void)s; (void)p; return 0; }
FxResult fx_z63_debug_ctrl_resource(void *c, uint32_t op, const FxNamedBinding *b, FxPlatformOwner *o, uint64_t t, uint64_t *ck, const FxServiceRequest *q, FxServiceReply *a) {
    (void)c; (void)op; (void)b; (void)o; (void)t; (void)ck; (void)q; (void)a; return FX_OK;
}
static unsigned gate_reads;
void fx_z63_gate_boot_from_card(FxPortState *s) { ++gate_reads; atomic_store(&fx_z63_fs(s)->gate.booted, 1u); }
int fx_z63_gate_save_to_card(FxPortState *s) {
    ++gate_writes;
    atomic_store(&fx_z63_fs(s)->gate.dirty, 0u);
    return 0;
}
static int font_calls, video_calls, photo_calls;
void fx_z63_refresh_pending_menu(FxPortState *s) { (void)s; }
int fx_z63_prepare_menu_page(FxPortState *s, FxNativePage *p) { (void)s; (void)p; return 0; }
void fx_z63_font_autoload(FxPortState *s) { ++font_calls; fx_z63_fs(s)->font.autoload_done = 1; }
void fx_z63_font_stage_asset(FxPortState *s, struct FxBootPkg *pkg) { (void)s; (void)pkg; }
void fx_z63_font_detach(FxPortState *s) { (void)s; }
void fx_z63_module_services_stop_all(void) {}
void fx_z63_rewrite_resume(void) {}
void fx_z63_module_services_tick(void) {}
static uint32_t r3d_ticks, nr_ticks, pt_ticks;
void fx_z63_photo_tools_tick(void) { ++pt_ticks; }
void fx_z63_nlog_nr_tick(void) { ++nr_ticks; }
void fx_z63_r3d_ne_tick(void) { ++r3d_ticks; }
void fx_z63_opengate_init(FxZ63FeatureState *fs) { assert(fs); }
void fx_z63_opengate_tick(void) {}
void fx_z63_bind_core_menu_help(FxPortState *s) { (void)s; }
int fx_z63_video_native_init(void) { ++video_calls; return 1; }
static int imenu_calls;
int fx_z63_imenu_init(void) { return ++imenu_calls == 51; }
int fx_z63_photo_native_init(const void *cfg, const void *ops) { (void)cfg; (void)ops; return ++photo_calls > 1; }
int fx_z63_monitor_native_init(const void *ops) { (void)ops; return 0; }
int fx_z63_monitor_page_active(uint64_t w) { (void)w; return 0; }
void fx_z63_blacklevel_set_monitor_cb(int (*cb)(uint64_t w)) { (void)cb; }
int fx_z63_ai_native_init(void) { return 0; }
FxResult fx_z63_gate_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_menu_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_font_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_module_service_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *worker) { (void)worker; return 0u; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *worker) { (void)worker; return 0u; }
int fx_z63_override_core_menu(FxPortState *s, const FxNativeMenuProfile *p, const uintptr_t cb[5], FxNativeEntry *out, uint32_t cap, uint32_t *cnt) { (void)s;(void)p;(void)cb;(void)out;(void)cap;(void)cnt; return 0; }
FxResult fx_z63_install_switches(FxPortState *s, const uint8_t *rows, uint32_t count, uint64_t *launch) { (void)s;(void)rows;(void)count;(void)launch; return FX_CAPABILITY; }
FxNativePage *fx_z63_lookup_page(FxPortState *s, uint32_t g, uint32_t id, int *h) { (void)s;(void)g;(void)id;(void)h; return 0; }
uint32_t fx_z63_row_value(FxPortState *s, const FxNativePage *pg, uint32_t r, int *en, int *h) { (void)s;(void)pg;(void)r;(void)en;(void)h; return 0; }
FxResult fx_extensions_stop(FxPlatformOwner *o) { (void)o; return FX_OK; }
extern const FxPortFeatureHooks fx_z63_feature_hooks;

static void test_menu_styles(FxPortState *s) {
    /* C2.01 zh-CN styles 0 and 2 both use face 2, at sizes 38 and 30. */
    uint8_t styles[Z63_TEXT_BASE + Z63_MENU_TEXT_SLOTS];
    memset(styles, 3, sizeof(styles));
    styles[FX_PORT_SETUP_TEMPLATE_TEXT_ID] = 0u;
    FxNativeTextBank bank = {.stock = FX_PORT_TEXT_BASE, .capacity = sizeof(styles), .fonts = styles};
    FxZ63FeatureState *fs = fx_z63_fs(s);
    atomic_store(&s->text_bank, &bank);
    atomic_store(&fs->font.font_active, 1u);
    fx_z63_feature_hooks.on_menu_attached(s);
    assert(styles[FX_PORT_TEXT_BASE] == 0u);
    assert(styles[FX_PORT_TEXT_BASE + 11u] == 0u && styles[FX_PORT_TEXT_BASE + 10u] == 2u);
    assert(styles[FX_PORT_TEXT_BASE + 20u] == 0u);
    assert(styles[Z63_TEXT_CAT_PHOTO] == 0u && styles[Z63_TEXT_CAT_OTHER] == 0u);
    assert(styles[Z63_TEXT_STATUS] == 2u && styles[Z63_TEXT_HELP_BASE] == 2u);
    assert(styles[Z63_TEXT_M2_BASE] == 0u && styles[Z63_TEXT_M2_BASE + 1u] == 2u && styles[Z63_TEXT_LIST_BASE] == 0u);
    assert(styles[Z63_TEXT_PHOTO_NATIVE_BASE] == 0u);
    assert(styles[FX_PORT_TEXT_BASE - 1u] == 3u && bank.font_default == 2u);
    for (int32_t lang = 8; lang <= 9; ++lang) {
        const uint16_t *text = NULL;
        uint32_t bytes = 0u;
        assert(fx_z63_lookup_text_lang(s, lang, (int32_t)FX_PORT_TEXT_BASE, &text, &bytes));
        assert(bytes == 8u && !memcmp(text, lang == 8 ? u"扩展功能" : u"擴展功能", bytes));
        static const uint32_t k_help_ids[] = {
            Z63_TEXT_HELP_BASE + 5u, Z63_TEXT_HELP_BASE + 7u,
            Z63_TEXT_HELP_BASE + 8u, Z63_TEXT_HELP_BASE + 9u,
            Z63_TEXT_HELP_BUILTIN_BASE + 6u,
        };
        for (uint32_t h = 0u; h < sizeof(k_help_ids) / sizeof(k_help_ids[0]); ++h) {
            text = NULL; bytes = 0u;
            assert(fx_z63_lookup_text_lang(s, lang, (int32_t)k_help_ids[h], &text, &bytes));
            assert(text && bytes >= 4u && text[0] != 0u);
        }
    }
    styles[FX_PORT_SETUP_TEMPLATE_TEXT_ID] = 3u;
    fx_z63_feature_hooks.on_menu_attached(s);
    assert(styles[FX_PORT_TEXT_BASE] == 3u && styles[Z63_TEXT_STATUS] == 2u);
    atomic_store(&fs->font.font_active, 0u);
    fx_z63_sync_text_styles(s);
    assert(bank.font_default == 3u && styles[Z63_TEXT_STATUS] == 3u);
    assert(styles[FX_PORT_TEXT_BASE - 1u] == 3u && !atomic_load(&s->text_lock));
    atomic_store(&s->text_bank, NULL);
}

int main(void) {
    /* 1. Base platform ALREADY has camera.display.scene (mirrors FX_NATIVE_SCENE=1). */
    g_base_bindings[0] = (FxNamedBinding){
        .name = "core.query", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
        .version = 1u, .flags = FX_BIND_PROVIDER, .capabilities = FX_SDK_QUERY, .address = 1u
    };
    g_base_bindings[1] = (FxNamedBinding){
        .name = "camera.display.scene", .kind = FX_BIND_DEVICE, .abi = FX_CALL_DEVICE,
        .version = 1u, .flags = FX_BIND_PROVIDER, .capabilities = FX_SDK_MENU, .address = 0xdeadbeefu
    };
    g_base_bindings[2] = (FxNamedBinding){
        .name = "camera.card.open", .kind = FX_BIND_FUNCTION, .abi = FX_CALL_U64_8,
        .version = 1u, .flags = FX_BIND_ESCAPE, .capabilities = FX_SDK_NATIVE, .address = (uintptr_t)test_card_open
    };
    g_base_platform = (FxPlatform){
        .abi = FX_PLATFORM_ABI, .bindings = g_base_bindings, .count = 3u
    };
    memset(&st, 0, sizeof(st));
    assert(fx_z63_feature_hooks.on_state_init(&st) == 1);
    const FxPlatform *merged = fx_z63_feature_hooks.platform_view(&st, &g_base_platform);
    assert(merged && merged->count == 46u); /* 3 base + 7 ABI (incl. debug.control) + 37 k_ms (display.scene replaced in-place) */
    uint32_t scene_hits = 0u, log_hits = 0u;
    for (uint32_t i = 0u; i < merged->count; ++i) {
        const FxNamedBinding *b = &merged->bindings[i];
        if (!strcmp(b->name, "z63.log_curve")) { assert(b->bytes == FX_Z63_MS_LOG_CURVE_QUERY); ++log_hits; }
        if (!strcmp(b->name, "z63.tone")) { assert(b->bytes == FX_Z63_MS_LEGACY_TONE); ++log_hits; }
        if (!strcmp(b->name, "camera.video.photo_log")) { assert(b->bytes == FX_Z63_MS_VIDEO_PHOTO_LOG); ++log_hits; }
        if (strcmp(merged->bindings[i].name, "camera.display.scene") == 0) {
            ++scene_hits;
            assert(merged->bindings[i].address == (uintptr_t)fx_z63_module_service_resource);
            assert(merged->bindings[i].capabilities == (FX_SDK_BINDING | FX_SDK_MENU));
            assert(merged->bindings[i].bytes == FX_Z63_MS_DISPLAY_SCENE);
        }
    }
    assert(scene_hits == 1u && log_hits == 3u);
    FxPlatformOwner owner;
    memset(&owner, 0, sizeof(owner));
    assert(fx_platform_init(&owner, merged, 1u, 1u, FX_SDK_CAPS) == FX_OK);

    memcpy(st.boot_rows[0].id, "batguard", 9u);
    test_power_writes(&owner);

    /* 2. Existing config (slot != UINT32_MAX): first_boot_synced stays 0 */
    FxZ63FeatureState *fs = fx_z63_fs(&st);
    st.static_gates = 1u;
    fs->menu2.boot_bits[1] = Z63_PORTABLE_FIRST;
    fs->menu2.catalog_count = 2u;
    const FxPlatform *restricted = fx_z63_feature_hooks.worker_platform(&st, 1u, FX_SDK_BINDING);
    static const char *const portable_names[] = {
        "z63.gate", "z63.menu", "camera.display.scene", "z63.log_curve", "module.memory",
        "core.time", "core.self", "core.schedule", "camera.events",
        "camera.power.status", "camera.exposure.highlight", "camera.af.prefer",
        "camera.video.quality", "camera.photo.log", "camera.audio.capture_filter",
        "camera.display.grid", "camera.video.desqueeze", "camera.system.language",
        "camera.ui.theme", "camera.video.orientation", "camera.stabilizer.guide",
        "z63.raw.precapture", "camera.photo.enhance", "camera.video.log_display",
        "camera.af.subject_overlay",
    };
    uint32_t expected_portable = 0u;
    for (uint32_t j = 0; j < sizeof(portable_names) / sizeof(portable_names[0]); ++j)
        for (uint32_t i = 0; i < merged->count; ++i)
            if (!strcmp(merged->bindings[i].name, portable_names[j])) { ++expected_portable; break; }
    assert(restricted && restricted != merged && restricted->count == expected_portable &&
           restricted->count <= sizeof(portable_names) / sizeof(portable_names[0]));
    assert(sizeof(portable_names) / sizeof(portable_names[0]) == Z63_PORTABLE_BINDINGS);
    for (uint32_t i = 0; i < restricted->count; ++i) {
        unsigned hits = 0;
        for (uint32_t j = 0; j < sizeof(portable_names) / sizeof(portable_names[0]); ++j)
            if (!strcmp(restricted->bindings[i].name, portable_names[j])) ++hits;
        assert(hits == 1u);
    }
    assert(fx_z63_feature_hooks.worker_platform(&st, 1u, FX_SDK_BINDING) == restricted);
    assert(!fx_z63_feature_hooks.worker_platform(&st, 1u, FX_SDK_FILES));
    assert(!fx_z63_feature_hooks.worker_platform(&st, 1u, FX_SDK_NATIVE));
    assert(!fx_z63_feature_hooks.worker_platform(&st, 2u, FX_SDK_BINDING));
    assert(fx_z63_feature_hooks.worker_platform(&st, 0u, FX_SDK_FILES) == merged);
    FxPortServices svc = {0};
    assert(fx_port_init_worker_services(&st, &svc, 1u, 1u, FX_SDK_BINDING, restricted, 0u) == FX_OK);
    assert(!fx_platform_find(&svc.platform, "rtos.memory.allocate"));
    FxBindingLease *leases[FX_BINDING_INLINE_LEASES + 1u] = {0};
    for (unsigned i = 0; i <= FX_BINDING_INLINE_LEASES; ++i)
        assert(fx_binding_store_take(&svc.platform.bindings, i + 1u, 0u, &leases[i]) == FX_OK);
    for (unsigned i = 0; i <= FX_BINDING_INLINE_LEASES; ++i)
        assert(fx_binding_store_release(&svc.platform.bindings, leases[i]) == FX_OK);
    assert(fx_binding_store_destroy(&svc.platform.bindings) == FX_OK);
    fs->menu2.catalog_count = 0u;
    st.static_gates = 0u;
    assert(!gate_reads);
    fx_z63_feature_hooks.on_loader_ready(&st);
    fx_z63_feature_hooks.on_loader_ready(&st);
    assert(gate_reads == 1 && atomic_load(&fs->gate.booted) && !font_calls);
    atomic_store(&fs->gate.master_on, 1u);
    memset(&g_startup, 0, sizeof(g_startup));
    atomic_store(&g_startup.phase, FX_STARTUP_READY);
    g_startup.journal.slot = 0u;
    g_startup.automatic_attempted = 1u;
    g_last_startup_cmd = 0u;
    atomic_store(&st.menu_attached, 1u);
    test_menu_styles(&st);
    fx_z63_feature_hooks.on_menu_attached(&st);
    assert(!video_calls && !photo_calls);
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(!font_calls);
    assert(g_ptp_enable_calls == 1 && g_ptp_last_on == 1 && atomic_load(&g_ptp.enabled) == 1u);
    /* Manual disable stays off on subsequent ticks. */
    fx_ptp_enable(&g_ptp, 0);
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(g_ptp_enable_calls == 2 && atomic_load(&g_ptp.enabled) == 0u);
    fs->native_ticks = 0u;
    assert(fs->first_boot_synced == 0u && g_last_startup_cmd == 0u);
    assert(g_startup.automatic_attempted == 1u);

    /* 3. Fresh card (slot == UINT32_MAX): first_boot_synced 0 -> 1 -> 2, clears automatic_attempted */
    g_startup.journal.slot = UINT32_MAX;
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(fs->first_boot_synced == 1u && g_last_startup_cmd == FX_START_AUTO_ON);
    assert(g_startup.automatic_attempted == 1u); /* still saving */
    atomic_store(&g_startup.desired, FX_STARTUP_AUTO);
    atomic_store(&g_startup.command, 0u);
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(fs->first_boot_synced == 2u && g_startup.automatic_attempted == 0u);
    assert(!font_calls);
    atomic_store(&st.boot_settled, 1u);
    atomic_store(&st.activation, 1u);
    atomic_store(&st.phase, 2u);
    atomic_store(&g_startup.phase, FX_STARTUP_RUNNING);
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(!font_calls);
    for (int i = 0; i < 24; ++i) fx_z63_feature_hooks.on_loader_tick(&st);
    assert(font_calls == 1 && video_calls == 1 && photo_calls == 2);
    fs->native_ticks = 0u;
    fs->font.autoload_done = 0u;
    fs->font.pending_handle = 1u;
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(font_calls == 2 && fs->native_ticks < 5u);
    fs->font.pending_handle = 0u;

    imenu_calls = 0;
    fs->native_ticks = 0u;
    for (int i = 0; i < 501; ++i) fx_z63_feature_hooks.on_loader_tick(&st);
    assert(imenu_calls == 50 && !(fs->native_ready & 2u));
    for (int i = 0; i < 250; ++i) fx_z63_feature_hooks.on_loader_tick(&st);
    assert(imenu_calls == 51 && (fs->native_ready & 2u) && video_calls == 1 && photo_calls == 2);
    atomic_store(&st.menu_attached, 0u);
    fs->menu_ticks = 500u;
    for (int i = 0; i < 201; ++i) fx_z63_feature_hooks.on_loader_tick(&st);
    assert(setup_calls == 3u);
    atomic_store(&st.menu_attached, 1u);

    atomic_store(&fs->gate.master_on, 0u);
    uint32_t before = r3d_ticks, nr_before = nr_ticks, pt_before = pt_ticks;
    fx_z63_feature_hooks.on_loader_tick(&st);
    assert(r3d_ticks == before + 1u);
    assert(nr_ticks == nr_before + 1u);
    assert(pt_ticks == pt_before + 1u);
    assert(!fx_z63_feature_hooks.module_subdir(&st));
    assert(!fx_z63_feature_hooks.module_subdir(&st));
    assert(dir_opens == 1 && dir_closes == 0);
    assert(!fs->plugins_dir_checked && !fs->plugins_dir_exists);

    /* STOP acknowledgements can arrive after the cleanup window closes. */
    fx_port_media_lost = 0;
    uint32_t ep = fx_sd_begin(&g_startup.shutdown_epoch);
    fs->gate.dirty = 1;
    fs->gate.retry_ticks = 50;
    fx_z63_feature_hooks.on_shutdown_begin(&st, ep);
    mounted = 1; ready = 0;
    fx_z63_feature_hooks.on_shutdown_begin(&st, ep);
    ready = 1; fx_port_media_lost = 1;
    fx_z63_feature_hooks.on_shutdown_begin(&st, ep);
    fx_port_media_lost = 0;
    fx_z63_feature_hooks.on_shutdown_begin(&st, ep + FX_SD_STEP);
    assert(!gate_writes && fs->gate.dirty);
    fx_z63_feature_hooks.on_shutdown_begin(&st, ep);
    assert(gate_writes == 1 && !fs->gate.dirty);
    fx_z63_feature_hooks.on_shutdown_stop(&st);
    assert(gate_writes == 1);
    fs->gate.dirty = 1;
    fx_sd_end_cleanup(&g_startup.shutdown_epoch, ep);
    fx_z63_feature_hooks.on_shutdown_begin(&st, ep);
    fx_z63_feature_hooks.on_shutdown_stop(&st);
    assert(gate_writes == 1 && fs->gate.dirty);

    fx_z63_feature_hooks.on_state_free(&st);
    printf("Z63 FEATURES MERGE AND FIRST BOOT PASS\n");
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            src = tdir / 'features_harness.c'
            src.write_text(features_harness, encoding='utf-8')
            exe = tdir / ('features_harness.exe' if os.name == 'nt' else 'features_harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src"}', f'-I{ROOT / "src/platform/common"}',
                str(src),
                f'-I{MS}', f'-I{MS / "core"}', f'-I{MS / "port_abi"}',
                str(MS / 'core/power_status.c'), str(MS / 'power_status.c'),
                str(ROOT / 'src/platform/z63_c201/z63_core_svcs.c'),
                str(ROOT / 'src/platform/z63_c201/z63_features.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_text.c'),
                str(ROOT / 'src/platform.c'), str(ROOT / 'src/platform_bindings.c'),
                str(ROOT / 'src/native_call.c'),
                str(ROOT / 'src/platform_ui_events.c'),
                str(ROOT / 'src/platform_ui_snapshot.c'),
                str(ROOT / 'src/platform_ui_store.c'),
                str(ROOT / 'src/binding_store.c'),
                str(ROOT / 'src/accounting.c'),
                str(ROOT / 'src/memory.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)


    def test_port_module_ui_plugins_dir_manager_io(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        stub_profile = r'''
#ifndef FX_PLATFORM_PORT_PROFILE_H
#define FX_PLATFORM_PORT_PROFILE_H
#include <stdint.h>
int32_t mock_card_open(const char *p, uint32_t f, uint32_t a);
uint32_t mock_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done);
uint32_t mock_card_close(int32_t fd);
uint32_t mock_card_unlink(const char *p);
uint32_t mock_card_dir_open(const char *p, int32_t *fd);
uint32_t mock_card_dir_next(int32_t fd, void *buf);
uint32_t mock_card_rename(const char *a, const char *b);
#define FX_TARGET_BOOT_DRIVE 'A'
#define FX_PORT_CARD_OPEN ((uintptr_t)mock_card_open)
#define FX_PORT_CARD_READ ((uintptr_t)mock_card_read)
#define FX_PORT_CARD_CLOSE ((uintptr_t)mock_card_close)
#define FX_PORT_CARD_UNLINK ((uintptr_t)mock_card_unlink)
#define FX_PORT_CARD_DIR_OPEN ((uintptr_t)mock_card_dir_open)
#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)mock_card_dir_next)
#define FX_PORT_CARD_RENAME ((uintptr_t)mock_card_rename)
#define FX_PORT_CARD_DIR_CLOSE ((uintptr_t)0)
#define FX_PORT_HEAP_ALLOCATE ((uintptr_t)0)
#define FX_PORT_HEAP_RELEASE ((uintptr_t)0)
#define FX_PORT_TASK_DELAY ((uintptr_t)0)
#define FX_PORT_SETUP_PAGE_ID 690u
#define FX_PORT_SETUP_STOCK_ROW_COUNT 50u
#define FX_PORT_SETUP_TEMPLATE_ROW_INDEX 47u
#define FX_PORT_STOCK_TEXT_COUNT 3285u
#define FX_PORT_STOCK_LANGUAGE_COUNT 29u
#define FX_PORT_SETUP_DESCRIPTOR 0u
#define FX_PORT_FONT_MAP_ROOT 0u
#define FX_PORT_TEXT_ATTR_ROOT 0u
#define FX_PORT_MENU_NAV_TABLE 0u
#define FX_PORT_MENU_STAY_SELECTOR 0u
#define FX_PORT_GUI_MUTEX 0u
#define FX_PORT_GUI_LOCK_FN 0u
#define FX_PORT_GUI_UNLOCK_FN 0u
#define FX_PORT_GUI_FIND_ROW 0u
#define FX_PORT_GUI_ROW_CHILD 0u
#define FX_PORT_GUI_MARK_DIRTY 0u
#define FX_PORT_GUI_VALUE_CHILD_ID 0u
#define FX_PORT_GUI_COMPOSITOR_SUBMIT 0u
#define FX_PORT_GUI_COMPOSITOR_CTX 0u
#define FX_PORT_DDR_MIN 0u
#define FX_PORT_DDR_MAX UINT64_MAX
#define FX_TARGET_MODEL "Nikon Z6III"
#define FX_TARGET_VERSION "C 2.01"
#define FX_TARGET_RECORD_IDENTITY 630201u
#endif
'''
        mgr_harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "port_state.h"

static char g_last_dir[96], g_last_open[96], g_last_ren_a[96], g_last_ren_b[96];
static int g_has_off = 0, g_renamed = 0, g_use_plugins = 1;
static FxPortState g_state;
static FxNativeMenu g_menu;
static FxStartupService g_startup;
static FxSharedAccounts g_accounts;
static FxCapacityRegistry g_capacity;
static FxNativeUiDispatch g_uid;
static FxPlatform g_plat;
static FxPortFeatureHooks g_hooks;
static FxPortHal g_hal;

static const char *mock_subdir(FxPortState *s) { (void)s; return g_use_plugins ? "PLUGINS" : 0; }
int32_t mock_card_open(const char *p, uint32_t f, uint32_t a) {
    (void)f; (void)a;
    strcpy(g_last_open, p);
    if (!g_renamed && strcmp(p, "A:\\FENESTRA\\PLUGINS\\lang_switch.wlm") == 0) return 5;
    if (g_renamed && strcmp(p, "A:\\FENESTRA\\PLUGINS\\lang_switch.wlm") == 0) return (int32_t)UINT32_C(0x80000010);
    if (g_renamed && g_has_off && strcmp(p, "A:\\FENESTRA\\PLUGINS\\lang_switch.off") == 0) return 6;
    if (g_renamed && !g_has_off && strcmp(p, "A:\\FENESTRA\\PLUGINS\\lang_switch.wlm.disabled") == 0) return 6;
    return (int32_t)UINT32_C(0x80000010);
}
uint32_t mock_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    (void)fd;
    const char *msg = "TEST";
    uint32_t len = n < 4u ? n : 4u;
    memcpy(buf, msg, len);
    *done = len;
    return 0u;
}
uint32_t mock_card_close(int32_t fd) { (void)fd; return 0u; }
uint32_t mock_card_unlink(const char *p) { (void)p; return 0u; }
uint32_t mock_card_dir_open(const char *p, int32_t *fd) { strcpy(g_last_dir, p); *fd = 7; return 0u; }
uint32_t mock_card_dir_next(int32_t fd, void *buf) { (void)fd; (void)buf; return UINT32_C(0x80000030); }
uint32_t mock_card_rename(const char *a, const char *b) {
    strcpy(g_last_ren_a, a); strcpy(g_last_ren_b, b);
    if (g_has_off && strstr(b, ".wlm.disabled")) return UINT32_C(0x80001001);
    g_renamed = 1;
    return 0u;
}

const FxPortHal *fx_port_hal(void) { return &g_hal; }
FxPortState *fx_port_state(void) { return &g_state; }
int fx_port_menu_ui_ready(void) { return 0; }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
void *fx_port_map_allocate(void *c, uint32_t n) { (void)c; return calloc(1u, n); }
void fx_port_map_release(void *c, void *p) { (void)c; free(p); }
uint32_t fx_port_noop(void *p) { (void)p; return 1u; }
FxNativePage *fx_port_stock_page(uint32_t g, uint32_t i) { (void)g; (void)i; return 0; }
FxNativeMenu *fx_port_core_menu(FxPortState *s) { (void)s; return &g_menu; }
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
FxSharedAccounts *fx_port_core_accounts(FxPortState *s) { (void)s; return &g_accounts; }
FxCapacityRegistry *fx_port_core_capacity(FxPortState *s) { (void)s; return &g_capacity; }
FxNativeUiDispatch *fx_port_core_ui_dispatch(FxPortState *s) { (void)s; return &g_uid; }
FxNativeUiSpace *fx_port_core_ui_space(FxPortState *s) { (void)s; return 0; }
FxNativeApps *fx_port_core_apps_storage(FxPortState *s) { (void)s; return 0; }
FxNativeMenuProfile fx_port_make_menu_profile(const FxPortState *s, const FxNativePage *p, const FxNativeRow *r, uint64_t b) {
    (void)s; (void)p; (void)r; (void)b;
    FxNativeMenuProfile mp; memset(&mp, 0, sizeof(mp)); return mp;
}
const FxPlatform *fx_port_platform(void) { return &g_plat; }
uint32_t fx_port_ui_text_base(void) { return 4000u; }
uint32_t fx_port_module_text_base(void) { return 5000u; }
uint32_t fx_port_page_opened(void *p) { (void)p; return 1u; }
uint64_t fx_port_menu_navigate(uint32_t p) { (void)p; return 0u; }
int fx_port_text_ensure(FxPortState *s, uint32_t r) { (void)s; (void)r; return 1; }
void fx_port_module_dir_path(char *out, uint32_t cap) {
    const char *p = g_use_plugins ? "A:\\FENESTRA\\PLUGINS" : "A:\\FENESTRA";
    strncpy(out, p, cap); out[cap - 1u] = 0;
}
void fx_port_module_file_path(char *out, uint32_t cap, const char *file) {
    char d[32]; fx_port_module_dir_path(d, sizeof(d));
    snprintf(out, cap, "%s\\%s", d, file);
}
FxResult fx_native_modules_init(FxNativeModules *m, const FxPlatform *p, const FxNativeMenuProfile *mp,
                                void *(*a)(uint32_t), uint32_t t, uint32_t r, const uintptr_t cb[5], int act) {
    (void)p; (void)mp; (void)a; (void)t; (void)r; (void)cb; (void)act;
    memset(m, 0, sizeof(*m)); return FX_OK;
}
FxResult fx_native_modules_open(FxNativeModules *m) { (void)m; return FX_OK; }
FxResult fx_native_ui_space_init(FxNativeUiSpace *s, FxNativeUiDispatch *d, FxIndexMemory m, void *c,
                                 FxResult (*t)(void *, uint32_t), uint32_t a, uint32_t b, uint32_t e, uint32_t f, uint32_t g) {
    (void)s;(void)d;(void)m;(void)c;(void)t;(void)a;(void)b;(void)e;(void)f;(void)g; return FX_OK;
}
FxResult fx_native_ui_space_take(FxNativeUiSpace *s, uint32_t n, uint32_t *p) { (void)s;(void)n;(void)p; return FX_OK; }
void fx_native_ui_space_rollback(FxNativeUiSpace *s, uint32_t p, uint32_t n) { (void)s;(void)p;(void)n; }
FxResult fx_native_ui_init(FxNativeUi *u, FxPlatformOwner *o, const FxNativeMenuProfile *p, void *(*a)(uint32_t),
                           uint32_t pg, uint32_t t, uint32_t r, const uintptr_t ac[16], const uintptr_t op[8], const uintptr_t cb[5]) {
    (void)u;(void)o;(void)p;(void)a;(void)pg;(void)t;(void)r;(void)ac;(void)op;(void)cb; return FX_OK;
}
void fx_native_ui_identity(FxNativeUi *u, const char *id) { (void)u;(void)id; }
FxNativePage *fx_native_ui_page(FxNativeUi *u, uint32_t p) { (void)u;(void)p; return 0; }
int fx_native_ui_root_visible(FxNativeUi *u) { (void)u; return 0; }
uint32_t fx_native_ui_page_close(void *p) { (void)p; return 1u; }
FxNativeUi *fx_native_ui_find_page(uint32_t p) { (void)p; return 0; }
const uintptr_t *fx_native_ui_actions_table(void) { return 0; }
const uintptr_t *fx_native_ui_options_table(void) { return 0; }
void fx_native_ui_refresh_owner(FxPlatformOwner *o) { (void)o; }
void fx_native_ui_capture_task(void) {}
FxResult fx_native_ui_pager_enable(FxNativeUi *u, FxNativeUiSpace *s) { (void)u;(void)s; return FX_OK; }
int fx_native_ui_pager_text(FxNativeUiSpace *s, uint32_t id, const uint16_t **t, uint32_t *b) { (void)s;(void)id;(void)t;(void)b; return 0; }
int fx_native_ui_text(FxNativeUi *u, uint32_t id, const uint16_t **t, uint32_t *b) { (void)u;(void)id;(void)t;(void)b; return 0; }
FxResult fx_native_ui_prepare_navigation(FxNativeUi *u, const FxNativePage *p, uint32_t *d) { (void)u;(void)p;(void)d; return FX_EMPTY; }
FxResult fx_native_ui_retirement_target(FxNativeUi *u, uint32_t p, uint32_t *d) { (void)u;(void)p;(void)d; return FX_EMPTY; }
FxResult fx_native_ui_recover_values(FxNativeUi *u, uint32_t p, uint32_t *c) { (void)u;(void)p;(void)c; return FX_EMPTY; }
uint32_t fx_native_ui_repaint_rows(const FxNativeUi *u, const FxNativePage *p, uint32_t c) { (void)u;(void)p;(void)c; return 0u; }
FxResult fx_native_ui_order_page(FxNativeUi *u, FxNativePage *p) { (void)u;(void)p; return FX_OK; }
int fx_native_ui_row_visible(const FxNativeUi *u, uint32_t p, uint32_t r) { (void)u;(void)p;(void)r; return 0; }
int fx_native_ui_row_submenu(const FxNativeUi *u, uint32_t r) { (void)u;(void)r; return 0; }
uint32_t fx_native_ui_value(FxNativeUi *u, uint32_t r, int *e) { (void)u;(void)r;(void)e; return 0u; }
FxResult fx_native_ui_presented(FxNativeUi *u, uint32_t r) { (void)u;(void)r; return FX_OK; }
FxResult fx_native_apps_init(FxNativeApps *a, const FxNativeMenuProfile *p, const uintptr_t cb[5], void *c, void *(*al)(uint32_t),
                             uint32_t (*cn)(void *), FxResult (*en)(void *, uint32_t, const FxNativePage *, int, FxNativeAppEntry *),
                             FxResult (*ac)(void *, uint32_t), uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7) {
    (void)a;(void)p;(void)cb;(void)c;(void)al;(void)cn;(void)en;(void)ac;(void)a1;(void)a2;(void)a3;(void)a4;(void)a5;(void)a6;(void)a7; return FX_OK;
}
FxNativePage *fx_native_apps_page(FxNativeApps *a, uint32_t p) { (void)a;(void)p; return 0; }
void fx_native_apps_account_retained(FxNativeApps *a) { (void)a; }
FxNativeApps *fx_native_apps_domain(void) { return 0; }
FxResult fx_native_apps_prepare_navigation(FxNativeApps *a, const FxNativePage *p, uint32_t *d) { (void)a;(void)p;(void)d; return FX_EMPTY; }
FxResult fx_native_row_visibility(const FxNativeVisibilityProfile *p, FxNativePage *pg, uint32_t r, int v) { (void)p;(void)pg;(void)r;(void)v; return FX_OK; }
FxResult fx_native_row_arrow(const FxNativeVisibilityProfile *p, FxNativePage *pg, uint32_t r, int v) { (void)p;(void)pg;(void)r;(void)v; return FX_OK; }
FxResult fx_native_row_value_visibility(const FxNativeVisibilityProfile *p, FxNativePage *pg, uint32_t r, int v) { (void)p;(void)pg;(void)r;(void)v; return FX_OK; }
FxResult fx_native_row_reflow(const FxNativeLayoutProfile *p, FxNativePage *pg) { (void)p;(void)pg; return FX_OK; }
FxResult fx_native_text_prepare(const FxNativeTextProfile *p, FxNativePage *pg, uint32_t r, uint32_t l, uint32_t v, int e, FxNativeUi *u) { (void)p;(void)pg;(void)r;(void)l;(void)v;(void)e;(void)u; return FX_OK; }
FxResult fx_native_title_prepare(const FxNativeTitleProfile *p, FxNativePage *pg) { (void)p;(void)pg; return FX_OK; }
FxResult fx_native_menu_draw(const FxNativeMenuDrawProfile *p, const FxNativePage *pg) { (void)p;(void)pg; return FX_OK; }
FxResult fx_native_backdrop_restore(const FxNativePage *pg) { (void)pg; return FX_OK; }
FxResult fx_native_menu_restore(const FxNativePage *pg) { (void)pg; return FX_OK; }
FxResult fx_ui_dispatch_register(FxNativeUiDispatch *d, FxPlatformOwner *o) { (void)d;(void)o; return FX_OK; }
FxResult fx_ui_dispatch_bind_page(FxNativeUiDispatch *d, FxNativeUi *u) { (void)d;(void)u; return FX_OK; }
FxResult fx_ui_presence(FxPlatformOwner *o, uint32_t *c, int *v) { (void)o;(void)c;(void)v; return FX_EMPTY; }
void fx_module_manager_ready(FxModuleManager *m) { (void)m; }
FxResult fx_module_manager_account(FxModuleManager *m, FxAllocationObserver a, FxAllocationObserver b) { (void)m;(void)a;(void)b; return FX_OK; }
FxAllocationObserver fx_account_observer(FxAccountRow *a) { (void)a; return (FxAllocationObserver){0}; }
FxRetainedAccount fx_shared_ui_account(FxSharedAccounts *a) { (void)a; return (FxRetainedAccount){0}; }
FxFileObserver fx_capacity_file_observer(FxCapacityRegistry *c) { (void)c; return (FxFileObserver){0}; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0u; }
FxResult fx_port_worker_action(FxPortModuleWorker *w, uint32_t a) { (void)w;(void)a; return FX_OK; }
const char *fx_port_worker_identity(const FxPortModuleWorker *w) { (void)w; return 0; }
uint32_t fx_resident_phase(const FxResident *r) { (void)r; return 0u; }
const char *fx_resident_identity(const FxResident *r) { (void)r; return 0; }
int fx_service_name(const char *s, uint32_t n, int e) { (void)n;(void)e; return s && s[0]; }

int main(void) {
    g_hooks.module_subdir = mock_subdir;
    g_hal.features = &g_hooks;
    assert(fx_port_manage_modules(0) == 1u);
    FxNativeModules *m = atomic_load(&g_state.management);
    assert(m && m->manager.io.directory.open && m->manager.io.directory.read && m->manager.io.rename);
    assert(m->manager.io.directory.open(m) == FX_OK);
    assert(strcmp(g_last_dir, "A:\\FENESTRA\\PLUGINS") == 0);
    uint8_t buf[8] = {0}; uint32_t got = 0u;
    assert(m->manager.io.directory.read(m, "lang_switch.wlm", buf, 4u, &got) == FX_OK);
    assert(got == 4u && strcmp(g_last_open, "A:\\FENESTRA\\PLUGINS\\lang_switch.wlm") == 0);
    g_has_off = 1;
    assert(m->manager.io.rename(m, "lang_switch.wlm", "lang_switch.wlm.disabled") == FX_OK);
    assert(strcmp(g_last_ren_a, "A:\\FENESTRA\\PLUGINS\\lang_switch.wlm") == 0);
    assert(strcmp(g_last_ren_b, "A:\\FENESTRA\\PLUGINS\\lang_switch.off") == 0);
    g_use_plugins = 0;
    assert(m->manager.io.directory.open(m) == FX_OK);
    assert(strcmp(g_last_dir, "A:\\FENESTRA") == 0);
    printf("PORT MODULE UI PLUGINS DIR PASS\n");
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(stub_profile, encoding='utf-8')
            src = tdir / 'mgr_harness.c'
            src.write_text(mgr_harness, encoding='utf-8')
            exe = tdir / ('mgr_harness.exe' if os.name == 'nt' else 'mgr_harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function', '-Wno-macro-redefined',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src"}', f'-I{ROOT / "src/platform/common"}',
                str(src),
                str(ROOT / 'src/platform/common/port_module_ui.c'),
                str(ROOT / 'src/memory.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)

    def test_startup_file_profile_uses_active_drive(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        stub_profile = r'''
#ifndef FX_PLATFORM_PORT_PROFILE_H
#define FX_PLATFORM_PORT_PROFILE_H
#include <stdint.h>
int32_t mock_open(const char *p, uint32_t f, uint32_t a);
uint32_t mock_unlink(const char *p);
#define FX_TARGET_BOOT_DRIVE 'A'
#define FX_TARGET_BOOT_FLAG_PATH "A:\\FENESTRA\\B_236BBD.FLG"
#define FX_TARGET_STARTUP_SLOT0_PATH "A:\\FENESTRA\\S_236BBD.0"
#define FX_TARGET_STARTUP_SLOT1_PATH "A:\\FENESTRA\\S_236BBD.1"
#define FX_PORT_CARD_OPEN ((uintptr_t)mock_open)
#define FX_PORT_CARD_READ ((uintptr_t)0)
#define FX_PORT_CARD_WRITE ((uintptr_t)0)
#define FX_PORT_CARD_CLOSE ((uintptr_t)0)
#define FX_PORT_CARD_UNLINK ((uintptr_t)mock_unlink)
#define FX_PORT_CARD_DIR_OPEN ((uintptr_t)0)
#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)0)
#define FX_PORT_CARD_RENAME ((uintptr_t)0)
#define FX_PORT_CARD_DIR_CLOSE ((uintptr_t)0)
#define FX_PORT_HEAP_ALLOCATE ((uintptr_t)0)
#define FX_PORT_HEAP_RELEASE ((uintptr_t)0)
#define FX_PORT_TASK_DELAY ((uintptr_t)0)
#define FX_PORT_SETUP_PAGE_ID 690u
#define FX_PORT_SETUP_STOCK_ROW_COUNT 50u
#define FX_PORT_SETUP_TEMPLATE_ROW_INDEX 47u
#define FX_PORT_STOCK_TEXT_COUNT 3285u
#define FX_PORT_STOCK_LANGUAGE_COUNT 29u
#define FX_PORT_SETUP_DESCRIPTOR 0u
#define FX_PORT_FONT_MAP_ROOT 0u
#define FX_PORT_TEXT_ATTR_ROOT 0u
#define FX_PORT_MENU_NAV_TABLE 0u
#define FX_PORT_MENU_STAY_SELECTOR 0u
#define FX_PORT_GUI_MUTEX 0u
#define FX_PORT_GUI_LOCK_FN 0u
#define FX_PORT_GUI_UNLOCK_FN 0u
#define FX_PORT_GUI_FIND_ROW 0u
#define FX_PORT_GUI_ROW_CHILD 0u
#define FX_PORT_GUI_MARK_DIRTY 0u
#define FX_PORT_GUI_VALUE_CHILD_ID 0u
#define FX_PORT_GUI_COMPOSITOR_SUBMIT 0u
#define FX_PORT_GUI_COMPOSITOR_CTX 0u
#define FX_PORT_DDR_MIN 0u
#define FX_PORT_DDR_MAX UINT64_MAX
#define FX_TARGET_MODEL "Nikon Z6III"
#define FX_TARGET_VERSION "C 2.01"
#define FX_TARGET_RECORD_IDENTITY 630201u
#define FX_PORT_PTP_VERSION_CODE 201u
#endif
'''
        harness = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "port_state.h"

static char g_drive = 'B';
static char g_opened[64], g_unlinked[64];
static FxPortHal g_hal;

char fx_core_boot_drive(void) { return g_drive; }
int32_t mock_open(const char *p, uint32_t f, uint32_t a) {
    (void)f; (void)a;
    strncpy(g_opened, p, sizeof(g_opened) - 1u);
    return 1;
}
uint32_t mock_unlink(const char *p) {
    strncpy(g_unlinked, p, sizeof(g_unlinked) - 1u);
    return 0u;
}
const FxPortHal *fx_port_hal(void) { return &g_hal; }
FxPortState *fx_port_state(void) { return 0; }
uint64_t fx_port_menu_observation_disconnect_epoch(int b) { (void)b; return 0u; }
void fx_linux_revoke(void) {}
void fx_ptp_init_target(FxPtp *p, const FxPtpIdentity *id) { (void)p; (void)id; }
const FxNativePtpDescriptor *fx_native_ptp_lookup(uint32_t op) { (void)op; return 0; }
void fx_native_ptp_session(uint32_t s) { (void)s; }
uint32_t fx_native_ptp_operations(uint8_t *o, uint32_t c, const uint8_t *ops) { (void)o;(void)c;(void)ops; return 0u; }
uint32_t fx_rtos_debug(const uint8_t *i, uint32_t b, uint8_t *o, uint32_t *c) { (void)i;(void)b;(void)o;(void)c; return 0u; }
uint32_t fx_linux_request(const uint8_t *i, uint32_t b, uint8_t *o, uint32_t *c) { (void)i;(void)b;(void)o;(void)c; return 0u; }
void fx_ptp_put32(uint8_t *o, uint32_t v) { (void)o;(void)v; }
int fx_port_menu_ptp_active(void) { return 0; }
FxPtp *fx_port_menu_ptp(void) { return 0; }
void fx_linux_tick(uint64_t s, uint32_t g, int e) { (void)s;(void)g;(void)e; }
int fx_linux_quiesced(void) { return 1; }
int fx_rtos_quiesced(void) { return 1; }
void fx_ptp_enable(FxPtp *p, int e) { (void)p;(void)e; }
uint32_t fx_ptp_poll(FxPtp *p, FxPtpBackend b, void *c) { (void)p;(void)b;(void)c; return 0u; }

int main(void) {
    assert(fx_port_startup_file_profile.open(fx_port_startup_file_profile.paths[1], 0u, 0u) == 1);
    assert(strcmp(g_opened, "B:\\FENESTRA\\S_236BBD.0") == 0);
    assert(fx_port_startup_file_profile.remove(fx_port_startup_file_profile.paths[0]) == 0u);
    assert(strcmp(g_unlinked, "B:\\FENESTRA\\B_236BBD.FLG") == 0);
    g_drive = 'A';
    assert(fx_port_startup_file_profile.open(fx_port_startup_file_profile.paths[2], 0u, 0u) == 1);
    assert(strcmp(g_opened, "A:\\FENESTRA\\S_236BBD.1") == 0);
    printf("STARTUP PROFILE ACTIVE DRIVE PASS\n");
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(stub_profile, encoding='utf-8')
            src = tdir / 'drv_harness.c'
            src.write_text(harness, encoding='utf-8')
            exe = tdir / ('drv_harness.exe' if os.name == 'nt' else 'drv_harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function', '-Wno-macro-redefined',
                '-DFX_CORE_PORT_DYNAMIC_DRIVE=1',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src"}', f'-I{ROOT / "src/platform/common"}',
                str(src),
                str(ROOT / 'src/platform/common/port_ptp_shell.c'),
                str(ROOT / 'src/memory.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)


if __name__ == '__main__':
    unittest.main()
