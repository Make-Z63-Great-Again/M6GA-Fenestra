"""Host & AArch64 freestanding verification for z63.opengate v2."""
from __future__ import annotations
import json
import os

from pathlib import Path
import re
import runpy
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
CLANG = os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'clang.exe')
LLVM_NM = os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'llvm-nm.exe')
PLUGIN_INC = Path(os.path.join(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')), 'opengate', 'include'))

RAW_ADDR_RE = re.compile(r'\b0x(?:4[0-4][0-9a-fA-F]{6}|a[0-4][0-9a-fA-F]{7})(?:[uUlL]*)\b', re.I)

INCLUDES = [
    ROOT / 'include',
    MS,
    MS / 'port_abi',
]

ABI_CHECK_C = r'''
#include <stddef.h>
#include "port_opengate.h"

/* Compare field-by-field sizes and offsets against the exact plugin wire ABI
 * from M6GA-Plugins/plugins/opengate/include/fenestra_opengate_service.h. */
typedef struct {
    uint16_t index, twin_index, expected_id, twin_id, text_id, pad;
} PluginRowMap;
typedef struct {
    uint16_t w, h, x0, y0, x1, y1, ny0, ny1;
} PluginAfBound;
typedef struct {
    uint32_t file_h265_8, file_h265_10;
    uint32_t file_prores_422, file_prores_raw, file_nraw;
    uint32_t movie_ready, pipe_running, pipe_class_first, pipe_class_last;
    uint32_t prores_422_base, prores_raw_base, prores_request_span;
    uint32_t plan_area, plan_6k_mask, plan_4k_mask;
    uint32_t select_always_mask, select_ext_mask, select_ext_min;
    uint32_t select_ext_areas_mask, select_noext_area4_mask;
    uint32_t select_area4_mask, select_area45_mask;
    uint32_t select_flags_mask, select_fallback_max_area;
    uint32_t classify_in0, classify_first, classify_last, classify_mode;
    uint32_t frame8_first, frame8_last, frame10_first, frame10_last, frame_add;
    uint32_t rate_nraw_6k_mask, rate_nraw_4k_mask;
    uint32_t rate_p422_6k_mask, rate_p422_4k_mask;
    uint32_t rate_praw_6k_mask, rate_praw_4k_mask;
    uint32_t rate_h265_mask;
    uint32_t prores_geom[4][3];
    uint32_t af_6k_mask, af_4k_mask;
    PluginAfBound af_bounds[3];
    uint32_t frame_map_count;
    PluginRowMap frame_maps[14];
    uint32_t reserved[4];
} PluginPolicy;
typedef struct {
    uint32_t expected_revision;
    PluginPolicy p;
} PluginPolicySet;

_Static_assert(sizeof(FxZ63OpenGateRowMap) == sizeof(PluginRowMap), "RowMap size");
_Static_assert(sizeof(FxZ63OpenGateAfBound) == sizeof(PluginAfBound), "AfBound size");
_Static_assert(sizeof(FxZ63OpenGatePolicy) == sizeof(PluginPolicy), "Policy size");
_Static_assert(sizeof(FxZ63OpenGatePolicySet) == sizeof(PluginPolicySet), "PolicySet size");
_Static_assert(offsetof(FxZ63OpenGatePolicy, prores_geom) == offsetof(PluginPolicy, prores_geom), "prores_geom off");
_Static_assert(offsetof(FxZ63OpenGatePolicy, af_bounds) == offsetof(PluginPolicy, af_bounds), "af_bounds off");
_Static_assert(offsetof(FxZ63OpenGatePolicy, frame_maps) == offsetof(PluginPolicy, frame_maps), "frame_maps off");
_Static_assert(offsetof(FxZ63OpenGatePolicy, reserved) == offsetof(PluginPolicy, reserved), "reserved off");
'''

GLUE_FIXTURE = r'''
#include <assert.h>
#include <stdlib.h>
#include "../z63_features.h"
#include "opengate_glue.h"
#include "opengate_addrs.h"
#include "../native_menus/imenu_strip.h"
#include "../native_menus/native_page_override.h"
static FxPortState port;
static FxZ63FeatureState fs;
static FxZ63PageOverrideFn page;
FxZ63ImenuStripCallbacks strip;
int ready, aborted, budget, gate, prepares, stops;
_Atomic uint32_t fx_card_port_phase = 1u;
int fx_z63_app_ready(void) { return ready; }
int fx_card_port_boot_aborted(void) { return aborted; }
int fxi_nraw_open_ready(void) { return budget; }
FxPortState *fx_port_state(void) { return &port; }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
int fx_z63_gate_get_feature(FxZ63FeatureState *s, uint32_t code) {
    assert(s == &fs && code == 30u); return gate;
}
void fx_z63_imenu_set_callbacks(const FxZ63ImenuStripCallbacks *c) { strip = *c; }
int fx_z63_imenu_prepare(void) { return ++prepares > 1; }
void fx_z63_imenu_stop(void) { ++stops; }
static FxNativeRow rows[127];
static uintptr_t events[127];
static FxNativeDescriptor desc = {.flags = 0x80001000u, .count = 127u};
static FxNativePage stock = {.identity = 0x01180002u};
FxNativePage *fx_z63_page_original(uint32_t g, uint32_t id) {
    assert(g == 2u && id == 0x118u);
    return &stock;
}
int fx_z63_menu_register_page_override(uint32_t id, FxZ63PageOverrideFn fn) {
    assert(id == 0x118u); page = fn; return 0;
}
FxNativePage *frame_page(void) {
    return page ? page(&port, 0x118u) : 0;
}
void check_page(int installed) {
    assert((page != 0) == installed);
    if (!installed) return;
    stock.descriptor = (uintptr_t)&desc;
    desc.rows = (uintptr_t)rows;
    desc.events = (uintptr_t)events;
    rows[82].word[6] = 0x3199u;
    rows[87].word[6] = 0x3208u;
    rows[70].word[6] = 0x3192u;
    rows[75].word[5] = 42u;
    assert(!frame_page()); /* wrong twin */
    rows[75].word[6] = 0x3203u;
    desc.flags ^= 8u;
    assert(!frame_page());
    desc.flags ^= 8u;
    FxNativePage *projected = frame_page();
    assert(projected && projected != &stock);
    FxNativeRow *copy = (FxNativeRow *)((FxNativeDescriptor *)projected->descriptor)->rows;
    assert(copy[70].word[0] == Z63_TEXT_M3_BASE + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE);
    assert(copy[70].word[5] == 0xffffu && !rows[70].word[0] && !rows[70].word[5]);
}
void install_glue(void) {
    port.feature_state = &fs;
    port.menu_attached = fs.gate.master_on = fs.gate.booted = 1u;
    fx_z63_opengate_init(&fs);
    assert(fs.menu2.gate_live[0] == 0u);
}
'''

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "recording_state.h"
#include "opengate_addrs.h"
#include "opengate_internal.h"
#include "opengate_glue.h"
#include "../native_menus/imenu_strip.h"
extern FxZ63ImenuStripCallbacks strip;
extern int ready, aborted, budget, gate, prepares, stops;
void install_glue(void);
void check_page(int installed);
FxNativePage *frame_page(void);

extern const FxZ63ModuleService fx_z63_opengate_service;

/* Host memory backing for stock span Z63_OG_HOST_SPAN_BEGIN..END */
static uint8_t *g_span;
static int g_master_on = 1;
static uint32_t g_route_word = 0x14000000u; /* synthetic B = FW_ROUTE_READY */
static int g_h265_cb = 0;
static uint32_t g_menu_ft_cb = FX_Z63_OG_FILE_NRAW;
static int g_notify_calls = 0;
static uint64_t g_notify_num = 0u, g_notify_den = 0u;
static uint32_t g_lookup_index = 2u;
static uint32_t g_cursor_id = 0u, g_mark_id = 0u, g_select_row = 0u, g_row_state_a2 = 99u;
static uint64_t g_plan_ret = 0u;
static uint32_t g_classify_ret = 11u;
static uint32_t g_af_disp_a0 = 99u;
static uint32_t g_af_grid_calls = 0u, g_af_grid_last_area = 99u;
static uint32_t g_af_grid_zero_area0 = 0u;
static uint32_t g_cont_seen_h = 0u;

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)at; (void)bytes;
    return (const volatile uint8_t *)&g_route_word;
}

static uint16_t *span16(uint64_t va) {
    return (uint16_t *)(g_span + (va - Z63_OG_HOST_SPAN_BEGIN));
}
static uint32_t *span32(uint64_t va) {
    return (uint32_t *)(g_span + (va - Z63_OG_HOST_SPAN_BEGIN));
}

/* Host stubs for stock calls */
uint64_t fx_z63_og_stock_row_state(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_row_state_a2 = (uint32_t)a2;
    return a2;
}
uint64_t fx_z63_og_stock_cursor(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_cursor_id = (uint32_t)a1;
    return a1;
}
uint64_t fx_z63_og_stock_mark(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_mark_id = (uint32_t)a1;
    return a1;
}
uint64_t fx_z63_og_stock_lookup(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a4; (void)a5; (void)a6; (void)a7;
    g_select_row = (uint32_t)a3;
    if (a1 == 127u && a2 == 24u) return g_lookup_index;
    return a3;
}
uint64_t fx_z63_og_stock_plan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return g_plan_ret;
}
static uint32_t g_nh_hook_bytes = 0u;
static int g_nh_hook_fill = 0u;
static uint32_t g_nh_kind = 4u;
static void build_nraw_buf(uint8_t *buf, uint32_t kind);
uint64_t fx_z63_og_stock_nraw_header(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a4; (void)a5; (void)a6; (void)a7;
    if (a0 == 4u && a3 && g_nh_hook_fill) {
        uintptr_t out = (uintptr_t)a3;
        uint8_t *buf = *(uint8_t **)(out + 0x18u);
        build_nraw_buf(buf, g_nh_kind);
        uint32_t box = (uint32_t)(buf[0] << 24) | (uint32_t)(buf[1] << 16) | (uint32_t)(buf[2] << 8) | buf[3];
        (void)box;
        if (g_nh_hook_bytes > 0x400u) {
            uint32_t real_box = 0x00461000u;
            for (int i = 0; i < 4; ++i) buf[i] = (uint8_t)(real_box >> (24 - 8 * i));
        }
        *(uint32_t *)(out + 0x20u) = g_nh_hook_bytes ? g_nh_hook_bytes : 0x400u;
    }
    return 1u;
}
uint64_t fx_z63_og_stock_prores_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_cont_seen_h = *(const uint32_t *)((uintptr_t)a0 + 0x51cu);
    return 7u;
}
uint64_t fx_z63_og_stock_prores_raw_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_cont_seen_h = *(const uint32_t *)((uintptr_t)a0 + 0x51cu);
    return 8u;
}
uint64_t fx_z63_og_stock_applier(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0x42u;
}
uint64_t fx_z63_og_stock_dims(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_og_stock_memcpy(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return a0;
}
uint64_t fx_z63_og_stock_leaf_eb40(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_og_stock_leaf_ebc0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_og_stock_leaf_ec38(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_og_stock_leaf_ee00(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_og_stock_classify(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return g_classify_ret;
}

uint64_t fx_z63_af_stock_family(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 9u;
}
uint64_t fx_z63_af_stock_prop(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_af_stock_grid(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    const uint32_t *req = (const uint32_t *)(uintptr_t)a0;
    uint32_t *out = (uint32_t *)(uintptr_t)a1;
    g_af_grid_calls++;
    g_af_grid_last_area = req[3];
    memset(out, 0, 28u);
    if (req[3] == 0u && !g_af_grid_zero_area0) out[0] = 0x1234u;
    if (req[3] == 4u) out[0] = 0x4444u;
    return 1u;
}
uint64_t fx_z63_af_stock_zoom_get(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 4u;
}
uint64_t fx_z63_af_stock_bounds(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
uint64_t fx_z63_af_stock_disp(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_af_disp_a0 = (uint32_t)a0;
    return (uint64_t)(a0 == 0u ? 100u : 200u);
}
uint64_t fx_z63_af_stock_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 4u;
}

static int cb_h265_active(void) { return g_h265_cb; }
static int cb_idle(void) { return 0; }
static int cb_supported(uint32_t file) { return file >= 2u && file <= 6u; }
static uint32_t cb_menu_ft(void) { return g_menu_ft_cb; }
static void cb_prores_notify(uint32_t ft, uint32_t kind, uint64_t num, uint64_t den) {
    (void)ft; (void)kind;
    g_notify_calls++;
    g_notify_num = num;
    g_notify_den = den;
}

static void init_sync_stock(void) {
    *span16(Z63_OG_SYNC_0_ADDR) = 3432u;
    *span16(Z63_OG_SYNC_1_ADDR) = 3432u;
    *span16(Z63_OG_SYNC_2_ADDR) = 3432u;
    *span16(Z63_OG_SYNC_3_ADDR) = 3432u;
    *span16(Z63_OG_SYNC_4_ADDR) = 2288u;
    *span16(Z63_OG_SYNC_5_ADDR) = 3432u;
    *span16(Z63_OG_SYNC_6_ADDR) = 3402u;
    *span16(Z63_OG_SYNC_7_ADDR) = 14u;
    *span16(Z63_OG_SYNC_8_ADDR) = 2268u;
    *span16(Z63_OG_SYNC_9_ADDR) = 10u;

    /* REC6 & blocks */
    *span16(Z63_OG_REC6 + 6u) = 6064u;
    *span16(Z63_OG_REC6 + 2u) = 3432u;
    *span16(Z63_OG_REC6 + 0x19eu) = 3432u;
    *span16(Z63_OG_REC6 + 0x1f4u) = 3432u;
    for (uint32_t off = 0u; off < 16u; off += 2u) {
        *span16(Z63_OG_BLOCK_STOCK + off) = (uint16_t)(100u + off);
        *span16(Z63_OG_BLOCK_OPEN + off) = (uint16_t)(200u + off);
        *span16(Z63_OG_REC6 + 0x202u + off) = (uint16_t)(100u + off);
        *span16(Z63_OG_REC4 + 0x202u + off) = (uint16_t)(100u + off);
    }
}

static void fill_real_policy(FxZ63OpenGatePolicy *c) {
    memset(c, 0, sizeof(*c));
    c->file_h265_8 = 2u; c->file_h265_10 = 3u;
    c->file_prores_422 = 4u; c->file_prores_raw = 5u; c->file_nraw = 6u;
    c->movie_ready = 1u; c->pipe_running = 2u;
    c->pipe_class_first = 6u; c->pipe_class_last = 11u;
    c->prores_422_base = 1u; c->prores_raw_base = 3u; c->prores_request_span = 2u;
    c->plan_area = 4u;
    c->plan_6k_mask = (1u << 5) | (1u << 6) | (1u << 9) | (1u << 10) | (1u << 12);
    c->plan_4k_mask = (1u << 11) | (1u << 13);
    c->select_always_mask = (1u << 0) | (1u << 1) | (1u << 23);
    c->select_ext_mask = (1u << 2) | (1u << 3) | (1u << 4) | (1u << 8);
    c->select_ext_min = 2u;
    c->select_ext_areas_mask = (1u << 4) | (1u << 5);
    c->select_noext_area4_mask = (1u << 4) | (1u << 8);
    c->select_area4_mask = (1u << 5) | (1u << 10) | (1u << 12);
    c->select_area45_mask = (1u << 6) | (1u << 9) | (1u << 11) | (1u << 13);
    c->select_flags_mask = 1u; c->select_fallback_max_area = 1u;
    c->classify_in0 = 5u; c->classify_first = 10u; c->classify_last = 13u; c->classify_mode = 8u;
    c->frame8_first = 0x3109u; c->frame8_last = 0x310bu;
    c->frame10_first = 0x311au; c->frame10_last = 0x311cu;
    c->frame_add = 7u;
    const uint32_t std_rates = (1u << 6) | (1u << 7) | (1u << 8);
    const uint32_t praw6_rates = (1u << 7) | (1u << 8);
    c->rate_nraw_6k_mask = std_rates; c->rate_nraw_4k_mask = std_rates;
    c->rate_p422_6k_mask = std_rates; c->rate_p422_4k_mask = std_rates;
    c->rate_praw_6k_mask = praw6_rates; c->rate_praw_4k_mask = std_rates;
    c->rate_h265_mask = std_rates;
    c->prores_geom[0][0] = 5376u; c->prores_geom[0][1] = 3024u; c->prores_geom[0][2] = 3584u;
    c->prores_geom[1][0] = 3840u; c->prores_geom[1][1] = 2160u; c->prores_geom[1][2] = 2560u;
    c->prores_geom[2][0] = 6060u; c->prores_geom[2][1] = 3410u; c->prores_geom[2][2] = 4040u;
    c->prores_geom[3][0] = 4040u; c->prores_geom[3][1] = 2276u; c->prores_geom[3][2] = 2692u;
    c->af_6k_mask = (1u << 10) | (1u << 12);
    c->af_4k_mask = (1u << 11) | (1u << 13);
    c->af_bounds[0] = (FxZ63OpenGateAfBound){1024u, 682u, 0u, 54u, 1024u, 630u, 0u, 682u};
    c->af_bounds[1] = (FxZ63OpenGateAfBound){1600u, 1200u, 0u, 152u, 1600u, 1052u, 66u, 1132u};
    c->af_bounds[2] = (FxZ63OpenGateAfBound){1600u, 1200u, 160u, 238u, 1440u, 958u, 174u, 1026u};
    c->frame_map_count = 0u;
}

static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}
static void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}
static void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void build_nraw_buf(uint8_t *buf, uint32_t kind) {
    memset(buf, 0, 0x400u);
    put_be32(buf, 0x400u);
    memcpy(buf + 4u, "NRAW", 4u);
    put_be32(buf + 8u, 12u);
    memcpy(buf + 12u, "NRFM", 4u);
    /* Three NRMT atoms inside NRFH */
    uint32_t p = 0x1cu;
    /* Tag 0x01100101 (rows): size = 12 + 5 = 17 */
    put_be32(buf + p, 17u); memcpy(buf + p + 4u, "NRMT", 4u);
    put_be32(buf + p + 8u, 0x01100101u);
    uint16_t h = (kind == 6u) ? 3410u : 2276u;
    buf[p + 15u] = (uint8_t)(h >> 8); buf[p + 16u] = (uint8_t)h;
    p += 17u;
    /* Tag 0x0190000b (ratio): size = 12 + 5 = 17 */
    put_be32(buf + p, 17u); memcpy(buf + p + 4u, "NRMT", 4u);
    put_be32(buf + p + 8u, 0x0190000bu);
    uint8_t a = (kind == 6u) ? 6u : 4u;
    buf[p + 12u] = 0u; buf[p + 13u] = a; buf[p + 14u] = a; buf[p + 15u] = 4u; buf[p + 16u] = 4u;
    p += 17u;
    /* Tag 0x02000001 (IFD): 3 + 8 + 8 = 19 bytes -> size = 31 */
    put_be32(buf + p, 31u); memcpy(buf + p + 4u, "NRMT", 4u);
    put_be32(buf + p + 8u, 0x02000001u);
    buf[p + 12u] = 0u; buf[p + 13u] = 'I'; buf[p + 14u] = 'I';
    put_le16(buf + p + 15u, 0x45u); put_le16(buf + p + 17u, 3u); put_le32(buf + p + 19u, 4u);
    put_le16(buf + p + 23u, a);
    put_le16(buf + p + 25u, 4u);
    put_le16(buf + p + 27u, (kind == 6u) ? 6048u : 4032u);
    put_le16(buf + p + 29u, (kind == 6u) ? 3402u : 2268u);
    p += 31u;
    put_be32(buf + 0x14u, p - 0x14u);
    memcpy(buf + 0x18u, "NRFH", 4u);
}

static FxResult shared_call(FxPlatformOwner *own, uint64_t tok, uint32_t op,
                            const void *data, uint32_t bytes, FxServiceReply *a) {
    FxServiceRequest q;
    memset(&q, 0, sizeof(q));
    memset(a, 0, sizeof(*a));
    q.arg[2] = op;
    q.bytes = bytes;
    if (data && bytes) memcpy(q.data, data, bytes);
    return fx_z63_opengate_service.shared(FX_RESOURCE_CALL, own, tok, &q, a);
}

int main(void) {
    const size_t span_sz = (size_t)(Z63_OG_HOST_SPAN_END - Z63_OG_HOST_SPAN_BEGIN);
    g_span = (uint8_t *)calloc(1u, span_sz);
    assert(g_span != NULL);
    fx_z63_opengate_host_base = (uintptr_t)g_span;
    init_sync_stock();

    /* 1. Routes check: ready vs stock word failure */
    int32_t detail = -1;
    assert(fx_z63_opengate_routes_check(&detail) == 0u && detail == 0);
    g_route_word = Z63_OG_FRAME_CURSOR_STOCK;
    assert(fx_z63_opengate_routes_check(&detail) == 2u && detail == 1);
    g_route_word = 0x14000000u;

    /* 2. Fail closed before POLICY */
    g_plan_ret = 0x123456789abcdef0ull;
    assert(fx_z63_opengate_plan(0,1,2,3,4,5,6,7) == g_plan_ret);
    g_plan_ret = 0u;
    assert(fx_z63_opengate_replan(0,1,2,3,4,5,6,7) == 0x42u);
    assert(fx_z63_opengate_dims(0,1,2,3,4,5,6,7) == 1u);
    uint32_t cold_cls[] = {47u, 53u};
    assert(fx_z63_opengate_classify((uintptr_t)cold_cls,1,2,3,4,5,6,7) == g_classify_ret);
    assert(og_i_cls_in0 == 47u && og_i_cls_in4 == 53u);
    assert(og_i_cls_stock == g_classify_ret && og_i_cls_out == g_classify_ret);
    assert(og_i_cls_hits == 0u);
    assert(fx_z63_opengate_policy_revision() == 0u);
    assert(fx_z63_opengate_plan_kind() == 0u);
    assert(fx_z63_opengate_policy_rate_allowed(FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_24) == 0);

    FxPlatformOwner own1 = {.owner = 10u, .generation = 1u};
    FxPlatformOwner own2 = {.owner = 20u, .generation = 1u};
    FxServiceReply a;
    assert(fx_z63_opengate_service.shared(FX_RESOURCE_ATTACH, &own1, 1001u, 0, 0) == FX_OK);

    /* Reject bad reserved / overflow / stale revision */
    FxZ63OpenGatePolicySet set;
    memset(&set, 0, sizeof(set));
    fill_real_policy(&set.p);
    set.expected_revision = 9u;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_STALE);

    set.expected_revision = 0u;
    set.p.reserved[2] = 1u;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_ARGUMENT);
    set.p.reserved[2] = 0u;

    g_route_word = Z63_OG_FRAME_CURSOR_STOCK;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_INTEGRITY);
    g_route_word = 0x14000000u;
    fx_z63_recording_begin();
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_BUSY);
    fx_z63_recording_stopped();

    /* Publish valid policy -> revision 1 */
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_OK);
    assert(a.value[0] == 1u);
    assert(fx_z63_opengate_policy_revision() == 1u);
    /* A published policy alone cannot certify the format prerequisites. */
    assert(!og_i_available(FX_Z63_OG_FILE_NRAW));
    fx_z63_opengate_set_callbacks(&(FxZ63OpenGateCallbacks){.feature_allowed = cb_supported});

    /* Wrong owner cannot overwrite or detach */
    set.expected_revision = 1u;
    assert(shared_call(&own2, 2002u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_STALE);
    assert(fx_z63_opengate_service.shared(FX_RESOURCE_DETACH, &own2, 2002u, 0, 0) == FX_STALE);

    /* 3. FILE_ALLOWED, SELECT, STATUS, RECORD_HEIGHT, PRORES_ROW_BPS */
    FxZ63OpenGateSelect sel = {FX_Z63_OG_FILE_PRORES_RAW, FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_30, 0u};
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_FILE_ALLOWED, &sel, sizeof(sel), &a) == FX_OK);
    assert(a.value[0] == 0u); /* ProRes RAW 6K 30p closed */
    sel.rate = FX_Z63_OG_RATE_24;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_FILE_ALLOWED, &sel, sizeof(sel), &a) == FX_OK);
    assert(a.value[0] == 1u);

    sel.file_type = FX_Z63_OG_FILE_NRAW;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_SELECT, &sel, sizeof(sel), &a) == FX_OK);
    FxZ63OpenGateSelect stq = {FX_Z63_OG_FILE_NRAW, 0u, 0u, 0u};
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_STATUS, &stq, sizeof(stq), &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63OpenGateStatus));
    FxZ63OpenGateStatus st;
    memcpy(&st, a.data, sizeof(st));
    assert(st.allowed == 1u && st.kind == FX_Z63_OG_KIND_6K && st.rate == FX_Z63_OG_RATE_24 && st.revision == 1u);

    /* Other bindings may inspect capabilities but cannot change the active plan. */
    FxPlatformOwner next = {.owner = own1.owner, .generation = own1.generation + 1u};
    FxZ63OpenGateSelect other = {FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_4K, FX_Z63_OG_RATE_25, 0u};
    assert(shared_call(&own2, 2002u, FX_Z63_OPENGATE_SELECT, &other, sizeof(other), &a) == FX_STALE);
    assert(shared_call(&next, 1001u, FX_Z63_OPENGATE_CLEAR, 0, 0u, &a) == FX_STALE);
    assert(shared_call(&own1, 1002u, FX_Z63_OPENGATE_CLEAR, 0, 0u, &a) == FX_STALE);
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_STATUS, &stq, sizeof(stq), &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.kind == sel.kind && st.rate == sel.rate);

    /* Default recording_state busy guard blocks SELECT & CLEAR */
    fx_z63_recording_begin();
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_CLEAR, 0, 0u, &a) == FX_BUSY);
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_SELECT, &sel, sizeof(sel), &a) == FX_BUSY);
    fx_z63_recording_stopped();

    /* Master off disables availability */
    g_master_on = 0;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_FILE_ALLOWED, &sel, sizeof(sel), &a) == FX_OK);
    assert(a.value[0] == 0u);
    g_master_on = 1;

    /* RECORD_HEIGHT & PRORES_ROW_BPS */
    FxZ63OpenGateHeight hq = {FX_Z63_OG_FILE_PRORES_422, FX_Z63_OG_KIND_6K, 0u, 0u};
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_RECORD_HEIGHT, &hq, sizeof(hq), &a) == FX_OK);
    assert(a.value[0] == 3584u);
    uint64_t stock_bps = 1512000000ULL;
    FxZ63OpenGateRowBps bq = {
        FX_Z63_OG_FILE_PRORES_422, FX_Z63_OG_KIND_6K,
        {(uint32_t)stock_bps, (uint32_t)(stock_bps >> 32)}
    };
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_PRORES_ROW_BPS, &bq, sizeof(bq), &a) == FX_OK);
    assert(a.value[0] == stock_bps / 3024u * 3584u);

    /* 4. Replan latches 6K & syncs tables */
    *span32(Z63_OG_SLOT_FILE_TYPE) = FX_Z63_OG_FILE_NRAW;
    *span32(Z63_OG_SLOT_KEY_0F4E) = FX_Z63_OG_KIND_6K;
    *span32(Z63_OG_MOVIE_WORD) = 1u;
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_50;
    assert(fx_z63_opengate_replan(0,0,0,0,0,0,0,0) == 0x42u);
    assert(fx_z63_opengate_plan_kind() == 0u && *span16(Z63_OG_SYNC_0_ADDR) == 3432u);
    /* 25p is supported but does not match the selected 24p. */
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_25;
    assert(!fx_z63_opengate_slots_allow(FX_Z63_OG_KIND_6K));
    assert(fx_z63_opengate_replan(0,0,0,0,0,0,0,0) == 0x42u);
    assert(!fx_z63_opengate_plan_kind() && *span16(Z63_OG_SYNC_0_ADDR) == 3432u);
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_24;
    assert(fx_z63_opengate_replan(0,0,0,0,0,0,0,0) == 0x42u);
    assert(fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K);
    assert(*span16(Z63_OG_SYNC_0_ADDR) == 4040u);
    assert(*span16(Z63_OG_SYNC_6_ADDR) == 4032u);
    assert(*span16(Z63_OG_SYNC_7_ADDR) == 4u);
    assert(*span16(Z63_OG_SYNC_8_ADDR) == 2268u); /* 4K untouched */
    assert(fx_z63_opengate_value(3432u, 4040u, 6u) == 4040u);
    assert(fx_z63_opengate_value(2288u, 2692u, 4u) == 2288u);

    /* Also reject drift after latching, before the next replan. */
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_25;
    assert(!fx_z63_opengate_plan_kind());
    assert(fx_z63_opengate_value(3432u, 4040u, 6u) == 3432u);
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_24;
    *span32(Z63_OG_SLOT_KEY_0F4E) = FX_Z63_OG_KIND_4K;
    assert(!fx_z63_opengate_plan_kind());
    *span32(Z63_OG_SLOT_KEY_0F4E) = FX_Z63_OG_KIND_6K;
    assert(fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K);

    /* Plan record fix (6K) */
    uint32_t spec6[3] = {10u, 4u, 0u};
    g_plan_ret = (uint64_t)Z63_OG_REC6;
    assert(fx_z63_opengate_plan(0, 0, (uint64_t)(uintptr_t)spec6, 0,0,0,0,0) == Z63_OG_REC6);
    assert(*span16(Z63_OG_REC6 + 2u) == 4040u);
    assert(*span16(Z63_OG_REC6 + 0x202u) == 200u);

    /* Leaving 6K must retire both the table and the separate plan record. */
    *span32(Z63_OG_SLOT_FILE_TYPE) = FX_Z63_OG_FILE_H265_10BIT;
    fx_z63_recording_begin();
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(*span16(Z63_OG_REC6 + 2u) == 4040u);
    fx_z63_recording_stopped();
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(*span16(Z63_OG_REC6 + 2u) == 3432u);
    assert(*span16(Z63_OG_REC6 + 0x19eu) == 3432u && *span16(Z63_OG_REC6 + 0x1f4u) == 3432u);
    for (unsigned i = 0; i < 16; i += 2)
        assert(*span16(Z63_OG_REC6 + OG_RECORD_BLOCK_OFF + i) == *span16(Z63_OG_BLOCK_STOCK + i));
    *span32(Z63_OG_SLOT_FILE_TYPE) = FX_Z63_OG_FILE_NRAW;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(fx_z63_opengate_plan_kind() == 6u);
    assert(fx_z63_opengate_fix_plan_record(Z63_OG_REC4, Z63_OG_BLOCK_STOCK, Z63_OG_BLOCK_OPEN, 4u));
    assert(*span16(Z63_OG_REC4 + OG_RECORD_BLOCK_OFF) == 200u);
    assert(fx_z63_opengate_sync(6u));
    assert(*span16(Z63_OG_REC4 + OG_RECORD_BLOCK_OFF) == 100u);
    /* A later stock writer owns a replaced block. Leave its bytes untouched. */
    assert(fx_z63_opengate_fix_plan_record(Z63_OG_REC4, Z63_OG_BLOCK_STOCK, Z63_OG_BLOCK_OPEN, 4u));
    *span16(Z63_OG_REC4 + OG_RECORD_BLOCK_OFF) = 777u;
    assert(fx_z63_opengate_sync(6u));
    assert(*span16(Z63_OG_REC4 + OG_RECORD_BLOCK_OFF) == 777u);
    assert(*span16(Z63_OG_REC4 + OG_RECORD_BLOCK_OFF + 2u) == 202u);
    og_i_put_block(Z63_OG_REC4 + OG_RECORD_BLOCK_OFF, Z63_OG_BLOCK_STOCK);

    /* N-RAW header fix (6K) */
    uint8_t nh6[0x400];
    build_nraw_buf(nh6, 6u);
    assert(fx_z63_opengate_fix_nraw_header((uintptr_t)nh6, 6u) == 1);
    assert(nh6[0x1cu + 15u] == (4040u >> 8) && nh6[0x1cu + 16u] == (4040u & 0xffu));
    assert((uint16_t)(nh6[0x1cu + 17u + 17u + 29u] | (nh6[0x1cu + 17u + 17u + 30u] << 8)) == 4032u);

    /* Real hardware preamble: box = payload_size + 0x400 (> 0x400). */
    build_nraw_buf(nh6, 6u);
    put_be32(nh6, 0x00461000u);
    assert(fx_z63_opengate_fix_nraw_header((uintptr_t)nh6, 6u) == 1);
    assert(nh6[0x1cu + 15u] == (4040u >> 8) && nh6[0x1cu + 16u] == (4040u & 0xffu));
    build_nraw_buf(nh6, 6u);
    put_be32(nh6, 0x3ffu);
    assert(fx_z63_opengate_fix_nraw_header((uintptr_t)nh6, 6u) == 0);

    /* Hook path: out+0x20 carries the real buffer length (>= 0x400). */
    uint8_t nh4_big[0x800];
    build_nraw_buf(nh4_big, 4u);
    put_be32(nh4_big, 0x00461000u);
    uintptr_t out4[8] = {0};
    out4[3] = (uintptr_t)nh4_big;
    uint32_t *out4_words = (uint32_t *)out4;
    /* Keep out+0x18 pointer and out+0x20 length via a packed struct. */
    struct { uint64_t pad[3]; uintptr_t buffer; uint32_t bytes; uint32_t pad4; } nh_out = {
        .buffer = (uintptr_t)nh4_big, .bytes = 0x461000u
    };
    (void)out4; (void)out4_words;
    *span32(Z63_OG_SLOT_FILE_TYPE) = FX_Z63_OG_FILE_NRAW;
    *span32(Z63_OG_SLOT_KEY_0F4E) = 4u;
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_24;
    /* Re-select 4K 24p and latch it. */
    assert(og_i_select_for_file(FX_Z63_OG_FILE_NRAW, 4u, FX_Z63_OG_RATE_24));
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_4K);
    build_nraw_buf(nh4_big, 4u);
    nh_out.bytes = 0x400u;
    g_nh_hook_fill = 1; g_nh_hook_bytes = 0x400u; g_nh_kind = 4u;
    assert(fx_z63_opengate_nraw_header(4u, 0, 0, (uint64_t)(uintptr_t)&nh_out, 0,0,0,0) == 1u);
    assert(nh4_big[0x1cu + 15u] == (2692u >> 8));
    /* Hook rejects an undersized buffer length. */
    build_nraw_buf(nh4_big, 4u);
    g_nh_hook_bytes = 0x3ffu;
    fx_z63_opengate_nraw_header(4u, 0, 0, (uint64_t)(uintptr_t)&nh_out, 0,0,0,0);
    assert(nh4_big[0x1cu + 15u] == (2276u >> 8));
    g_nh_hook_fill = 0;

    assert(og_i_select_for_file(FX_Z63_OG_FILE_NRAW, FX_Z63_OG_KIND_6K, FX_Z63_OG_RATE_24));
    *span32(Z63_OG_SLOT_KEY_0F4E) = FX_Z63_OG_KIND_6K;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K);

    /* Classifier hook + diag */
    uint32_t cls_in[2] = {5u, 4u};
    g_classify_ret = 11u;
    assert(fx_z63_opengate_classify((uint64_t)(uintptr_t)cls_in, 0,0,0,0,0,0,0) == 8u);
    uint32_t cdiag[5] = {0};
    fx_z63_opengate_classify_diag(cdiag);
    assert(cdiag[0] == 5u && cdiag[1] == 4u && cdiag[2] == 11u && cdiag[3] == 8u && cdiag[4] == 1u);

    /* 5. All 7 AF hooks under latched 6K plan */
    assert(fx_z63_af_family(10u, 4u, 0,0,0,0,0,0) == 0u);
    assert(fx_z63_af_family(11u, 4u, 0,0,0,0,0,0) == 9u);
    uint32_t pk = 0x2024u, pv = 4u;
    assert((fx_z63_af_area(1u, (uint64_t)(uintptr_t)&pk, (uint64_t)(uintptr_t)&pv, 0,0,0,0,0) & 1u) == 1u);
    assert(pv == 0u);
    uint32_t greq[7] = {0,0,0,4u,0,0,0}, gout[7] = {0};
    g_af_grid_calls = 0u; g_af_grid_zero_area0 = 0u;
    assert(fx_z63_af_grid((uint64_t)(uintptr_t)greq, (uint64_t)(uintptr_t)gout, 0,0,0,0,0,0) == 1u);
    assert(g_af_grid_calls == 2u && g_af_grid_last_area == 0u && gout[0] == 0x1234u);
    assert(fx_z63_af_zoom(0x2024u, 0,0,0,0,0,0,0) == 0u);
    for (unsigned i = 0; i < 3; ++i) {
        const FxZ63OpenGateAfBound *r = &set.p.af_bounds[i];
        uint16_t expected[6] = {r->w, r->h, r->x0, r->y0, r->x1, r->y1}, bnd[6];
        for (unsigned j = 0; j < 6; ++j) {
            expected[j] ^= 1u;
            memcpy(bnd, expected, sizeof(bnd));
            assert(fx_z63_af_bounds((uintptr_t)bnd, 0,0,0,0,0,0,0) == 1u);
            assert(memcmp(bnd, expected, sizeof(bnd)) == 0);
            expected[j] ^= 1u;
        }
        memcpy(bnd, expected, sizeof(bnd));
        expected[3] = r->ny0;
        expected[5] = r->ny1;
        assert(fx_z63_af_bounds((uintptr_t)bnd, 0,0,0,0,0,0,0) == 1u);
        assert(memcmp(bnd, expected, sizeof(bnd)) == 0);
    }
    assert(fx_z63_af_disp(4u, 2u, 0,0,0,0,0,0) == 100u && g_af_disp_a0 == 0u);
    assert(fx_z63_af_lit(4u, 0u, 0,0,0,0,0,0) == 0u);

    /* 5.5 Frame select / cursor / mark / row_state pass-through + H.265 row remap */
    g_menu_ft_cb = FX_Z63_OG_FILE_H265_10BIT;
    fx_z63_opengate_set_callbacks(&(FxZ63OpenGateCallbacks){
        .record_h265_active = cb_h265_active,
        .record_busy = cb_idle,
        .feature_allowed = cb_supported,
        .menu_file_type = cb_menu_ft,
        .prores_row_notify = cb_prores_notify,
    });
    fx_z63_recording_begin();
    assert(fx_z63_frame_select(0, 0, 0, 0x311au, 0, 0, 0, 0) == 0x311au);
    fx_z63_recording_stopped();
    g_master_on = 0;
    assert(fx_z63_frame_select(0, 0, 0, 0x311au, 0, 0, 0, 0) == 0x311au);
    g_master_on = 1;
    assert(fx_z63_frame_select(0, 0, 0, 0x311au, 0, 0, 0, 0) == 0x3121u);
    assert(g_select_row == 0x3121u);
    assert(fx_z63_frame_cursor(0, 0x3205u, 0, 0, 0, 0, 0, 0) == 0x3205u && g_cursor_id == 0x3205u);
    assert(fx_z63_frame_mark(0, 0x3205u, 0, 0, 0, 0, 0, 0) == 0x3205u && g_mark_id == 0x3205u);
    assert(fx_z63_frame_row_state(0, 12u, 1u, 0, 0, 0, 0, 0) == 1u && g_row_state_a2 == 1u);
    g_menu_ft_cb = FX_Z63_OG_FILE_NRAW;

    /* 6. Optional H.265 callback + leaf ee00 */
    FxZ63OpenGateCallbacks cbs = {
        .feature_allowed = cb_supported,
        .record_h265_active = cb_h265_active,
        .menu_file_type = cb_menu_ft,
        .prores_row_notify = cb_prores_notify,
    };
    fx_z63_opengate_set_callbacks(&cbs);
    uint8_t in_hv[0x40] = {0};
    uint32_t v1 = 1u, v5 = 5u, v4 = 4u;
    memcpy(in_hv + 0x14u, &v1, 4u);
    memcpy(in_hv + 0x24u, &v5, 4u);
    memcpy(in_hv + 0x0cu, &v4, 4u);
    memcpy(in_hv + 0x2cu, &v1, 4u);
    memcpy(in_hv + 0x20u, &v1, 4u);
    uint16_t out_hv[2] = {5760u, 3240u};
    g_h265_cb = 0;
    (void)fx_z63_opengate_leaf_ee00((uint64_t)(uintptr_t)in_hv, (uint64_t)(uintptr_t)out_hv, 0,0,0,0,0,0);
    assert(out_hv[1] == 3240u); /* H.265 off -> untouched */
    g_h265_cb = 1;
    (void)fx_z63_opengate_leaf_ee00((uint64_t)(uintptr_t)in_hv, (uint64_t)(uintptr_t)out_hv, 0,0,0,0,0,0);
    assert(out_hv[1] == 3840u);
    g_h265_cb = 0;

    /* 7. ProRes 422 row + container + notify callback */
    sel.file_type = FX_Z63_OG_FILE_PRORES_422;
    sel.kind = FX_Z63_OG_KIND_6K;
    sel.rate = FX_Z63_OG_RATE_24;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_SELECT, &sel, sizeof(sel), &a) == FX_OK);
    *span32(Z63_OG_SLOT_FILE_TYPE) = FX_Z63_OG_FILE_PRORES_422;
    *span32(Z63_OG_PRORES_SIZE) = 1u;
    *span32(Z63_OG_PRORES_RATE) = 2u;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    const uint64_t fps = UINT64_C(24000) << 32;
    uint64_t prow = fps | 5376u | ((uint64_t)3024u << 16);
    uint64_t pnum = 0u, pden = 0u;
    assert(fx_z63_opengate_prores_row(&prow, &pnum, &pden) == 1);
    assert((uint16_t)(prow >> 16) == 3584u && pnum == 3584u && pden == 3024u);
    assert((prow >> 32) == 24000u && (uint16_t)prow == 5376u);
    assert(g_notify_calls == 1 && g_notify_num == 3584u && g_notify_den == 3024u);

    uint8_t obj[0x530] = {0};
    uint32_t ow = 5376u, oh = 3024u;
    memcpy(obj + 0x518u, &ow, 4u); memcpy(obj + 0x51cu, &oh, 4u);
    assert(fx_z63_opengate_prores_container((uint64_t)(uintptr_t)obj, 0,0,0,0,0,0,0) == 7u);
    assert(g_cont_seen_h == 3584u);
    memcpy(&oh, obj + 0x51cu, 4u);
    assert(oh == 3024u); /* restored after stock call */

    /* The row store runs after the first two words (including fps) were copied. */
    prow = fps | 5376u | (3024u << 16);
    assert(og_i_prores_row_bps(&prow, stock_bps, FX_Z63_OG_FILE_PRORES_422) == 1792000000u);
    assert(prow == (fps | 5376u | (3584u << 16)));
    sel.file_type = FX_Z63_OG_FILE_PRORES_RAW;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_SELECT, &sel, sizeof(sel), &a) == FX_OK);
    *span32(Z63_OG_SLOT_FILE_TYPE) = sel.file_type;
    *span32(Z63_OG_PRORES_SIZE) = *span32(Z63_OG_PRORES_RATE) = 3u;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    prow = fps | 6060u | (3410u << 16);
    assert(og_i_prores_row_bps(&prow, 3410000000u, FX_Z63_OG_FILE_PRORES_422) == 3410000000u);
    assert(og_i_prores_row_bps(&prow, 0u, sel.file_type) == 0u);
    assert(prow == (fps | 6060u | (3410u << 16)));
    assert(og_i_prores_row_bps(&prow, 3410000000u, sel.file_type) == 4040000000u);
    assert(prow == (fps | 6060u | (4040u << 16)));

    /* 8. Sync foreign-word rollback */
    *span16(Z63_OG_SYNC_5_ADDR) = 9999u;
    *span16(Z63_OG_REC6 + 2u) = 3432u;
    assert(fx_z63_opengate_plan(0, 0, (uintptr_t)spec6, 0,0,0,0,0) == Z63_OG_REC6);
    assert(fx_z63_opengate_plan_kind() == 0u);
    assert(*span16(Z63_OG_REC6 + 2u) == 3432u && *span16(Z63_OG_SYNC_5_ADDR) == 9999u);
    assert(fx_z63_opengate_sync(FX_Z63_OG_KIND_6K) == 0);
    assert(*span16(Z63_OG_SYNC_0_ADDR) == 3432u);
    assert(*span16(Z63_OG_SYNC_6_ADDR) == 3402u);
    *span16(Z63_OG_SYNC_5_ADDR) = 3432u;

    /* 9. Detach defers while MOVIE_WORK != 0, then restores */
    *span16(Z63_OG_SYNC_0_ADDR) = 4040u;
    *span32(Z63_OG_MOVIE_WORK) = 1u;
    assert(fx_z63_opengate_service.shared(FX_RESOURCE_DETACH, &own1, 1001u, 0, 0) == FX_OK);
    FxZ63OpenGateDiag diag;
    fx_z63_opengate_diag(&diag);
    assert(diag.policy_valid == 1u && diag.policy_detached == 1u);
    assert(*span16(Z63_OG_SYNC_0_ADDR) == 4040u); /* kept while busy */
    assert(shared_call(&own2, 2002u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_BUSY);
    *span32(Z63_OG_MOVIE_WORK) = 0u;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    fx_z63_opengate_diag(&diag);
    assert(diag.policy_valid == 0u && diag.policy_detached == 0u && diag.latched_kind == 0u);
    assert(*span16(Z63_OG_SYNC_0_ADDR) == 3432u);

    install_glue();
    *span32(Z63_OG_SLOT_FILE_TYPE) = 6u;
    set.expected_revision = fx_z63_opengate_policy_revision();
    set.p.frame_map_count = 2u;
    set.p.frame_maps[1] = (FxZ63OpenGateRowMap){82u,87u,0x3199u,0x3208u,3322u,0u};
    set.p.frame_maps[0] = (FxZ63OpenGateRowMap){70u,75u,0x3192u,0x3203u,3319u,0u};
    assert(!fx_z63_opengate_can_toggle() && !strip.menu_file_type());
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_BUSY);
    ready = 1;
    assert(!strip.menu_file_type());
    gate = 1;
    assert(shared_call(&own1, 1001u, FX_Z63_OPENGATE_POLICY, &set, sizeof(set), &a) == FX_OK);
    assert(!og_i_available(6u) && !og_i_available(4u) && og_i_available(5u));
    assert(!frame_page());
    budget = 1;
    fx_z63_opengate_tick(); fx_z63_opengate_tick(); fx_z63_opengate_tick();
    assert(prepares == 2 && strip.opengate_select(6u, 6u, 8u));
    check_page(1);
    FxNativePage *fp = frame_page();
    assert(fx_z63_frame_row_state((uintptr_t)fp,70u,1u,0,0,0,0,0) == 0u);
    assert(fx_z63_frame_row_state((uintptr_t)fp,75u,1u,0,0,0,0,0) == 1u);
    g_lookup_index = UINT32_MAX;
    assert(fx_z63_frame_select(0,127u,24u,0x3192u,0,0,0,0) == UINT32_MAX);
    uint32_t chosen_rate = 0;
    assert(strip.opengate_current(6u, 0, &chosen_rate) && chosen_rate == 8u);
    g_lookup_index = 2u;
    assert(fx_z63_frame_select(0,127u,24u,0x3192u,0,0,0,0) == 2u);
    assert(fx_z63_frame_mark((uintptr_t)fp,0x3203u,0,0,0,0,0,0) == 0x3192u);
    assert(fx_z63_frame_cursor((uintptr_t)fp,0x3203u,0,0,0,0,0,0) == 0x3192u);
    *span32(Z63_OG_MOVIE_WORD) = 1u;
    *span32(Z63_OG_SLOT_KEY_0F4E) = 6u;
    *span32(Z63_OG_SLOT_KEY_0F50) = 6u;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(fx_z63_opengate_plan_kind() == 6u && *span16(Z63_OG_SYNC_6_ADDR) == 4032u);
    assert(fx_z63_opengate_plan(0, 0, (uintptr_t)spec6, 0,0,0,0,0) == Z63_OG_REC6);
    assert(*span16(Z63_OG_REC6 + 2u) == 4040u);
    assert(fx_z63_frame_select(0,127u,24u,0x3203u,0,0,0,0) == 2u);
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(*span16(Z63_OG_REC6 + 2u) == 3432u);
    assert(*span16(Z63_OG_REC6 + OG_RECORD_BLOCK_OFF) == 100u);
    assert(!fx_z63_opengate_plan_kind() && *span16(Z63_OG_SYNC_6_ADDR) == 3402u);
    assert(strip.opengate_select(6u, 6u, 8u));
    /* Selection must not depend on a built clone page (installed=0 after invalidate). */
    og_i_frame_page_invalidate();
    assert(fx_z63_frame_select(0,127u,24u,0x3192u,0,0,0,0) == 2u);
    uint32_t k_sel = 0u, r_sel = 0u;
    assert(og_i_chosen(6u, &k_sel, &r_sel) && k_sel == 6u && r_sel == 6u);
    /* Selecting a normal row clears OG selection. */
    assert(fx_z63_frame_select(0,127u,24u,0x3203u,0,0,0,0) == 2u);
    assert(!og_i_chosen(6u, &k_sel, &r_sel));
    /* Re-select OG via row with slots not yet committed: latch must stay off,
     * then once slots match, fx_z63_opengate_plan refreshes latch without replan. */
    assert(fx_z63_frame_select(0,127u,24u,0x3192u,0,0,0,0) == 2u);
    *span32(Z63_OG_SLOT_KEY_0F50) = 6u;
    assert(fx_z63_opengate_plan(0, 0, (uintptr_t)spec6, 0,0,0,0,0) == Z63_OG_REC6);
    assert(fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K);
    /* Quality switch slot mismatch (rate/size changed) must clear latch on plan. */
    *span32(Z63_OG_SLOT_KEY_0F50) = FX_Z63_OG_RATE_25;
    (void)fx_z63_opengate_plan(0, 0, (uintptr_t)spec6, 0,0,0,0,0);
    assert(fx_z63_opengate_plan_kind() == 0u);
    *span32(Z63_OG_SLOT_KEY_0F50) = 6u;
    assert(fx_z63_frame_select(0,127u,24u,0x3194u,0,0,0,0) == 2u);
    *span32(Z63_OG_MOVIE_STATE) = 1u;
    assert(!fx_z63_opengate_can_toggle() && !strip.opengate_select(6u, 4u, 8u));
    strip.opengate_clear();
    assert(strip.opengate_current(6u, 0, 0));
    *span32(Z63_OG_MOVIE_STATE) = 0u;
    *span32(Z63_OG_SLOT_KEY_0F50) = 8u;
    (void)fx_z63_opengate_replan(0,0,0,0,0,0,0,0);
    assert(*span16(Z63_OG_SYNC_6_ADDR) == 4032u);
    assert(fx_z63_opengate_plan(0, 0, (uintptr_t)spec6, 0,0,0,0,0) == Z63_OG_REC6);
    assert(*span16(Z63_OG_REC6 + 2u) == 4040u);
    budget = 0;
    /* A still-open projected page can submit its OG row after the lease is lost. */
    assert(fx_z63_frame_select(0,127u,24u,0x3199u,0,0,0,0) == UINT32_MAX);
    assert(fx_z63_frame_select(0,127u,24u,0x3208u,0,0,0,0) == 2u);
    assert(fx_z63_frame_select(0,127u,24u,0x3192u,0,0,0,0) == UINT32_MAX);
    assert(fx_z63_frame_select(0,127u,24u,0x3203u,0,0,0,0) == 2u);
    fx_z63_opengate_tick();
    assert(*span16(Z63_OG_REC6 + 2u) == 3432u);
    assert(*span16(Z63_OG_REC6 + OG_RECORD_BLOCK_OFF) == 100u);
    assert(!frame_page() && stops == 1 && *span16(Z63_OG_SYNC_6_ADDR) == 3402u);
    budget = 1;
    fx_z63_opengate_tick();
    assert(prepares == 3 && !strip.opengate_current(6u, 0, 0));
    aborted = 1;
    assert(!og_i_available(6u) && !strip.menu_file_type());
    aborted = 0;
    for (uint32_t f = 2u; f <= 3u; ++f) {
        *span32(Z63_OG_SLOT_FILE_TYPE) = f;
        assert(!og_i_available(f) && !og_i_h265_active() && !og_i_select_for_file(f, 2u, 6u));
        uint32_t row = f == 2u ? 0x3109u : 0x311au;
        assert(fx_z63_frame_select(0,0,0,row,0,0,0,0) == row);
    }
    fx_z63_opengate_tick();
    assert(stops == 2);
    assert(fx_z63_opengate_service.shared(FX_RESOURCE_DETACH, &own1, 1001u, 0, 0) == FX_OK);
    check_page(0);
    free(g_span);
    printf("PASS opengate v2\n");
    return 0;
}
'''


class OpenGateModuleServiceTests(unittest.TestCase):
    def test_r_arch_11_no_raw_firmware_addrs_in_c(self) -> None:
        for rel in (
            'opengate_svc.c',
            'opengate_glue.c',
            'opengate_ops.c',
            'opengate_nraw.c',
            'opengate_hooks.c',
            'opengate_af.c',
            'port_abi/port_opengate.h',
        ):
            text = (MS / rel).read_text(encoding='utf-8')
            hits = RAW_ADDR_RE.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {rel}: {hits}')

    def test_pie_safe_gates_and_no_imenu_pollution(self) -> None:
        asm = (MS / 'opengate_gates.S').read_text(encoding='utf-8')
        self.assertIn('.macro PIE_JUMP target', asm)
        self.assertIn('PIE_JUMP \\target', asm)
        self.assertIn('Z63_OG_STOCK_SZ_DD44', asm)
        self.assertIn('Z63_OG_STOCK_SZ_E078', asm)
        self.assertIn('Z63_OG_STOCK_SZ_E184', asm)
        self.assertNotRegex(asm, r'(?m)^\s*(?:\.global|\.type|\.size).*imenu')
        self.assertNotIn('fx_z63_imenu_dial_cur_gate:', asm)
        self.assertNotIn('.global fx_z63_imenu_dial_cur_gate', asm)
        self.assertNotIn('\n    b fx_z63_og_stock_', asm)
        self.assertNotIn('og_set 20', asm)
        self.assertNotIn('og_set 23', asm)
        self.assertIn('og_set_callee 20', asm)
        self.assertIn('og_set_callee 23', asm)
        self.assertIn('og_set_saved  13', asm)

    def test_route_table_108_unique(self) -> None:
        hdr = (MS / 'opengate_addrs.h').read_text(encoding='utf-8')
        sites = re.findall(r'^#define\s+(Z63_OG_\w+_SITE)\s+OG_U64\((0x[0-9a-fA-F]+)\)', hdr, re.M)
        self.assertEqual(len(sites), 108)
        routes = json.loads((ROOT / 'targets/z63-c201-module-services.json').read_text())['routes']
        by_site = {int(r['site'], 16): r for r in routes}
        self.assertEqual(len(routes), len(by_site))
        self.assertEqual(by_site[0x40d1b770]['symbol'], 'rwpr_on_describe')
        for site, name in [(0x40d223f0, 'prores'), (0x40d224b0, 'prores_raw')]:
            row = by_site[site]
            self.assertFalse(row['link'])
            self.assertEqual(int(row['before'], 16), 0xf9000a68)
            self.assertEqual(row['symbol'], f'fx_z63_og_{name}_row_store_gate')
        for _, site in sites:
            self.assertIn(int(site, 16), by_site)
        addrs = [int(a, 16) for _, a in sites]
        self.assertEqual(len(addrs), len(set(addrs)), 'duplicate route site address')
        for name, _ in sites:
            self.assertNotIn('IMENU', name)

    def test_plugin_abi_exact_layout(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-og-abi-') as tmp:
            src = Path(tmp) / 'abi_check.c'
            obj = Path(tmp) / 'abi_check.o'
            src.write_text(ABI_CHECK_C, encoding='utf-8')
            cmd = [clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                   *inc_flags, '-c', str(src), '-o', str(obj)]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'ABI check failed:\n{res.stdout}{res.stderr}')

        if PLUGIN_INC.is_dir():
            sdk_h = (PLUGIN_INC / 'fenestra_z63_sdk.h').read_text(encoding='utf-8')
            svc_h = (PLUGIN_INC / 'fenestra_opengate_service.h').read_text(encoding='utf-8')
            port_h = (MS / 'port_abi/port_opengate.h').read_text(encoding='utf-8')
            for needle in ('"z63.opengate"', 'FX_Z63_OPENGATE_VERSION',
                           'FX_Z63_OG_FILE_PRORES_422', 'FX_Z63_OG_KIND_6K'):
                self.assertIn(needle, sdk_h)
                self.assertIn(needle, port_h)
            for op in ('FX_Z63_OPENGATE_STATUS', 'FX_Z63_OPENGATE_SELECT',
                       'FX_Z63_OPENGATE_CLEAR', 'FX_Z63_OPENGATE_FILE_ALLOWED',
                       'FX_Z63_OPENGATE_RECORD_HEIGHT', 'FX_Z63_OPENGATE_PRORES_ROW_BPS',
                       'FX_Z63_OPENGATE_POLICY'):
                self.assertIn(op, svc_h)
                self.assertIn(op, port_h)

    def test_aarch64_freestanding_compile_and_symbols(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-og-a64-') as tmp:
            objs = []
            for src in ('opengate_svc.c', 'opengate_ops.c', 'opengate_nraw.c', 'opengate_hooks.c', 'opengate_af.c', 'opengate_gates.S'):
                obj = Path(tmp) / (src + '.o')
                cmd = [
                    clang, '-target', 'aarch64-none-elf',
                    '-fPIE', '-ffreestanding', '-DFX_FREESTANDING',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                    *inc_flags, '-c', str(MS / src), '-o', str(obj),
                ]
                res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
                self.assertEqual(res.returncode, 0, f'{src} failed:\n{res.stdout}{res.stderr}')
                objs.append(obj)

            nm = LLVM_NM if Path(LLVM_NM).is_file() else shutil.which('llvm-nm')
            if nm:
                sym_out = subprocess.check_output([nm, '-g', '--defined-only', *map(str, objs)], text=True)
                self.assertIn('fx_z63_opengate_service', sym_out)
                self.assertIn('fx_z63_og_tail_d78c', sym_out)
                self.assertIn('fx_z63_og_tail_d804', sym_out)
                self.assertIn('fx_z63_og_tail_da18', sym_out)
                self.assertIn('fx_z63_og_prores_row_store_gate', sym_out)
                self.assertIn('fx_z63_og_prores_raw_row_store_gate', sym_out)
                self.assertNotIn('fx_z63_imenu_dial_cur_gate', sym_out)

    def test_unconfigured_live_view_wrappers_have_small_stack_frames(self) -> None:
        # A policy snapshot is larger than this entire wrapper budget. These
        # routes are installed in live view even without an Open Gate owner.
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        frames = {}
        with tempfile.TemporaryDirectory(prefix='ms-og-stack-') as tmp:
            for stem in ('opengate_hooks', 'opengate_svc'):
                obj = Path(tmp) / (stem + '.o')
                subprocess.run([
                    clang, '-target', 'aarch64-none-elf', '-fPIE', '-ffreestanding',
                    '-DFX_FREESTANDING', '-mgeneral-regs-only', '-Oz', '-fstack-usage',
                    *(f'-I{p}' for p in INCLUDES), '-c', str(MS / (stem + '.c')), '-o', str(obj),
                ], check=True, timeout=60)
                for line in obj.with_suffix('.su').read_text().splitlines():
                    func, size, kind = line.split('\t')
                    frames[func.rsplit(':', 1)[-1]] = (int(size), kind)
        for suffix in ('plan', 'replan', 'dims', 'plan_kind', 'classify'):
            with self.subTest(entry=suffix):
                size, kind = frames['fx_z63_opengate_' + suffix]
                self.assertEqual(kind, 'static')
                self.assertLessEqual(size, 192)

    def test_host_behavior(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-og-host-') as tmp:
            harness = Path(tmp) / 'harness.c'
            exe = Path(tmp) / 'harness.exe'
            harness.write_text(HARNESS, encoding='utf-8')
            fixture = Path(tmp) / 'glue_fixture.c'
            fixture.write_text(GLUE_FIXTURE, encoding='utf-8')
            profile = runpy.run_path(str(ROOT / 'tests/test_z63_milestone2_host.py'))['STUB_PROFILE']
            (Path(tmp) / 'platform_port_profile.h').write_text(profile, encoding='utf-8')
            cmd = [
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                *inc_flags, f'-I{tmp}', f'-I{ROOT / "src/platform/common"}', str(fixture),
                str(MS / 'opengate_glue.c'),
                str(MS / 'opengate_svc.c'),
                str(MS / 'opengate_ops.c'),
                str(MS / 'opengate_nraw.c'),
                str(MS / 'opengate_hooks.c'),
                str(MS / 'opengate_af.c'),
                str(MS / 'recording_state.c'),
                str(harness),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'host build failed:\n{res.stdout}{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
            self.assertEqual(run.returncode, 0, f'host run failed:\n{run.stdout}{run.stderr}')
            self.assertIn('PASS opengate v2', run.stdout)


if __name__ == '__main__':
    unittest.main()
