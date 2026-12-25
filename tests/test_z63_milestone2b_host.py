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

    /* 3. Grid override + stop rollback */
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
    fx_z63_module_services_stop_all();
    assert(fx_z63_grid_property(0x2001801u) == 0u);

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
    assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b_pwr, &own, 4u, &cookie, 0, 0) == FX_OK);

    /* 5. Shutter sound, orientation, highlight, af_subjects, af_prefer attach/detach sanity */
    uint32_t rest[] = {FX_Z63_MS_SHUTTER_SOUND, FX_Z63_MS_ORIENTATION, FX_Z63_MS_HIGHLIGHT, FX_Z63_MS_AF_SUBJECTS, FX_Z63_MS_AF_PREFER};
    for (uint32_t i = 0u; i < 5u; ++i) {
        FxNamedBinding b = make_b(rest[i]);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_ATTACH, &b, &own, 10u + i, &cookie, 0, 0) == FX_OK);
        assert(fx_z63_module_service_resource(0, FX_RESOURCE_DETACH, &b, &own, 10u + i, &cookie, 0, 0) == FX_OK);
    }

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
            src.write_text(HARNESS, encoding='utf-8')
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

static FxNamedBinding g_base_bindings[2];
static FxPlatform g_base_platform;
static FxStartupService g_startup;
static uint32_t g_last_startup_cmd;

const FxPlatform *fx_platform_target(void) { return &g_base_platform; }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
void fx_port_refresh_core(FxPortState *s) { (void)s; }
void fx_port_set_text_font_id(FxPortState *s, uint8_t fid) { (void)s; (void)fid; }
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
void fx_z63_core_svcs_init(FxZ63FeatureState *fs) { (void)fs; }
void fx_z63_gate_boot_from_card(FxPortState *s) { atomic_store(&fx_z63_fs(s)->gate.booted, 1u); }
int fx_z63_gate_save_to_card(FxPortState *s) { (void)s; return 0; }
void fx_z63_font_autoload(FxPortState *s) { (void)s; }
void fx_z63_font_detach(FxPortState *s) { (void)s; }
void fx_z63_module_services_stop_all(void) {}
void fx_z63_module_services_tick(void) {}
FxResult fx_z63_gate_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_menu_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_font_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_callback_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_card_config_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_file_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
FxResult fx_z63_module_service_resource(void *c, uint32_t o, const FxNamedBinding *b, FxPlatformOwner *w, uint64_t t, uint64_t *k, const FxServiceRequest *q, FxServiceReply *a) { (void)c;(void)o;(void)b;(void)w;(void)t;(void)k;(void)q;(void)a; return FX_OK; }
int fx_z63_lookup_text_lang(FxPortState *s, int32_t l, int32_t id, const uint16_t **t, uint32_t *b) { (void)s;(void)l;(void)id;(void)t;(void)b; return 0; }
int fx_z63_override_core_menu(FxPortState *s, const FxNativeMenuProfile *p, const uintptr_t cb[5], FxNativeEntry *out, uint32_t cap, uint32_t *cnt) { (void)s;(void)p;(void)cb;(void)out;(void)cap;(void)cnt; return 0; }
FxNativePage *fx_z63_lookup_page(FxPortState *s, uint32_t g, uint32_t id, int *h) { (void)s;(void)g;(void)id;(void)h; return 0; }
uint32_t fx_z63_row_value(FxPortState *s, const FxNativePage *pg, uint32_t r, int *en, int *h) { (void)s;(void)pg;(void)r;(void)en;(void)h; return 0; }
FxResult fx_extensions_stop(FxPlatformOwner *o) { (void)o; return FX_OK; }
FxResult fxi_platform_handle_binding(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a) { (void)o;(void)q;(void)a; return FX_OK; }
void fxi_platform_binding_memory(FxPlatformOwner *o) { (void)o; }
const FxNamedBinding *fx_platform_binding(const FxPlatformOwner *o, uint32_t i) { (void)o;(void)i; return 0; }
const FxNamedBinding *fx_platform_find(const FxPlatformOwner *o, const char *n) { (void)o;(void)n; return 0; }
extern const FxPortFeatureHooks fx_z63_feature_hooks;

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
    g_base_platform = (FxPlatform){
        .abi = FX_PLATFORM_ABI, .bindings = g_base_bindings, .count = 2u
    };
    static FxPortState st;
    memset(&st, 0, sizeof(st));
    assert(fx_z63_feature_hooks.on_state_init(&st) == 1);
    const FxPlatform *merged = fx_z63_feature_hooks.platform_view(&st, &g_base_platform);
    assert(merged && merged->count == 24u); /* 2 base + 22 new (camera.display.scene replaced in-place) */
    uint32_t scene_hits = 0u;
    for (uint32_t i = 0u; i < merged->count; ++i) {
        if (strcmp(merged->bindings[i].name, "camera.display.scene") == 0) {
            ++scene_hits;
            assert(merged->bindings[i].address == (uintptr_t)fx_z63_module_service_resource);
            assert(merged->bindings[i].capabilities == (FX_SDK_BINDING | FX_SDK_MENU));
            assert(merged->bindings[i].bytes == FX_Z63_MS_DISPLAY_SCENE);
        }
    }
    assert(scene_hits == 1u);
    FxPlatformOwner owner;
    memset(&owner, 0, sizeof(owner));
    assert(fx_platform_init(&owner, merged, 1u, 1u, FX_SDK_CAPS) == FX_OK);

    /* 2. Existing config (slot != UINT32_MAX): first_boot_synced stays 0 */
    FxZ63FeatureState *fs = fx_z63_fs(&st);
    atomic_store(&fs->gate.booted, 1u);
    atomic_store(&fs->gate.master_on, 1u);
    memset(&g_startup, 0, sizeof(g_startup));
    atomic_store(&g_startup.phase, FX_STARTUP_READY);
    g_startup.journal.slot = 0u;
    g_startup.automatic_attempted = 1u;
    g_last_startup_cmd = 0u;
    fx_z63_feature_hooks.on_loader_tick(&st);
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
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src"}', f'-I{ROOT / "src/platform/common"}',
                str(src),
                str(ROOT / 'src/platform/z63_c201/z63_features.c'),
                str(ROOT / 'src/platform.c'),
                str(ROOT / 'src/platform_ui_events.c'),
                str(ROOT / 'src/platform_ui_snapshot.c'),
                str(ROOT / 'src/platform_ui_store.c'),
                str(ROOT / 'src/binding_store.c'),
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
