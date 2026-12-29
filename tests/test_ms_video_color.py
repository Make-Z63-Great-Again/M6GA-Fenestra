"""Host & AArch64 freestanding verification for video_color_lut module services:
  - camera.video.color v2
  - camera.video.tone v1 (+ z63.tone v1 compat)
  - camera.video.log_display v2
"""
from __future__ import annotations
import json
import os

from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
CLANG = os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'clang.exe')
PLUGINS_VCL_SDK = Path(
    os.path.join(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')), 'video_color_lut', 'include', 'fenestra_z63_sdk.h')
)

RAW_ADDR_RE = re.compile(r'\b0x(?:40[0-9a-fA-F]{6}|41[0-9a-fA-F]{6}|44[0-9a-fA-F]{6}|a0[0-9a-fA-F]{7})(?:[uUlL]*)\b', re.I)

INCLUDES = [
    ROOT / 'include',
    ROOT / 'src',
    ROOT / 'src/platform/common',
    MS,
    MS / 'port_abi',
]

def port_inputs(tmp: str) -> list[str]:
    path = Path(tmp)
    (path / 'platform_port_profile.h').write_text('#define FX_PORT_SETUP_STOCK_ROW_COUNT 1u\n')
    (path / 'card_port_routes.h').write_text('''
static const FxPortRoute fx_card_port_routes[] = {
    {0x100u, Z63_VC_LOG_RGB_COPY_SITE, Z63_VC_LOG_RGB_COPY_STOCK, 1, 0},
    {0x200u, Z63_VC_LOG_NLG_A_SITE, Z63_VC_LOG_NLG_A_STOCK, 1, 0},
    {0x300u, Z63_VC_LOG_NLG_B_SITE, Z63_VC_LOG_NLG_B_STOCK, 1, 0},
    {0x400u, Z63_VC_LOG_M1_SITE0, Z63_VC_LOG_M1_STOCK0, 1, 0},
    {0x500u, Z63_VC_LOG_M1_SITE1, Z63_VC_LOG_M1_STOCK1, 1, 0},
    {0x600u, Z63_VC_LOG_COLR_COPY_SITE, Z63_VC_LOG_COLR_COPY_STOCK, 1, 0},
};
''')
    return ['-DFX_CARD_PORT_INPUTS=1', f'-I{tmp}']

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "video_color_internal.h"
#include "../native_menus/video_native_pages.h"

static FxZ63VideoNativeCallbacks g_captured_vn_cbs;
static int g_vn_cbs_set;
void fx_z63_video_native_set_callbacks(const FxZ63VideoNativeCallbacks *cbs) {
    if (cbs) { g_captured_vn_cbs = *cbs; g_vn_cbs_set = 1; }
}
extern void fx_z63_video_color_bind_native(uint32_t text_slog3, uint32_t text_log3g10,
                                           uint32_t text_help);

extern const FxZ63ModuleService fx_z63_log_curve_query_service, fx_z63_video_photo_log_service;

/* --- Test stubs for firmware.h & services.h --- */
static int g_master_on = 1;
static int g_ready = 1, g_color_gate = 1;
static uint8_t g_va_index, g_va_cache;
static int g_va_mapped = 1;
static uint32_t g_va_variant;
static uint64_t g_index_slot;
static uint32_t g_stock_id;
static int g_r3d_selected;
static uint32_t g_hud[5];
int fx_z63_r3d_ne_selected(void) { return g_r3d_selected; }
extern void fx_z63_r3d_ne_hud(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
void fx_test_r3d_ne_hud_draw(uint32_t item, uint32_t front, uint32_t back, uint32_t fill, uint32_t edge) {
    g_hud[0] = item; g_hud[1] = front; g_hud[2] = back; g_hud[3] = fill; g_hud[4] = edge;
}
static unsigned g_disp_menu_changes;
void fx_z63_log_display_menu_changed(void) { ++g_disp_menu_changes; }
void fx_log_stock_index(const uint32_t *id, VcLogIndex *out) {
    (void)out;
    g_stock_id = *id;
}
int fx_z63_app_ready(void) { return g_ready; }
FxPortState *fx_port_state(void) { static FxPortState s; s.feature_state = &s; return &s; }
int fx_z63_gate_get_feature(struct FxZ63FeatureState *fs, uint32_t id) {
    return fs && id == 14u && g_color_gate;
}
static int g_live;
static uint32_t g_veneer[6] = {0xa9bf47f0u, 0x58000070u, 0xd61f0200u, 0xd503201fu, 0, 0};
static uint32_t g_route_word = 0x14000000u; /* synthetic B = FW_ROUTE_READY */
static uint64_t g_fail_site = 0u;

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    static const uint32_t k_ready = 0x14000000u;
    if (at == Z63_VC_VA_CACHE_BYTE) {
        assert(bytes == 1u);
        return g_va_mapped ? &g_va_cache : NULL;
    }
    if (at == Z63_VC_VA_INDEX_BYTE) return &g_va_index;
    if (at == Z63_VC_HUD_INDEX_SLOT) return (const volatile uint8_t *)&g_index_slot;
    if (at == Z63_VC_VA_VARIANT_WORD) return (const volatile uint8_t *)&g_va_variant;
    if (g_fail_site && at == g_fail_site)
        return (const volatile uint8_t *)&g_route_word;
    if (g_live) {
        static const uint64_t sites[] = {
            Z63_VC_LOG_RGB_COPY_SITE, Z63_VC_LOG_NLG_A_SITE, Z63_VC_LOG_NLG_B_SITE,
            Z63_VC_LOG_M1_SITE0, Z63_VC_LOG_M1_SITE1, Z63_VC_LOG_COLR_COPY_SITE,
        };
        static const uint32_t stock[] = {
            Z63_VC_LOG_RGB_COPY_STOCK, Z63_VC_LOG_NLG_A_STOCK, Z63_VC_LOG_NLG_B_STOCK,
            Z63_VC_LOG_M1_STOCK0, Z63_VC_LOG_M1_STOCK1, Z63_VC_LOG_COLR_COPY_STOCK,
        };
        static uint32_t bl;
        for (unsigned i = 0; i < sizeof(sites) / sizeof(sites[0]); ++i) {
            const uint64_t veneer = (sites[i] & ~7ULL) - 4096u;
            if (at == sites[i]) {
                bl = 0x94000000u | ((uint32_t)((veneer - sites[i]) / 4u) & 0x03ffffffu);
                return (const volatile uint8_t *)(g_live == 1 ? &stock[i] : &bl);
            }
            if (at == veneer && bytes == 24u) {
                g_veneer[4] = (i + 1u) * 0x100u;
                return (const volatile uint8_t *)g_veneer;
            }
        }
    }
    return (const volatile uint8_t *)&k_ready;
}

/* --- Mock native setting store --- */
static uint32_t g_kv_keys[8] = {
    FX_Z63_TONE_KEY_FILE_TYPE,
    FX_Z63_TONE_KEY_TONE_PRORES,
    FX_Z63_TONE_KEY_TONE_H265,
    FX_Z63_TONE_KEY_VIEW_ASSIST,
    FX_Z63_TONE_KEY_MONITOR_VOLUME,
    FX_Z63_TONE_KEY_NRAW_QUALITY,
    FX_Z63_TONE_KEY_PHOTO_CONTEXT,
    FX_Z63_TONE_KEY_PHOTO_TONE,
};
static uint32_t g_kv_vals[8] = { 3u, 0u, 0u, 1u, 5u, 0u, 1u, 0u };
static int g_force_set_mismatch = 0;

uint32_t fx_z63_vc_native_get(uint32_t key, uint32_t *value) {
    if (!value) return 0u;
    for (int i = 0; i < 8; ++i) {
        if (g_kv_keys[i] == key) { *value = g_kv_vals[i]; return 1u; }
    }
    return 0u;
}
uint32_t fx_z63_vc_native_set(uint32_t key, uint32_t value) {
    if (g_force_set_mismatch) return 1u; /* pretend write ok without updating */
    for (int i = 0; i < 8; ++i) {
        if (g_kv_keys[i] == key) { g_kv_vals[i] = value; return 1u; }
    }
    return 0u;
}

/* --- Mock stock trampolines used by video_color_svc & video_log_display_svc --- */
static const char *g_last_disp_label = NULL;
static uint32_t g_last_disp_slot = 0u, g_last_disp_group = 0u;
uint64_t fx_z63_log_display_stock_label(const char *s, uint32_t slot, uint32_t group) {
    g_last_disp_label = s;
    g_last_disp_slot = slot;
    g_last_disp_group = group;
    return 0x1234u;
}
uint32_t fx_z63_log_stock_nctg_tag(void *src, void *dst) {
    (void)src;
    uint32_t v = 2u;
    memcpy((uint8_t *)dst + 0xb0u, &v, 4u);
    return 1u;
}
uint32_t fx_z63_log_stock_nctg_name(void *src, void *dst) {
    (void)src;
    memset((uint8_t *)dst + 0x360u, 'X', 20u);
    return 1u;
}

void *fx_z63_log_stock_colr_copy(void *dst, const void *src, uint32_t bytes) {
    return memcpy(dst, src, bytes);
}

/* --- Mock dual-cave + 3-slot memory backend for z63.log_curve --- */
static uint32_t g_slot_words[3] = {
    Z63_VC_LOG_RGB_COPY_STOCK,
    Z63_VC_LOG_NLG_A_STOCK,
    Z63_VC_LOG_NLG_B_STOCK,
};
static uint8_t g_caves[2][FX_Z63_LOG_CURVE_CAVE_SIZE];
static int g_mock_writable = 1;

static uint32_t mock_rd32(void *ctx, uint64_t va) {
    (void)ctx;
    if (va == Z63_VC_LOG_RGB_COPY_SITE) return g_slot_words[0];
    if (va == Z63_VC_LOG_NLG_A_SITE)    return g_slot_words[1];
    if (va == Z63_VC_LOG_NLG_B_SITE)    return g_slot_words[2];
    uint32_t v = 0u;
    if (va >= Z63_VC_LOG_CAVE_LOG3G10 && va + 4u <= Z63_VC_LOG_CAVE_LOG3G10 + FX_Z63_LOG_CURVE_CAVE_SIZE) {
        memcpy(&v, g_caves[0] + (va - Z63_VC_LOG_CAVE_LOG3G10), 4u);
        return v;
    }
    if (va >= Z63_VC_LOG_CAVE_SLOG3 && va + 4u <= Z63_VC_LOG_CAVE_SLOG3 + FX_Z63_LOG_CURVE_CAVE_SIZE) {
        memcpy(&v, g_caves[1] + (va - Z63_VC_LOG_CAVE_SLOG3), 4u);
        return v;
    }
    return 0u;
}
static int32_t mock_patch32(void *ctx, uint64_t va, uint32_t val) {
    (void)ctx;
    if (va == Z63_VC_LOG_RGB_COPY_SITE) { g_slot_words[0] = val; return 0; }
    if (va == Z63_VC_LOG_NLG_A_SITE)    { g_slot_words[1] = val; return 0; }
    if (va == Z63_VC_LOG_NLG_B_SITE)    { g_slot_words[2] = val; return 0; }
    if (va >= Z63_VC_LOG_CAVE_LOG3G10 && va + 4u <= Z63_VC_LOG_CAVE_LOG3G10 + FX_Z63_LOG_CURVE_CAVE_SIZE) {
        memcpy(g_caves[0] + (va - Z63_VC_LOG_CAVE_LOG3G10), &val, 4u);
        return 0;
    }
    if (va >= Z63_VC_LOG_CAVE_SLOG3 && va + 4u <= Z63_VC_LOG_CAVE_SLOG3 + FX_Z63_LOG_CURVE_CAVE_SIZE) {
        memcpy(g_caves[1] + (va - Z63_VC_LOG_CAVE_SLOG3), &val, 4u);
        return 0;
    }
    return -1;
}
static int mock_writable(void *ctx, uint64_t va, uint32_t bytes) {
    (void)ctx; (void)va; (void)bytes;
    return g_mock_writable;
}
static const FxZ63LogCurveIo k_mock_io = {
    .ctx = NULL,
    .read32 = mock_rd32,
    .patch32 = mock_patch32,
    .patch_block = NULL,
    .writable = mock_writable,
};

static void test_video_tone(void) {
    FxPlatformOwner own = {0};
    FxServiceRequest q; FxServiceReply a;
    fx_z63_video_tone_reset();

    /* Closed whitelist rejects unknown key */
    assert(fx_z63_tone_key_allowed(FX_Z63_TONE_KEY_TONE_H265) == 1);
    assert(fx_z63_tone_key_allowed(FX_Z63_TONE_KEY_PHOTO_TONE) == 1);
    assert(fx_z63_tone_key_allowed(0xdeadbeefu) == 0);

    FxZ63VideoToneRequest req = {0xdeadbeefu, 0u};
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_video_tone_service.call(&own, FX_Z63_VIDEO_TONE_GET, &q, &a) == FX_CAPABILITY);

    /* GET returns value + generation=1 */
    req.key = FX_Z63_TONE_KEY_TONE_H265; req.value = 0u;
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_video_tone_service.call(&own, FX_Z63_VIDEO_TONE_GET, &q, &a) == FX_OK);
    FxZ63VideoToneState st;
    assert(a.bytes == sizeof(st));
    memcpy(&st, a.data, sizeof(st));
    assert(st.value == 0u && st.generation == 1u);

    /* CAS with stale gen fails */
    FxZ63VideoToneCas cas = {FX_Z63_TONE_KEY_TONE_H265, 2u, 99u, 0u};
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &cas, sizeof(cas)); q.bytes = sizeof(cas);
    assert(fx_z63_video_tone_service.call(&own, FX_Z63_VIDEO_TONE_CAS, &q, &a) == FX_STALE);

    /* CAS with matching gen advances generation */
    cas.expected_generation = 1u;
    memcpy(q.data, &cas, sizeof(cas)); q.bytes = sizeof(cas);
    assert(fx_z63_video_tone_service.call(&own, FX_Z63_VIDEO_TONE_CAS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.value == 2u && st.generation == 2u);

    /* Readback mismatch returns FX_INTEGRITY and does not advance gen */
    g_force_set_mismatch = 1;
    req.key = FX_Z63_TONE_KEY_TONE_H265; req.value = 1u;
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_video_tone_service.call(&own, FX_Z63_VIDEO_TONE_SET, &q, &a) == FX_INTEGRITY);
    g_force_set_mismatch = 0;

    /* z63.tone v1 compatibility */
    uint32_t kv[2] = {FX_Z63_TONE_KEY_TONE_H265, 0u};
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, kv, sizeof(kv)); q.bytes = sizeof(kv);
    assert(fx_z63_tone_compat_call(FX_Z63_TONE_GET, &q, &a) == FX_OK);
    uint32_t got = 0u; memcpy(&got, a.data, 4u);
    assert(a.bytes == 4u && got == 2u);
    kv[1] = 0u;
    memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_tone_compat_call(FX_Z63_TONE_SET, &q, &a) == FX_OK && a.bytes == 0u);
    assert(g_kv_vals[2] == 0u);

    /* Master off rejects writes */
    g_master_on = 0;
    assert(fx_z63_tone_compat_call(FX_Z63_TONE_SET, &q, &a) == FX_INTERRUPTED);
    g_master_on = 1;
}

static void test_log_display(void) {
    FxPlatformOwner own = {0};
    FxServiceRequest q; FxServiceReply a;
    int32_t detail = -1;
    fx_z63_log_display_reset();

    assert(fx_z63_log_display_routes_check(&detail) == 0u && detail == 0);

    /* Op 1 rejected */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_video_log_display_service.call(&own, 1u, &q, &a) == FX_ARGUMENT);

    /* Commit without config fails with FX_STATE */
    assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, &q, &a) == FX_STATE);

    /* Config + commit publishes labels for slots 2/3 */
    FxZ63LogDisplayConfig cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.selected = 1u;
    memcpy(cfg.label[0], "S-Log3", 7u);
    memcpy(cfg.label[1], "S-Log3-P", 9u);
    memcpy(q.data, &cfg, sizeof(cfg)); q.bytes = sizeof(cfg);
    assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &q, &a) == FX_OK);

    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    unsigned ch_before = g_disp_menu_changes;
    assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, &q, &a) == FX_OK);
    assert(a.value[0] == 2u && g_disp_menu_changes == ch_before + 1u);

    assert(fx_z63_log_display_label("N-Log", 2u, 70u) == 0x1234u);
    assert(strcmp(g_last_disp_label, "S-Log3") == 0 && g_last_disp_slot == 2u && g_last_disp_group == 70u);
    assert(fx_z63_log_display_label("N-Log", 3u, 70u) == 0x1234u);
    assert(strcmp(g_last_disp_label, "S-Log3-P") == 0);
    /* Non-N-Log or other group passes through */
    assert(fx_z63_log_display_label("HLG", 2u, 70u) == 0x1234u);
    assert(strcmp(g_last_disp_label, "HLG") == 0);

    /* Status check */
    assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_STATUS, &q, &a) == FX_OK);
    FxZ63LogDisplayStatus st; memcpy(&st, a.data, sizeof(st));
    assert(st.generation == 2u && st.flags == 1u);

    assert(!fx_log_fill());
    g_kv_vals[2] = FX_Z63_VIDEO_COLOR_TONE_LOG;
    for (uint32_t type = 1u; type <= 2u; ++type) {
        cfg.selected = type;
        memcpy(q.data, &cfg, sizeof(cfg)); q.bytes = sizeof(cfg);
        assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_CONFIG, &q, &a) == FX_OK);
        q.bytes = 0u;
        assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_COMMIT, &q, &a) == FX_OK);
        assert(!fx_log_fill()); /* previous curve does not match */
        FxZ63VideoColorCurve curve = {0};
        curve.type = type;
        vc_i_live_log_publish(&curve);
        uint32_t fill = type == 1u ? 0x7015u : 0x7017u;
        for (uint32_t i = 0; i < 2; ++i) {
            g_kv_vals[3] = i;
            assert(fx_log_fill() == fill);
            uint32_t id = fill + i;
            VcLogIndex idx = {0};
            fx_log_index(&id, &idx);
            assert(idx.flags == 0x100 && idx.bytes > 24 && !memcmp(idx.data, "\x89PNG", 4));
            assert(idx.data[19] == 64 + 4 * i && idx.data[23] == 32 + 4 * i);
            uint32_t obj[48] = {0};
            obj[37] = 1; obj[38] = id;
            VcLogValue val = {0};
            g_index_slot = 0;
            fx_log_value(obj, 0xe700, &val);
            assert(!val.data);
            g_index_slot = Z63_VC_HUD_INDEX_READY;
            fx_log_value(obj, 0xe700, &val);
            assert(val.data == idx.data && val.bytes == idx.bytes);
        }
        g_kv_vals[6] = 0u; assert(!fx_log_fill()); g_kv_vals[6] = 1u;
        g_color_gate = 0; assert(!fx_log_fill()); g_color_gate = 1;
        g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_PRORES; assert(!fx_log_fill());
        g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_H265_10;
        g_kv_vals[2] = 0; assert(!fx_log_fill());
        g_kv_vals[2] = 1; assert(!fx_log_fill());
        g_kv_vals[2] = FX_Z63_VIDEO_COLOR_TONE_LOG;
    }
    uint32_t stock = 0x7014;
    VcLogIndex idx = {0};
    fx_log_index(&stock, &idx);
    assert(g_stock_id == stock && !idx.data);

    /* stop() clears active config */
    fx_z63_video_log_display_service.stop();
    assert(fx_z63_log_display_config(NULL) == NULL);
    assert(!fx_log_fill());
    vc_i_live_log_publish(NULL);
    g_kv_vals[2] = 0;
    assert(fx_z63_log_display_label("N-Log", 2u, 70u) == 0x1234u);
    assert(strcmp(g_last_disp_label, "N-Log") == 0);
}

static void test_video_color(void) {
    FxPlatformOwner own = {0};
    FxServiceRequest q; FxServiceReply a;
    int32_t detail = -1;

    fx_z63_video_color_reset();
    fx_z63_video_tone_reset();
    g_kv_vals[2] = 0u; /* tone H265 = SDR */
    g_kv_vals[3] = 1u; /* View Assist = ON */
    g_slot_words[0] = Z63_VC_LOG_RGB_COPY_STOCK;
    g_slot_words[1] = Z63_VC_LOG_NLG_A_STOCK;
    g_slot_words[2] = Z63_VC_LOG_NLG_B_STOCK;
    memset(g_caves, 0, sizeof(g_caves));

    assert(fx_z63_video_color_routes_check(&detail) == 0u && detail == 0);
    fx_z63_log_curve_set_io(&k_mock_io);
    assert(fx_z63_log_curve_detect(0) == 0);

    /* Reject bad reserved & N-Log custom curve */
    FxZ63VideoColorCurve curve;
    memset(&curve, 0, sizeof(curve));
    curve.type = FX_Z63_LOG_CURVE_NLOG;
    curve.curve_kind = FX_Z63_VIDEO_COLOR_CURVE_CUSTOM;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &curve, sizeof(curve)); q.bytes = sizeof(curve);
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_STAGE_CURVE, &q, &a) == FX_ARGUMENT);

    /* Stage S-Log3 custom curve with stock name */
    memset(&curve, 0, sizeof(curve));
    curve.type = FX_Z63_LOG_CURVE_SLOG3;
    curve.curve_kind = FX_Z63_VIDEO_COLOR_CURVE_CUSTOM;
    curve.name_kind = FX_Z63_VIDEO_COLOR_NAME_STOCK;
    memcpy(curve.curve, fx_z63_log_curve_base(FX_Z63_LOG_CURVE_SLOG3), sizeof(curve.curve));
    memcpy(q.data, &curve, sizeof(curve)); q.bytes = sizeof(curve);
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_STAGE_CURVE, &q, &a) == FX_OK);

    /* Stage View Assist record */
    FxZ63VideoColorViewAssist va;
    memset(&va, 0, sizeof(va));
    va.log_type = FX_Z63_LOG_CURVE_SLOG3;
    va.record[0] = 1u; va.record[1] = 1u; va.record[2] = 0x5au;
    memcpy(q.data, &va, sizeof(va)); q.bytes = sizeof(va);
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST, &q, &a) == FX_OK);

    /* ProRes refuses custom S-Log3 (FX_CAPABILITY) */
    FxZ63VideoColorCommit cm = {
        FX_Z63_VIDEO_COLOR_FILE_PRORES, FX_Z63_LOG_CURVE_SLOG3,
        FX_Z63_VIDEO_COLOR_TONE_LOG, 0u, 1u, 0u
    };
    memcpy(q.data, &cm, sizeof(cm)); q.bytes = sizeof(cm);
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);

    /* Recording busy rejects commit */
    cm.file_type = FX_Z63_VIDEO_COLOR_FILE_H265_10;
    memcpy(q.data, &cm, sizeof(cm));
    fx_z63_recording_begin();
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_BUSY);
    fx_z63_recording_stopped();

    g_ready = 0;
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);
    g_ready = 1;
    g_color_gate = 0;
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);
    g_color_gate = 1;
    cm.log_type = FX_Z63_LOG_CURVE_LOG3G10;
    memcpy(q.data, &cm, sizeof(cm));
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_ARGUMENT);
    cm.log_type = FX_Z63_LOG_CURVE_SLOG3;
    memcpy(q.data, &cm, sizeof(cm));
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_PRORES;
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_STALE);
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_H265_10;
    assert(fx_z63_log_curve_detect(0) == 0 && g_kv_vals[2] == 0u);

    assert(g_va_cache == 0u);
    /* Commit succeeds: arms 3 BL slots in S-Log3 cave, sets tone=2, publishes VA & pipeline */
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_OK);
    assert(a.value[0] == 2u && a.value[1] == FX_Z63_LOG_CURVE_SLOG3);
    assert(g_va_cache == 0xffu);
    g_va_cache = g_va_index;
    assert(fx_z63_log_curve_detect(0) == (int)FX_Z63_LOG_CURVE_SLOG3);
    assert(g_kv_vals[2] == FX_Z63_VIDEO_COLOR_TONE_LOG);
    assert(fx_z63_video_color_pure_log_type() == FX_Z63_LOG_CURVE_SLOG3);
    assert(fx_z63_log_pipeline_active_type() == FX_Z63_LOG_CURVE_SLOG3);

    /* Verify cave BL slots are BL opcodes (0x94xxxxxx), never B (0x14xxxxxx) */
    for (int i = 0; i < 3; ++i)
        assert((g_slot_words[i] >> 26) == 0x25u);

    /* View Assist table hook returns published slot pointer */
    g_kv_vals[6] = 0u;
    for (unsigned table = 0; table < 3; ++table) assert(!fx_z63_view_assist_table(table));
    g_kv_vals[6] = 1u;
    uint64_t slot_ptr = fx_z63_view_assist_table(0u);
    assert(slot_ptr != 0u);
    const uint8_t *rec = (const uint8_t *)(uintptr_t)(*(const uint64_t *)(uintptr_t)slot_ptr);
    assert(rec[0] == 1u && rec[1] == 1u && rec[2] == 0x5au);
    assert(*(const uintptr_t *)fx_z63_view_assist_table(1u) == (uintptr_t)(rec + 0x18));
    assert(*(const uintptr_t *)fx_z63_view_assist_table(2u) == (uintptr_t)(rec + 0x98));
    g_va_index = 2u;
    assert(!fx_z63_view_assist_table(0u));
    g_va_index = 0u;
    g_va_variant = 2u;
    assert(!fx_z63_view_assist_table(1u));
    g_va_variant = 1u;
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_PRORES;
    assert(!fx_z63_view_assist_table(0u));
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_H265_10;
    g_kv_vals[2] = 1u;
    assert(!fx_z63_view_assist_table(2u));
    g_kv_vals[2] = 2u;
    g_kv_vals[3] = 0u;
    assert(!fx_z63_view_assist_table(0u));
    g_kv_vals[3] = 1u;
    assert(fx_z63_view_assist_table(0u) == slot_ptr);
    q.bytes = 0u;
    fx_z63_recording_begin();
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_RESTORE, &q, &a) == FX_BUSY);
    assert(fx_z63_view_assist_table(0u) == slot_ptr);
    fx_z63_recording_stopped();

    /* H.265 S-Log3 does not relabel ProRes, even after switching formats. */
    assert(strcmp(fx_z63_log_label_filter("N-Log"), "S-Log3") == 0);
    uint64_t len = 0x16u;
    const void *key = (const void *)(uintptr_t)Z63_VC_PRORES_NLOG_KEY;
    assert(fx_z63_log_prores_copy_filter(key, &len) == key && len == 0x16u);
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_PRORES;
    g_kv_vals[1] = FX_Z63_VIDEO_COLOR_TONE_LOG;
    assert(fx_z63_log_prores_copy_filter(key, &len) == key && len == 0x16u);
    assert(fx_z63_log_prores_next_adjust(0x20u) == 0x20u);
    g_kv_vals[1] = 0u;
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_H265_10;
    uint8_t nctg[0x400] = {0};
    fx_z63_log_nctg_tone_tag(NULL, nctg);
    uint32_t tag = 0u; memcpy(&tag, nctg + 0xb0u, 4u);
    assert(tag == 1u);
    fx_z63_log_nctg_pc_name(NULL, nctg);
    assert(strcmp((const char *)(nctg + 0x360u), "S-Log3") == 0);

    /* M1 3x3 identity transform check */
    int16_t mat[9] = { 32767, 0, 0,  0, 32767, 0,  0, 0, 32767 };
    fx_z63_log_m1_transform_3x3(mat, FX_Z63_LOG_CURVE_SLOG3);
    assert(mat[0] > 32000 && mat[4] > 25000 && mat[8] > 29000);

    /* UI mailbox roundtrip + FX_EMPTY when idle */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_UI_POLL, &q, &a) == FX_EMPTY);
    assert(fx_z63_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_SCAN, 1u) == 1);
    assert(fx_z63_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_SCAN, 2u) == 1); /* coalesced */
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_UI_POLL, &q, &a) == FX_OK);
    FxZ63VideoColorCommand cmd; memcpy(&cmd, a.data, sizeof(cmd));
    assert(cmd.op == FX_Z63_VIDEO_COLOR_UI_SCAN && cmd.arg0 == 2u);
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_UI_POLL, &q, &a) == FX_EMPTY);

    /* Independent photo_log helper cache */
    FxZ63PhotoLogCache pc;
    memset(&pc, 0, sizeof(pc));
    pc.enable = 1u; pc.curve[0] = 0x1234u;
    uint32_t pgen = 0u;
    assert(fx_z63_video_color_photo_log_publish(&pc, &pgen) == FX_OK && pgen == 2u);
    const FxZ63PhotoLogCache *pcur = fx_z63_video_color_photo_log_active(&pgen);
    assert(pcur && pcur->enable == 1u && pcur->curve[0] == 0x1234u && pgen == 2u);
    (void)fx_z63_video_color_photo_log_clear();
    assert(fx_z63_video_color_photo_log_active(NULL) == NULL);

    /* stop() rolls back curve slots, tone, VA and pipeline to stock */
    fx_z63_video_color_service.stop();
    assert(fx_z63_log_curve_detect(0) == 0);
    assert(g_kv_vals[2] == 0u);
    assert(fx_z63_video_color_pure_log_type() == 0u);
    assert(fx_z63_log_pipeline_active_type() == 0u);
    assert(fx_z63_view_assist_table(0u) == 0u);

    assert(g_va_cache == 0xffu);
    g_va_cache = g_va_index;
    vc_i_va_clear_active();
    assert(g_va_cache == g_va_index);

    /* Same native selection, different record. Do not touch a stills or invalid display. */
    uint8_t sample[FX_Z63_VIDEO_COLOR_VA_BYTES] = {1u, 1u};
    g_kv_vals[6] = 0u;
    vc_i_va_publish_staged(FX_Z63_VIDEO_COLOR_FILE_H265_10, sample);
    vc_i_va_clear_active();
    g_kv_vals[6] = 1u;
    g_va_variant = 2u;
    vc_i_va_publish_staged(FX_Z63_VIDEO_COLOR_FILE_H265_10, sample);
    g_va_variant = 0u;
    g_va_mapped = 0;
    vc_i_va_clear_active();
    g_va_mapped = 1;
    g_kv_vals[3] = 0u;
    vc_i_va_publish_staged(FX_Z63_VIDEO_COLOR_FILE_H265_10, sample);
    g_kv_vals[3] = 1u;
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_PRORES;
    vc_i_va_clear_active();
    g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_H265_10;
    assert(g_va_cache == g_va_index);
    vc_i_va_publish_staged(FX_Z63_VIDEO_COLOR_FILE_H265_10, sample);
    assert(g_va_cache == 0xffu);
    g_va_cache = g_va_index;
    sample[2] = 42u;
    vc_i_va_publish_staged(FX_Z63_VIDEO_COLOR_FILE_H265_10, sample);
    assert(g_va_cache == 0xffu);
    g_va_cache = g_va_index;
    vc_i_va_clear_active();
    assert(g_va_cache == 0xffu);

    /* Route check detects the missing View Assist matrix hook. */
    g_fail_site = Z63_VC_VA_MATRIX_SITE;
    g_route_word = Z63_VC_VA_MATRIX_STOCK;
    assert(fx_z63_video_color_routes_check(&detail) == 2u && detail == 12);
    g_fail_site = 0u;
    g_route_word = 0x14000000u;

    /* Native 0x116/0x117 master gate must NOT be coupled to video_color_lut gate */
    g_vn_cbs_set = 0;
    memset(&g_captured_vn_cbs, 0, sizeof(g_captured_vn_cbs));
    fx_z63_video_color_bind_native(100u, 101u, 102u);
    assert(g_vn_cbs_set == 1 && g_captured_vn_cbs.is_master_on && g_captured_vn_cbs.logs_mask);
    g_master_on = 1; g_color_gate = 0; g_kv_vals[0] = FX_Z63_VIDEO_COLOR_FILE_H265_10;
    g_ready = 0;
    assert(g_captured_vn_cbs.is_master_on(NULL) == 0);
    g_ready = 1;
    assert(g_captured_vn_cbs.is_master_on(NULL) == 1);
    assert(g_captured_vn_cbs.logs_mask(NULL) == 0);
    g_color_gate = 1;
    /* videocol stopped (ui_seq == 0): must hide custom Log rows to avoid ghost choices */
    assert(g_captured_vn_cbs.logs_mask(NULL) == 0);
    FxZ63VideoColorView pub = {.flags = FX_Z63_VIDEO_COLOR_VIEW_ACTIVE, .log_type = 0u};
    q.bytes = sizeof(pub); memcpy(q.data, &pub, sizeof(pub));
    assert(fx_z63_video_color_service.call(&own, FX_Z63_VIDEO_COLOR_UI_VIEW, &q, &a) == FX_OK);
    assert(g_captured_vn_cbs.logs_mask(NULL) == 0x6);
    {
        unsigned ch0 = g_disp_menu_changes;
        q.bytes = 0u;
        assert(fx_z63_video_log_display_service.call(&own, FX_Z63_VIDEO_LOG_DISPLAY_CLEAR, &q, &a) == FX_OK);
        assert(g_disp_menu_changes == ch0 + 1u);
    }
    g_master_on = 0;
    assert(g_captured_vn_cbs.is_master_on(NULL) == 0);
    g_master_on = 1;
}

static void test_copy_hooks(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q = {0}, query = {0};
    FxServiceReply a = {0};
    const FxZ63ModuleService *color = &fx_z63_video_color_service;
    fx_z63_video_color_reset();
    g_live = 1; /* Stock memcpy sites, without injected curve I/O. */
    assert(fx_z63_log_curve_query_service.shared(FX_RESOURCE_CALL, &own, 2u, &query, &a) == FX_OK);
    assert(a.value[0] == 0u && !a.bytes);
    FxZ63VideoColorCurve curve = {.type = 2u, .name_kind = FX_Z63_VIDEO_COLOR_NAME_STOCK};
    curve.curve[228] = 0x8000u;
    q.bytes = sizeof(curve); memcpy(q.data, &curve, sizeof(curve));
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_STAGE_CURVE, &q, &a) == FX_ARGUMENT);
    for (unsigned i = 0; i < 229u; ++i) curve.curve[i] = (uint16_t)(i * 127u);
    memcpy(q.data, &curve, sizeof(curve));
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_STAGE_CURVE, &q, &a) == FX_OK);
    FxZ63VideoColorCommit cm = {3u, 2u, 2u, 0u, 1u, 0u};
    q.bytes = sizeof(cm); memcpy(q.data, &cm, sizeof(cm));
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);
    g_live = 2;
    g_veneer[0] ^= 1u;
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);
    g_veneer[0] ^= 1u;
    assert(g_kv_vals[2] == 0u && !vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u));
    g_fail_site = Z63_VC_LOG_M1_SITE1;
    g_route_word = 0x94000000u; /* Foreign BL also fails ownership validation. */
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);
    g_fail_site = Z63_VC_LOG_COLR_COPY_SITE;
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_CAPABILITY);
    g_fail_site = 0u;
    g_route_word = 0x14000000u;
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_OK);

    const int16_t stock_m1[9] = {512, 0, 0, 0, 512, 0, 0, 0, 512};
    int16_t m1_expected[9];
    int16_t m1_out[18] = {0};
    uint32_t m1_cfg[0xbcu / sizeof(uint32_t)] = {0};
    const void *m1_ctx[0xa8u / sizeof(void *)] = {0};
    m1_ctx[0x40u / sizeof(void *)] = m1_cfg;
    m1_ctx[0xa0u / sizeof(void *)] = m1_out;
    m1_cfg[0xb8u / sizeof(uint32_t)] = 1u;
    memcpy(m1_expected, stock_m1, sizeof(stock_m1));
    fx_z63_log_m1_transform_3x3(m1_expected, FX_Z63_LOG_CURVE_LOG3G10);
    assert(memcmp(m1_expected, stock_m1, sizeof(stock_m1)) != 0);
    memcpy(m1_out + 9, stock_m1, sizeof(stock_m1));
    fx_z63_log_m1_post(m1_ctx);
    assert(memcmp(m1_out + 9, m1_expected, sizeof(m1_expected)) == 0);

    uint32_t nctg[0x400u / sizeof(uint32_t)] = {0};
    fx_z63_log_nctg_pc_name(NULL, nctg);
    assert(strcmp((const char *)nctg + 0x360u, "Log3G10") == 0);
    fx_z63_log_nctg_tone_tag(NULL, nctg);
    assert(nctg[0xb0u / sizeof(uint32_t)] == 1u);

    const uint8_t stock_nclc[] = {'n','c','l','c', 0,1, 0,1, 0,0};
    const uint8_t stock_nclx[] = {'n','c','l','x', 0,1, 0,1, 0,0, 0x80};
    const uint8_t log_nclc[] = {'n','c','l','c', 0,2, 0,2, 0,2};
    const uint8_t log_nclx[] = {'n','c','l','x', 0,2, 0,2, 0,2, 0x80};
    uint8_t colr[12] = {0};
    assert(fx_z63_log_colr_copy_gate(colr, stock_nclc, sizeof(stock_nclc)) == colr);
    assert(memcmp(colr, stock_nclc, sizeof(stock_nclc)) == 0);
    fx_z63_recording_begin();
    colr[11] = 0xa5u;
    fx_z63_log_colr_copy_gate(colr, stock_nclc, sizeof(stock_nclc));
    assert(memcmp(colr, log_nclc, sizeof(log_nclc)) == 0);
    fx_z63_log_colr_copy_gate(colr, stock_nclx, sizeof(stock_nclx));
    assert(memcmp(colr, log_nclx, sizeof(log_nclx)) == 0 && colr[11] == 0xa5u);
    fx_z63_log_colr_copy_gate(colr, stock_nclx, sizeof(stock_nclc));
    assert(memcmp(colr, stock_nclx, sizeof(stock_nclc)) == 0);
    fx_z63_recording_stopped();

    g_kv_vals[6] = 0u;
    memcpy(m1_out + 9, stock_m1, sizeof(stock_m1));
    fx_z63_log_m1_post(m1_ctx);
    assert(memcmp(m1_out + 9, stock_m1, sizeof(stock_m1)) == 0);
    fx_z63_log_nctg_tone_tag(NULL, nctg);
    assert(nctg[0xb0u / sizeof(uint32_t)] == 2u);
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u));
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLG_ROW1, 458u, 1u));
    g_kv_vals[6] = 2u;
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u));
    g_kv_vals[6] = 1u;
    g_kv_keys[6] = 0u;
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u));
    g_kv_keys[6] = FX_Z63_TONE_KEY_PHOTO_CONTEXT;
    const uint16_t *rgb = vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u);
    const uint16_t *nlg = vc_i_log_copy_row(Z63_VC_LOG_NLG_ROW1, 458u, 1u);
    assert(rgb && nlg && !fx_z63_view_assist_table(0u));
    for (unsigned i = 0; i < 229u; ++i)
        assert(rgb[i] == curve.curve[i] && nlg[i] == (rgb[i] >> 3));
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLG_ROW1, 458u, 0u));
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 457u, 0u));
    assert(fx_z63_log_curve_query_service.shared(FX_RESOURCE_CALL, &own, 2u, &query, &a) == FX_OK);
    assert(a.value[0] == 2u && !a.bytes);
    query.arg[2] = 3u;
    assert(fx_z63_log_curve_query_service.shared(FX_RESOURCE_CALL, &own, 2u, &query, &a) == FX_ARGUMENT);
    g_color_gate = 0;
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLG_ROW1, 458u, 1u));
    g_color_gate = 1;
    g_kv_vals[0] = 4u;
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u));
    g_kv_vals[0] = 3u;
    q.bytes = 0u;
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_RESTORE, &q, &a) == FX_OK);
    assert(!vc_i_log_copy_row(Z63_VC_LOG_NLOG_ROW0, 458u, 0u) && g_kv_vals[2] == 0u);
    assert(fx_z63_log_curve_detect(0) == 0);
    fx_z63_log_m1_post(m1_ctx);
    assert(memcmp(m1_out + 9, stock_m1, sizeof(stock_m1)) == 0);

    /* The shipped plugin sends N-Log VA with an S-Log3 carrier for a burn LUT. */
    curve.type = 1u;
    curve.name_kind = FX_Z63_VIDEO_COLOR_NAME_LUT;
    memcpy(curve.name, "3D LUT", 7u);
    q.bytes = sizeof(curve); memcpy(q.data, &curve, sizeof(curve));
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_STAGE_CURVE, &q, &a) == FX_OK);
    FxZ63VideoColorViewAssist va = {.record = {1u, 1u}};
    q.bytes = sizeof(va); memcpy(q.data, &va, sizeof(va));
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_STAGE_VIEW_ASSIST, &q, &a) == FX_OK);
    cm.log_type = 1u; cm.expected_generation = 3u;
    q.bytes = sizeof(cm); memcpy(q.data, &cm, sizeof(cm));
    assert(color->call(&own, FX_Z63_VIDEO_COLOR_COMMIT, &q, &a) == FX_OK);
    assert(fx_z63_view_assist_table(0u) && fx_z63_video_color_pure_log_type() == 0u);
    assert(strcmp(fx_z63_log_label_filter("N-Log"), "N-Log") == 0);
    fx_z63_log_m1_post(m1_ctx);
    assert(memcmp(m1_out + 9, stock_m1, sizeof(stock_m1)) == 0);
    fx_z63_log_nctg_tone_tag(NULL, nctg);
    assert(nctg[0xb0u / sizeof(uint32_t)] == 2u);
    fx_z63_recording_begin();
    fx_z63_log_colr_copy_gate(colr, stock_nclc, sizeof(stock_nclc));
    assert(memcmp(colr, stock_nclc, sizeof(stock_nclc)) == 0);
    fx_z63_recording_stopped();
    color->stop();
    assert(!fx_z63_view_assist_table(0u) && fx_z63_log_curve_detect(0) == 0);

    FxZ63PhotoLogCache cache = {.enable = 1u, .curve = {7u}};
    q.bytes = sizeof(cache); memcpy(q.data, &cache, sizeof(cache));
    assert(fx_z63_video_photo_log_service.call(&own, 0u, &q, &a) == FX_OK);
    assert(fx_z63_video_color_photo_log_active(0)->curve[0] == 7u);
    q.bytes = 0u;
    assert(fx_z63_video_photo_log_service.call(&own, 1u, &q, &a) == FX_OK);
    assert(!fx_z63_video_color_photo_log_active(0));
}

static void test_r3d_ne_hud(void) {
    /* A same-format pick leaves both native IDs unchanged. A different ID
     * dirties the widget and keeps the two decoded images apart. */
    const uint32_t stock[] = {0x4bu, 1u, 0u, 0x15d1u, 0x15d2u};
    const uint32_t selected[] = {0x4bu, 1u, 0u, 0x7019u, 0x701au};
    g_color_gate = 0; /* R3D alone, without any Log plugin. */
    for (unsigned step = 0; step < 6; ++step) {
        g_r3d_selected = step != 0 && step != 4;
        g_master_on = step != 2;
        g_ready = step != 3;
        fx_z63_r3d_ne_hud(0x4b, 1, 0, 0x15d1, 0x15d2);
        assert(!memcmp(g_hud, step == 1 || step == 5 ? selected : stock, sizeof(stock)));
    }
    for (unsigned i = 0; i < 5; ++i) {
        uint32_t other[5]; memcpy(other, stock, sizeof(other));
        other[i] ^= 1u;
        fx_z63_r3d_ne_hud(other[0], other[1], other[2], other[3], other[4]);
        assert(!memcmp(g_hud, other, sizeof(other)));
    }
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t id = stock[3+i];
        VcLogIndex idx = {0};
        fx_log_index(&id, &idx);
        assert(g_stock_id == id && !idx.data); /* no global replacement */
        id = selected[3+i];
        fx_log_index(&id, &idx);
        assert(idx.flags == 0x100 && idx.bytes > 24 && !memcmp(idx.data, "\x89PNG", 4));
        assert(idx.data[19] == 82 + 4*i && idx.data[23] == 32 + 4*i);
    }
    g_r3d_selected = 0;
    g_color_gate = 1;
}

int main(void) {
    test_r3d_ne_hud();
    test_video_tone();
    test_log_display();
    test_video_color();
    test_copy_hooks();
    printf("PASS video_color + video_tone + video_log_display\n");
    return 0;
}
'''


class VideoColorModuleServiceTests(unittest.TestCase):
    def test_r3d_ne_hud_route(self) -> None:
        routes = json.loads((ROOT / 'targets/z63-c201-module-services.json').read_text(encoding='utf-8'))['routes']
        matches = [r for r in routes if int(r['site'], 0) == 0x40434cac]
        self.assertEqual(len(matches), 1)
        route = matches[0]
        self.assertEqual(route['symbol'], 'fx_z63_r3d_ne_hud')
        self.assertFalse(route['link'])  # tail branch to the stock pair renderer
        self.assertEqual(int(route['before'], 0), 0x1400031a)

    def test_r_arch_11_no_raw_firmware_addrs_in_c(self) -> None:
        for name in (
            'video_color_svc.c',
            'video_color_curves.c',
            'video_color_pipe.c',
            'video_tone_svc.c',
            'video_log_display_svc.c',
        ):
            text = (MS / name).read_text(encoding='utf-8')
            hits = RAW_ADDR_RE.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {name}: {hits}')

    def test_pie_safe_gates_and_no_photo_log_slot_collision(self) -> None:
        s_text = (MS / 'video_color_gates.S').read_text(encoding='utf-8')
        self.assertIn('.macro PIE_JUMP target', s_text)
        self.assertIn('.macro PIE_CALL target', s_text)
        for target in (
            'Z63_VC_LOG_STOCK_M1',
            'Z63_VC_PRORES_STOCK_KC',
            'Z63_VC_STOCK_MEMCPY',
            'Z63_VC_PRORES_STOCK_NEXT',
            'Z63_VC_STOCK_TEXT_STORE',
            'Z63_VC_NCTG_STOCK_TAG',
            'Z63_VC_NCTG_STOCK_NAME',
            'Z63_VC_VA_MATRIX_RESUME',
            'Z63_VC_VA_CURVE_RESUME',
        ):
            self.assertIn(target, s_text)
        vc_c = (MS / 'video_color_svc.c').read_text(encoding='utf-8')
        self.assertNotIn('"camera.photo.log"', vc_c)
        self.assertNotIn('fx_z63_photo_log_service', vc_c)

    def test_unique_route_sites_and_plugin_sdk_alignment(self) -> None:
        addrs_h = (MS / 'video_color_addrs.h').read_text(encoding='utf-8')
        sites = re.findall(r'^#define\s+(Z63_VC_(?!REF_)\w+_SITE\d?)\s+VC_U64\((0x[0-9a-fA-F]+)\)', addrs_h, re.M)
        self.assertEqual(len(sites), 22, f'expected 22 active sites, got {sites}')
        vals = [int(a, 16) for _, a in sites]
        self.assertEqual(len(vals), len(set(vals)), 'duplicate route site address')

        if PLUGINS_VCL_SDK.is_file():
            sdk = PLUGINS_VCL_SDK.read_text(encoding='utf-8')
            port_h = (MS / 'port_abi/port_video_color.h').read_text(encoding='utf-8')
            for needle in (
                '"camera.video.color"',
                'FX_Z63_VIDEO_COLOR_VERSION',
                '"camera.video.tone"',
                'FX_Z63_VIDEO_TONE_VERSION',
                '"z63.tone"',
                '"camera.video.log_display"',
                'FX_Z63_VIDEO_LOG_DISPLAY_VERSION',
                'FX_Z63_TONE_KEY_PHOTO_CONTEXT',
                'FX_Z63_TONE_KEY_PHOTO_TONE',
            ):
                self.assertIn(needle, sdk)
                self.assertIn(needle, port_h)

    def test_aarch64_freestanding_compile(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-vc-a64-') as tmp:
            inc_flags += port_inputs(tmp)
            for src in (
                'video_color_svc.c',
                'video_color_curves.c',
                'video_color_pipe.c',
                'video_tone_svc.c',
                'video_log_display_svc.c',
                'video_color_gates.S',
            ):
                obj = Path(tmp) / (src + '.o')
                cmd = [
                    clang, '-target', 'aarch64-none-elf',
                    '-fPIE', '-ffreestanding', '-DFX_FREESTANDING',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                    *inc_flags, '-c', str(MS / src), '-o', str(obj),
                ]
                res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
                self.assertEqual(res.returncode, 0, f'{src} failed:\n{res.stdout}{res.stderr}')

    def test_host_behavior(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-vc-host-') as tmp:
            inc_flags += port_inputs(tmp)
            harness = Path(tmp) / 'harness.c'
            exe = Path(tmp) / 'harness.exe'
            harness.write_text(HARNESS, encoding='utf-8')
            cmd = [
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                *inc_flags,
                str(MS / 'video_color_svc.c'),
                str(MS / 'video_color_curves.c'),
                str(MS / 'video_color_pipe.c'),
                str(MS / 'video_tone_svc.c'),
                str(MS / 'video_log_display_svc.c'),
                str(MS / 'recording_state.c'),
                str(ROOT / 'src/memory.c'),
                str(harness),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'host build failed:\n{res.stdout}{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
            self.assertEqual(run.returncode, 0, f'host run failed:\n{run.stdout}{run.stderr}')
            self.assertIn('PASS video_color + video_tone + video_log_display', run.stdout)


if __name__ == '__main__':
    unittest.main()
