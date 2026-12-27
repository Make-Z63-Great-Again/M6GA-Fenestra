"""Host & AArch64 freestanding verification for camera.sensor.black_level v1 and z63.raw.precapture v1."""
from __future__ import annotations
import os

import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
CLANG = os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'clang.exe')
PLUGINS_ROOT = Path(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')))
BL_SDK = PLUGINS_ROOT / 'blacklevel/include/fenestra_z63_sdk.h'
BL_HOOKS = PLUGINS_ROOT / 'blacklevel/hooks.json'
PC_SDK = PLUGINS_ROOT / 'raw_precapture/include/fenestra_z63_sdk.h'

RAW_ADDR_RE = re.compile(r'\b0x(?:4[01][0-9a-fA-F]{6}|a0[0-9a-fA-F]{7}|84[0-9a-fA-F]{7})(?:[uUlL]*)\b', re.I)

INCLUDES = [
    ROOT / 'include',
    MS,
    MS / 'port_abi',
]

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "services.h"
#include "blacklevel_addrs.h"
#include "raw_precapture_addrs.h"
#include "port_blacklevel.h"
#include "port_raw_precapture.h"

extern const FxZ63ModuleService fx_z63_blacklevel_service;
extern const FxZ63ModuleService fx_z63_raw_precapture_service;

/* --- Shared test hooks for firmware.h & services.h --- */
static int g_master_on = 1;
static uint32_t g_route_word = 0x14000000u;
static uint64_t g_route_fail_addr = 0u;
static uint32_t g_route_fail_word = 0u;

static uint8_t g_bl_ctx[0x200];
static uint32_t g_bl_step = 0u;
static uint8_t g_bl_skip = 0u;

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == Z63_BL_CTX_ADDR)  return g_bl_ctx;
    if (at == Z63_BL_STEP_ADDR) return (const volatile uint8_t *)&g_bl_step;
    if (at == Z63_BL_SKIP_ADDR) return &g_bl_skip;
    if (g_route_fail_addr && at == g_route_fail_addr)
        return (const volatile uint8_t *)&g_route_fail_word;
    return (const volatile uint8_t *)&g_route_word;
}

/* --- Host stubs for blacklevel stock functions --- */
static uint32_t g_bl_stock_ret = 0u;
static uint32_t g_bl_send_count = 0u;
static uint32_t g_bl_last_pkt = 0u;
static uint32_t g_bl_last_lens = 0u;
static uint32_t g_bl_row_state_arg = 99u;
static uint32_t g_bl_offset_group = 0u, g_bl_offset_val = 0u;
static uint32_t g_bl_addable_ret = 1u;
static int g_bl_monitor_on = 0;

static int bl_monitor_cb(uint64_t window) { return g_bl_monitor_on && window == 0x1000u; }

uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx) { (void)type; (void)ctx; return g_bl_stock_ret; }
uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags) { (void)sel; (void)flags; return g_bl_stock_ret; }
uint32_t fx_z63_bl_stock_pass(void) { g_bl_step = 0u; return g_bl_stock_ret; }
uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx) { (void)type; (void)ctx; return g_bl_stock_ret; }
uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens) {
    ++g_bl_send_count;
    g_bl_last_pkt = *(const uint32_t *)(uintptr_t)bytes;
    g_bl_last_lens = *(const uint32_t *)(uintptr_t)lens;
    return 0u;
}
void fx_z63_bl_stock_cs_offset(uint32_t group, uint32_t offset) {
    g_bl_offset_group = group;
    g_bl_offset_val = offset;
}
uint64_t fx_z63_bl_stock_row_state(uint64_t window, uint32_t index, uint32_t state) {
    (void)window; (void)index;
    g_bl_row_state_arg = state;
    return state;
}
void *fx_z63_bl_stock_row_value(uint64_t window, uint32_t id, uint32_t widget) {
    (void)window; (void)id; (void)widget;
    return (void *)(uintptr_t)0x5555u;
}
uint32_t fx_z63_bl_stock_addable(uint32_t code) { (void)code; return g_bl_addable_ret; }

/* --- Host stubs for raw_precapture --- */
static int g_ready, g_pc_gate;
int fx_z63_app_ready(void) { return g_ready; }
int fx_test_video_gate(uint32_t id) { return id == 39u && g_pc_gate; }
static uint32_t g_pc_hdr = 1u;
static uint32_t g_pc_raw_lossless = 0u;
static uint32_t g_pc_release = 3u;     /* C30 */
static uint32_t g_pc_quality = 0u;     /* RAW+JPEG */
static uint32_t g_pc_comp = 4u;        /* HE */
static uint32_t g_pc_tier = 1u;
static uint32_t g_pc_star = 0u;
static uint32_t g_pc_free_calls = 0u;
static uint32_t g_pc_now_calls = 0u;
static uint32_t g_pc_mark_seen_mode = 99u;
static uint64_t g_pc_mark_mode_addr = 0u;
static int g_pc_win_ok = 1;
static uint32_t g_pc_reads;
static uint32_t g_pc_keys[3];

int fx_test_z63_pc_window(uint64_t address, uint64_t bytes, uint32_t mode) {
    (void)address; (void)bytes; (void)mode;
    return g_pc_win_ok;
}

uint32_t fx_z63_pc_stock_setting_get(uint32_t key) {
    if (g_pc_reads < 3u) g_pc_keys[g_pc_reads] = key;
    ++g_pc_reads;
    switch (key) {
    case FX_Z63_PC_KEY_HDR:          return g_pc_hdr;
    case FX_Z63_PC_KEY_RAW_LOSSLESS: return g_pc_raw_lossless;
    case FX_Z63_PC_KEY_RELEASE:      return g_pc_release;
    case FX_Z63_PC_KEY_QUALITY:      return g_pc_quality;
    case FX_Z63_PC_KEY_COMPRESSION:  return g_pc_comp;
    case FX_Z63_PC_KEY_JPEG_TIER:    return g_pc_tier;
    case FX_Z63_PC_KEY_STAR:         return g_pc_star;
    case FX_Z63_PC_KEY_EFF_QUALITY:  return 6u; /* stock forced JPEG */
    default:                         return 0u;
    }
}

int32_t fx_z63_pc_stock_batch_get(const uint32_t *keys, int32_t *values, uint32_t count) {
    for (uint32_t i = 0u; i < count; ++i)
        values[i] = (int32_t)fx_z63_pc_stock_setting_get(keys[i]);
    return 0;
}

uint64_t fx_z63_pc_stock_mark(uint64_t req, uint64_t ids, uint64_t q,
                              uint64_t a3, uint64_t a4, uint64_t a5,
                              uint64_t a6, uint64_t a7) {
    (void)req; (void)ids; (void)q; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    if (g_pc_mark_mode_addr)
        g_pc_mark_seen_mode = *(const uint32_t *)(uintptr_t)g_pc_mark_mode_addr;
    return 0x42u;
}

uint64_t fx_z63_pc_stock_free(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++g_pc_free_calls;
    return 1u;
}

uint64_t fx_z63_pc_stock_now(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++g_pc_now_calls;
    return 0u;
}

uint64_t fx_z63_pc_stock_fill(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 0x77u;
}

static void test_blacklevel(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q;
    FxServiceReply a;
    int32_t detail = -1;

    assert(fx_z63_blacklevel_routes_check(&detail) == 0u && detail == 0);

    /* Initial status: revision >= 1, inactive, writable=1, stills=0 */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STATUS, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63BlacklevelStatus));
    FxZ63BlacklevelStatus st;
    memcpy(&st, a.data, sizeof(st));
    assert(st.revision == 1u && st.active == 0u && st.writable == 1u && st.stills_opt_in == 0u);

    /* Bad revision -> FX_STALE */
    FxZ63BlacklevelSet set;
    memset(&set, 0, sizeof(set));
    set.revision = 99u;
    set.active = 1u;
    set.mode_first = 8u;
    set.mode_last = 16u;
    set.lens_word = 4u;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &set, sizeof(set)); q.bytes = sizeof(set);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_SET, &q, &a) == FX_STALE);

    /* Bad action -> FX_ARGUMENT */
    set.revision = 1u;
    set.gain_action = 9u;
    memcpy(q.data, &set, sizeof(set)); q.bytes = sizeof(set);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_SET, &q, &a) == FX_ARGUMENT);

    /* Valid SET matching plugins/blacklevel build_policy */
    memset(&set, 0, sizeof(set));
    set.revision = 1u;
    set.active = 1u;
    set.mode_first = 8u;
    set.mode_last = 16u;
    set.mode_inhibit_mask = 0xffu;
    set.mode_inhibit_allowed = 0u;
    set.capture_inhibit_mask = 0u;
    set.capture_inhibit_allowed = 0u;
    set.gain_action = FX_Z63_BLACKLEVEL_SEND_FAST;
    set.publish_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.pass_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.start_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.capture_action = FX_Z63_BLACKLEVEL_SEND_SLOW;
    set.publish_selector = 1u;
    set.publish_step_blocked = 2u;
    set.publish_flags_mask = 4u;
    set.publish_flags_blocked = 4u;
    set.publish_skip_mask = 1u;
    set.publish_skip_blocked = 1u;
    set.publish_aux_mask = ~0u;
    set.publish_aux_blocked = 1u;
    set.pass_step_before = 2u;
    set.pass_step_after = 0u;
    set.fast_packet = 0x08302881u;
    set.slow_packet = 0x01302881u;
    set.lens_word = 4u;
    set.row_hide_limit = 97u;
    set.row_value_id = 0x3487u;
    set.row_value_widget = 0x4dc0u;
    set.offset_group = 3u;
    set.offset_from = 2u;
    set.offset_to = 1u;
    set.blocked_code = 0x4033u;
    memcpy(q.data, &set, sizeof(set)); q.bytes = sizeof(set);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_SET, &q, &a) == FX_OK);

    /* Status bumped revision to 2, active=1 */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.revision == 2u && st.active == 1u);

    /* Setup valid mode=10, inhibit=0, aux=0 */
    memset(g_bl_ctx, 0, sizeof(g_bl_ctx));
    uint32_t mode = 10u;
    memcpy(g_bl_ctx, &mode, 4u);
    g_bl_step = 1u;
    g_bl_skip = 0u;
    g_bl_send_count = 0u;

    /* Gain sends FAST packet */
    assert(fx_z63_blacklevel_gain(0u, (uint64_t)(uintptr_t)g_bl_ctx) == 0u);
    assert(g_bl_send_count == 1u && g_bl_last_pkt == 0x08302881u && g_bl_last_lens == 4u);

    /* Publish sends SLOW when allowed, blocked when skip bit0 set */
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(g_bl_send_count == 2u && g_bl_last_pkt == 0x01302881u);
    g_bl_skip = 1u;
    assert(fx_z63_blacklevel_publish(1u, 0u) == 0u);
    assert(g_bl_send_count == 2u);
    g_bl_skip = 0u;

    /* Pass sends SLOW on step 2 -> 0 */
    g_bl_step = 2u;
    assert(fx_z63_blacklevel_pass() == 0u);
    assert(g_bl_send_count == 3u && g_bl_last_pkt == 0x01302881u);

    /* Start sends SLOW when inhibit==0, blocked when inhibit!=0 */
    assert(fx_z63_blacklevel_start(0u, (uint64_t)(uintptr_t)g_bl_ctx) == 0u);
    assert(g_bl_send_count == 4u);
    g_bl_ctx[0x188u] = 1u;
    assert(fx_z63_blacklevel_start(0u, (uint64_t)(uintptr_t)g_bl_ctx) == 0u);
    assert(g_bl_send_count == 4u);
    /* Capture ignores inhibit because capture_inhibit_mask==0 */
    assert(fx_z63_blacklevel_capture(0u, (uint64_t)(uintptr_t)g_bl_ctx) == 0u);
    assert(g_bl_send_count == 5u);
    g_bl_ctx[0x188u] = 0u;

    /* Menu hooks */
    fx_z63_blacklevel_set_monitor_cb(bl_monitor_cb);
    g_bl_monitor_on = 1;
    (void)fx_z63_bl_menu_row_show(0x1000u, 10u, 1u);
    assert(g_bl_row_state_arg == 0u);
    (void)fx_z63_bl_menu_row_show(0x2000u, 10u, 1u);
    assert(g_bl_row_state_arg == 1u);
    assert(fx_z63_bl_menu_row_value(0x1000u, 0x3487u, 0x4dc0u) == 0);
    assert(fx_z63_bl_menu_row_value(0x2000u, 0x3487u, 0x4dc0u) != 0);
    fx_z63_bl_menu_offset(3u, 2u);
    assert(g_bl_offset_group == 3u && g_bl_offset_val == 1u);
    assert(fx_z63_bl_menu_addable(0x4033u) == 0u);
    assert(fx_z63_bl_menu_addable(0x1234u) == 1u);

    /* STILLS op */
    FxZ63BlacklevelChoice ch = {1u, 0u};
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &ch, sizeof(ch)); q.bytes = sizeof(ch);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STILLS, &q, &a) == FX_OK);
    ch.reserved = 1u;
    memcpy(q.data, &ch, sizeof(ch)); q.bytes = sizeof(ch);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STILLS, &q, &a) == FX_ARGUMENT);

    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.stills_opt_in == 1u);

    /* stop() clears policy and stills */
    fx_z63_blacklevel_service.stop();
    assert(fx_z63_blacklevel_gain(0u, (uint64_t)(uintptr_t)g_bl_ctx) == 0u);
    assert(g_bl_send_count == 5u);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.active == 0u && st.stills_opt_in == 0u && st.revision == 3u);

    /* Master off rejects SET/STILLS with FX_INTERRUPTED */
    g_master_on = 0;
    ch.value = 1u; ch.reserved = 0u;
    memcpy(q.data, &ch, sizeof(ch)); q.bytes = sizeof(ch);
    assert(fx_z63_blacklevel_service.call(&own, FX_Z63_BLACKLEVEL_STILLS, &q, &a) == FX_INTERRUPTED);
    g_master_on = 1;

    /* Route check detects stock word on site #11 (addable1) */
    g_route_fail_addr = Z63_BL_ADDABLE1_SITE;
    g_route_fail_word = Z63_BL_ADDABLE1_STOCK;
    assert(fx_z63_blacklevel_routes_check(&detail) == 2u && detail == 11);
    g_route_fail_addr = 0u;
}

static void test_raw_precapture(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q;
    FxServiceReply a;
    int32_t detail = -1;

    assert(fx_z63_raw_pc_routes_check(&detail) == 0u && detail == 0);

    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_INTERRUPTED);
    g_ready = 1;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_INTERRUPTED);
    g_pc_gate = 1;
    /* SNAPSHOT */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63RawPrecaptureInputs));
    FxZ63RawPrecaptureInputs in;
    memcpy(&in, a.data, sizeof(in));
    assert(in.control_on == 1u && in.release == 3u && in.compression == 4u);

    /* Before CONFIGURE: hsfc stays stock (1) */
    assert(fx_z63_pc_hsfc() == 1u);

    /* CONFIGURE validation */
    FxZ63RawPrecapturePlan plan;
    memset(&plan, 0, sizeof(plan));
    plan.valid = 1u;
    plan.reserved = 1u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_ARGUMENT);

    memset(&plan, 0, sizeof(plan));
    plan.valid = 1u;
    plan.control_on = 1u;
    plan.selected_mode = FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_ARGUMENT);
    plan.selected = plan.combo_enabled = plan.hdr_mode = plan.display_valid = 1u;
    plan.release = g_pc_release; plan.compression = g_pc_comp;
    plan.jpeg_tier = plan.display_quality = g_pc_tier;
    memcpy(q.data, &plan, sizeof(plan));
    g_pc_gate = 0;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_INTERRUPTED);
    g_pc_gate = 1;
    g_route_fail_addr = Z63_PC_KEEP_SITE; g_route_fail_word = Z63_PC_KEEP_STOCK;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_route_fail_addr = 0u;
    g_pc_quality = 1u;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) != FX_OK);
    g_pc_quality = 0u;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
    g_pc_gate = 0;
    assert(fx_z63_pc_hsfc() == 1u);
    g_pc_gate = 1;

    /* Now hsfc is suppressed to 0 for C30+HE */
    assert(fx_z63_pc_hsfc() == 0u);

    /* STATUS reflects active frame_mode=RAW+JPEG(0), hsfc=0 */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_STATUS, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63RawPrecaptureStatus));
    FxZ63RawPrecaptureStatus st;
    memcpy(&st, a.data, sizeof(st));
    assert(st.allowed == 1u && st.hsfc == 0u && st.frame_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG);

    /* Quality display mirror: RAW+JPEG tier=1 -> 1; RAW -> 3 */
    assert(fx_z63_pc_quality_read(FX_Z63_PC_KEY_EFF_QUALITY) == 1u);
    assert(fx_z63_pc_quality_read(FX_Z63_PC_KEY_RELEASE) == 3u);
    uint32_t keys[2] = {FX_Z63_PC_KEY_RELEASE, FX_Z63_PC_KEY_EFF_QUALITY};
    int32_t vals[2] = {0, 0};
    assert(fx_z63_pc_quality_batch(keys, vals, 2u) == 0);
    assert(vals[0] == 3 && vals[1] == 1);

    /* combo_enabled check */
    uint32_t shadow[0x400 / 4];
    memset(shadow, 0, sizeof(shadow));
    shadow[0x0cu / 4u] = FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG;
    shadow[0xdcu / 4u] = 4u; /* HE */
    shadow[0x37cu / 4u] = 1u;
    shadow[0x3a8u / 4u] = 0u;
    assert(fx_z63_pc_combo_enabled(3u, shadow) == 1);
    assert(fx_z63_pc_combo_enabled(0u, shadow) == 0);

    /* Turn the dial before the next plugin snapshot. Never borrow the old mode. */
    const uint32_t dial[] = {6u, 3u, 5u, 4u, 6u, 3u};
    for (uint32_t i = 0u; i < sizeof(dial) / sizeof(dial[0]); ++i) {
        g_pc_release = dial[i];
        assert(fx_z63_pc_hsfc() == 1u);
        g_pc_reads = 0u;
        assert(fx_z63_pc_combo_enabled(g_pc_release, shadow) == 0);
        assert(g_pc_reads == 0u); /* property lock is held */
        assert(fx_z63_pc_quality_read(FX_Z63_PC_KEY_EFF_QUALITY) == 6u);
        assert(fx_z63_pc_quality_batch(keys, vals, 2u) == 0 && vals[1] == 6);
        q.bytes = 0u;
        assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_STATUS, &q, &a) == FX_OK);
        memcpy(&st, a.data, sizeof(st));
        assert(st.allowed == 0u && st.hsfc == 1u && st.frame_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
        uint32_t valid, mode;
        fx_z63_pc_diag(&valid, &mode, 0);
        assert(!valid && mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
        plan.release = g_pc_release;
        memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
        assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
        assert(fx_z63_pc_hsfc() == 0u);
        g_pc_reads = 0u;
        assert(fx_z63_pc_combo_enabled(g_pc_release, shadow) == 1 && g_pc_reads == 0u);
        assert(fx_z63_pc_quality_read(FX_Z63_PC_KEY_EFF_QUALITY) == 1u);
    }
    /* Single/timer can leave the last high-speed release in the settings table. */
    g_pc_hdr = 0u;
    assert(fx_z63_pc_quality_read(FX_Z63_PC_KEY_EFF_QUALITY) == 6u);
    g_pc_hdr = 1u; g_pc_raw_lossless = 1u;
    assert(fx_z63_pc_quality_batch(keys, vals, 2u) == 0 && vals[1] == 6);
    g_pc_raw_lossless = 0u;
    g_pc_quality = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG; g_pc_tier = 2u;
    assert(fx_z63_pc_quality_read(FX_Z63_PC_KEY_EFF_QUALITY) == 6u);
    g_pc_quality = FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG; g_pc_tier = 1u;
    g_pc_reads = 0u;
    assert(fx_z63_pc_quality_batch(keys, vals, 1u) == 0 && g_pc_reads == 1u);

    /* Ring ledger pin/dup/full/unpin */
    FxZ63PcRing ring;
    fx_z63_pc_ring_init(&ring);
    for (uintptr_t i = 1u; i <= FX_Z63_PC_RING_SLOTS; ++i)
        assert(fx_z63_pc_ring_pin(&ring, i * 0x1000u, i) == FX_Z63_PC_RING_OK);
    assert(fx_z63_pc_ring_pin(&ring, 0x1000u, 99u) == FX_Z63_PC_RING_DUPLICATE);
    assert(fx_z63_pc_ring_pin(&ring, 0x99000u, 99u) == FX_Z63_PC_RING_FULL);
    assert(ring.used == 8u && ring.rejected == 1u);
    assert(fx_z63_pc_ring_unpin(&ring, 0x1000u) == 0x1000u);
    assert(ring.used == 7u && !fx_z63_pc_ring_holds(&ring, 0x1000u));

    /* Full mark -> keep -> restore -> fill lifecycle (6064x4040 HE = 9186816) */
    static _Alignas(512) uint8_t payload[64];
    static _Alignas(16) uint8_t strip[0x80];
    static _Alignas(16) uint8_t frame[0x800];
    static _Alignas(16) uint8_t meta[0x2600];
    static _Alignas(16) uint8_t ybuf[0x200];
    static _Alignas(16) uint8_t entry[0x300];
    static _Alignas(16) uint8_t req[0x80];
    static _Alignas(16) uint64_t slot = 0u;
    memset(strip, 0, sizeof(strip));
    memset(frame, 0, sizeof(frame));
    memset(meta, 0, sizeof(meta));
    memset(ybuf, 0, sizeof(ybuf));
    memset(entry, 0, sizeof(entry));
    memset(req, 0, sizeof(req));

    /* strip: format=(3,5), dims=(4040<<16)|6064, payload=payload */
    uint32_t f0 = 3u, f1 = 5u, dims = (4040u << 16) | 6064u;
    uint64_t pay_addr = (uint64_t)(uintptr_t)payload;
    memcpy(strip + 0x30u, &f0, 4u);
    memcpy(strip + 0x34u, &f1, 4u);
    memcpy(strip + 0x38u, &dims, 4u);
    memcpy(strip + 0x40u, &pay_addr, 8u);

    /* meta: kind=3, seq=7, mode=JPEG(3), write=0 */
    uint32_t mkind = 3u, mseq = 7u, mmode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    memcpy(meta + 0x0u, &mkind, 4u);
    memcpy(meta + 0x120u, &mseq, 4u);
    memcpy(meta + 0x294u, &mmode, 4u);

    /* frame: id group containing nibble 2 (RAW), y, strip, meta */
    uint32_t groups = 1u, id_count = 1u, id_val = 0x12u;
    uint64_t y_addr = (uint64_t)(uintptr_t)ybuf;
    uint64_t s_addr = (uint64_t)(uintptr_t)strip;
    uint64_t m_addr = (uint64_t)(uintptr_t)meta;
    memcpy(frame + 0x14u, &groups, 4u);
    memcpy(frame + 0x18u, &id_count, 4u);
    memcpy(frame + 0x1cu, &id_val, 4u);
    memcpy(frame + 0x620u, &y_addr, 8u);
    memcpy(frame + 0x6c0u, &s_addr, 8u);
    memcpy(frame + 0x710u, &m_addr, 8u);

    /* req */
    uint64_t mq_addr = m_addr + 0x26cu;
    uint64_t ids_addr = (uint64_t)(uintptr_t)(frame + 0x14u);
    uint64_t q_addr = (uint64_t)(uintptr_t)(frame + 0x38u);
    memcpy(req + 0x18u, &m_addr, 8u);
    memcpy(req + 0x20u, &mq_addr, 8u);
    memcpy(req + 0x30u, &mseq, 4u);

    g_pc_mark_mode_addr = m_addr + 0x294u;
    g_pc_release = 5u;
    assert(fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
    g_pc_release = 3u;
    g_pc_mark_seen_mode = 99u;
    assert(fx_z63_pc_mark((uint64_t)(uintptr_t)req, ids_addr, q_addr, 0u, 0u, 0u, 0u, 0u) == 0x42u);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG);
    /* Restored back to JPEG after stock mark returns */
    uint32_t post_mode = 0u;
    memcpy(&post_mode, meta + 0x294u, 4u);
    assert(post_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);

    /* keep pins strip & stores slot (does not call stock_free) */
    g_pc_free_calls = 0u;
    assert(fx_z63_pc_keep(s_addr, (uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)&slot) == 0u);
    assert(g_pc_free_calls == 0u);
    assert(slot == s_addr && fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)s_addr));

    /* restore puts strip back on frame+0x6c0 */
    uint64_t zero = 0u;
    memcpy(frame + 0x6c0u, &zero, 8u);
    (void)fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, (uint64_t)(uintptr_t)frame);
    uint64_t restored = 0u;
    memcpy(&restored, frame + 0x6c0u, 8u);
    assert(restored == s_addr && g_pc_now_calls == 1u);

    /* fill writes desc (bytes = 9186816) and unpins */
    uint32_t wmode = 1u;
    uint64_t desc_addr = y_addr + 0x58u;
    uint64_t pfull = y_addr + 0x100u, pfhd = y_addr + 0x120u, pvga = y_addr + 0x140u;
    memcpy(entry + 0x0u, &desc_addr, 8u);
    memcpy(entry + 0x8u, &pfhd, 8u);
    memcpy(entry + 0x10u, &pvga, 8u);
    memcpy(entry + 0x20u, &pfull, 8u);
    memcpy(entry + 0x2b8u, &wmode, 4u);
    assert(fx_z63_pc_fill(0u, (uint64_t)(uintptr_t)frame, y_addr, 0u, 0u, (uint64_t)(uintptr_t)entry, 0u, 0u) == 0x77u);
    uint64_t got_bytes = 0u, got_pay = 0u;
    memcpy(&got_bytes, ybuf + 0x58u + 0x18u, 8u);
    memcpy(&got_pay, ybuf + 0x58u + 0x10u, 8u);
    assert(got_bytes == 9186816u && got_pay == pay_addr);
    assert(!fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)s_addr));
    assert(fx_z63_pc_ring()->admitted == 1u &&
           fx_z63_pc_ring()->kept == 1u &&
           fx_z63_pc_ring()->published == 1u);

    /* RAW only, then a cancelled half press (the frame lost its RAW id). */
    g_pc_quality = plan.quality = plan.selected_mode = plan.status_frame_mode = FX_Z63_RAW_PRECAPTURE_FRAME_RAW;
    plan.display_quality = 3u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
    assert(fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW);
    assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 0u);
    memcpy(frame + 0x14u, &zero, 4u);
    memcpy(frame + 0x6c0u, &zero, 8u);
    (void)fx_z63_pc_restore((uintptr_t)&slot, (uintptr_t)frame);
    assert(!fx_z63_pc_ring()->used);
    memcpy(frame + 0x14u, &groups, 4u);
    (void)fx_z63_pc_restore((uintptr_t)&slot, (uintptr_t)frame);
    memcpy(&restored, frame + 0x6c0u, 8u);
    assert(!restored); /* stale slot */
    memcpy(frame + 0x6c0u, &s_addr, 8u);
    assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 0u);
    memset(ybuf, 0, sizeof(ybuf));
    memcpy(entry + 0x20u, &zero, 8u); /* no JPEG preview on this path */
    (void)fx_z63_pc_fill(0, (uintptr_t)frame, y_addr, 0, 0, (uintptr_t)entry, 0, 0);
    assert(fx_z63_pc_ring()->published == 2u && !fx_z63_pc_ring()->used);
    assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 0u);
    g_pc_gate = 0;
    memset(ybuf, 0, sizeof(ybuf));
    (void)fx_z63_pc_fill(0, (uintptr_t)frame, y_addr, 0, 0, (uintptr_t)entry, 0, 0);
    assert(fx_z63_pc_ring()->published == 2u && !fx_z63_pc_ring()->used);
    assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 1u);
    g_pc_gate = 1;
    assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 0u);
    /* stop() clears plan -> hsfc back to stock */
    fx_z63_raw_precapture_service.stop();
    g_pc_reads = 0u;
    assert(fx_z63_pc_hsfc() == 1u);
    assert(g_pc_reads == 3u && g_pc_keys[0] == FX_Z63_PC_KEY_HDR &&
           g_pc_keys[1] == FX_Z63_PC_KEY_RELEASE && g_pc_keys[2] == FX_Z63_PC_KEY_RAW_LOSSLESS);
    uint32_t pv = 9u, fm = 9u, mc = 0u;
    fx_z63_pc_diag(&pv, &fm, &mc);
    assert(pv == 0u && mc == 3u && !fx_z63_pc_ring()->used);

    /* Synthetic crop, not a claim about the sensor window. */
    const uint32_t crop = (2688u << 16) | 4032u;
    const uint32_t limit = 4032u * 2688u * 3u / 8u;
    for (uint32_t pass = 0; pass < 3; ++pass) {
        g_pc_release = plan.release = pass ? 4u : 5u; /* C120 / C60 */
        g_pc_comp = plan.compression = pass == 2 ? 3u : 4u;
        memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
        assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
        if (!pass) {
            memcpy(strip + 0x38u, &crop, 4u);
            memcpy(strip + 0x48u, &limit, 4u);
            (void)fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0);
            assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
            assert(fx_z63_pc_ring()->last_refused == 4u);
        }
        uint32_t length = pass ? limit - pass * 512u : 0u;
        memcpy(strip + 0x38u, pass ? &crop : &dims, 4u);
        memcpy(strip + 0x48u, &length, 4u);
        assert(fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
        assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW);
        assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 0u);
        memcpy(frame + 0x6c0u, &zero, 8u);
        (void)fx_z63_pc_restore((uintptr_t)&slot, (uintptr_t)frame);
        memset(ybuf, 0, sizeof(ybuf));
        (void)fx_z63_pc_fill(0, (uintptr_t)frame, y_addr, 0, 0, (uintptr_t)entry, 0, 0);
        memcpy(&got_bytes, ybuf + 0x58u + 0x18u, 8u);
        memcpy(&got_pay, ybuf + 0x58u + 0x10u, 8u);
        assert(got_bytes == (pass ? length : 9186816u) && got_pay == pay_addr);
        assert(!fx_z63_pc_ring()->used);
    }
    /* Invalidated after pinning: never publish or strand the pin. */
    assert(fx_z63_pc_keep(s_addr, (uintptr_t)frame, (uintptr_t)&slot) == 0u);
    memcpy(strip + 0x48u, &zero, 4u);
    memset(ybuf, 0, sizeof(ybuf));
    (void)fx_z63_pc_fill(0, (uintptr_t)frame, y_addr, 0, 0, (uintptr_t)entry, 0, 0);
    memcpy(&got_pay, ybuf + 0x58u + 0x10u, 8u);
    assert(!got_pay && !fx_z63_pc_ring()->used);
    const uint32_t bad[][2] = {{crop, 0}, {crop, limit + 1u}, {0, 512},
                                {(2688u << 16) | 6065u, 512}};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        memcpy(strip + 0x38u, &bad[i][0], 4u);
        memcpy(strip + 0x48u, &bad[i][1], 4u);
        (void)fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0);
        assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
        assert(fx_z63_pc_ring()->last_refused == (i < 2 ? 5u : 4u));
    }
    fx_z63_raw_precapture_service.stop();

    /* Route check detects stock word on site #11 (pc.tier) */
    g_route_fail_addr = Z63_PC_TIER_SITE;
    g_route_fail_word = Z63_PC_TIER_STOCK;
    assert(fx_z63_raw_pc_routes_check(&detail) == 2u && detail == 11);
    g_route_fail_addr = 0u;
}

int main(void) {
    test_blacklevel();
    test_raw_precapture();
    printf("PASS blacklevel + raw_precapture\n");
    return 0;
}
'''


class BlacklevelRawPrecaptureTests(unittest.TestCase):
    def test_r_arch_11_no_raw_firmware_addrs_in_c(self) -> None:
        for name in ('blacklevel.c', 'raw_precapture.c', 'raw_precapture_ops.c', 'raw_precapture_internal.h'):
            text = (MS / name).read_text(encoding='utf-8')
            hits = RAW_ADDR_RE.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {name}: {hits}')

    def test_pie_safe_gates_and_rel_ro(self) -> None:
        bl_s = (MS / 'blacklevel_gates.S').read_text(encoding='utf-8')
        self.assertIn('.macro PIE_JUMP target', bl_s)
        for sym in (
            'fx_z63_bl_stock_gain',
            'fx_z63_bl_stock_send',
            'fx_z63_bl_stock_publish',
            'fx_z63_bl_stock_pass',
            'fx_z63_bl_stock_dispatch',
            'fx_z63_bl_stock_row_state',
            'fx_z63_bl_stock_row_value',
            'fx_z63_bl_stock_cs_offset',
            'fx_z63_bl_stock_addable',
        ):
            self.assertIn(sym, bl_s)

        pc_s = (MS / 'raw_precapture_gates.S').read_text(encoding='utf-8')
        self.assertIn('.macro PIE_JUMP target', pc_s)
        self.assertIn('.section .data.rel.ro.fx_z63_pc_service,"aw",%progbits', pc_s)
        self.assertIn('.quad fx_z63_pc_combo_enabled', pc_s)
        self.assertIn('PIE_JUMP Z63_PC_TIER_RESUME', pc_s)
        self.assertIn('PIE_JUMP Z63_PC_STAR_RESUME', pc_s)
        self.assertIn('sub w10, w29, #3', pc_s)
        self.assertIn('sub w9, w28, #3', pc_s)
        for sym in (
            'fx_z63_pc_stock_mark',
            'fx_z63_pc_stock_free',
            'fx_z63_pc_stock_now',
            'fx_z63_pc_stock_fill',
            'fx_z63_pc_stock_setting_get',
            'fx_z63_pc_stock_batch_get',
        ):
            self.assertIn(sym, pc_s)

    def test_unique_route_tables_and_plugin_abi(self) -> None:
        bl_h = (MS / 'blacklevel_addrs.h').read_text(encoding='utf-8')
        bl_sites = re.findall(r'^#define\s+(Z63_BL_\w+_SITE)\s+BL_U64\((0x[0-9a-fA-F]+)\)', bl_h, re.M)
        self.assertEqual(len(bl_sites), 11)

        pc_h = (MS / 'raw_precapture_addrs.h').read_text(encoding='utf-8')
        pc_sites = re.findall(r'^#define\s+(Z63_PC_\w+_SITE)\s+PC_U64\((0x[0-9a-fA-F]+)\)', pc_h, re.M)
        self.assertEqual(len(pc_sites), 11)

        all_addrs = [int(addr, 16) for _, addr in bl_sites + pc_sites]
        self.assertEqual(len(all_addrs), len(set(all_addrs)), 'duplicate route site address')

        if BL_HOOKS.is_file():
            hooks = json.loads(BL_HOOKS.read_text(encoding='utf-8'))
            hook_addrs = sorted(int(r['site'], 0) for r in hooks['routes'])
            self.assertEqual(sorted(int(a, 16) for _, a in bl_sites), hook_addrs)

        if BL_SDK.is_file():
            sdk = BL_SDK.read_text(encoding='utf-8')
            port_h = (MS / 'port_abi/port_blacklevel.h').read_text(encoding='utf-8')
            for needle in ('"camera.sensor.black_level"', 'FX_Z63_BLACKLEVEL_STATUS = 0u',
                           'FX_Z63_BLACKLEVEL_SET = 1u', 'FX_Z63_BLACKLEVEL_CLEAR = 2u',
                           'FX_Z63_BLACKLEVEL_STILLS = 3u'):
                self.assertIn(needle.replace(' = ', '=').replace('=', ' = '), sdk.replace('    ', ''))
                self.assertIn(needle.split('=')[0].strip(), port_h)

        if PC_SDK.is_file():
            sdk = PC_SDK.read_text(encoding='utf-8')
            port_h = (MS / 'port_abi/port_raw_precapture.h').read_text(encoding='utf-8')
            for needle in ('"z63.raw.precapture"', 'FX_Z63_RAW_PRECAPTURE_STATUS',
                           'FX_Z63_RAW_PRECAPTURE_SNAPSHOT', 'FX_Z63_RAW_PRECAPTURE_CONFIGURE',
                           'sizeof(FxZ63RawPrecaptureInputs) == 32u',
                           'sizeof(FxZ63RawPrecapturePlan) == 72u',
                           'sizeof(FxZ63RawPrecaptureStatus) == 52u'):
                self.assertIn(needle, sdk)
                self.assertIn(needle, port_h)

    def test_aarch64_freestanding_compile(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-bl-pc-a64-') as tmp:
            for src in ('blacklevel.c', 'blacklevel_gates.S', 'raw_precapture.c', 'raw_precapture_ops.c', 'raw_precapture_gates.S'):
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
        with tempfile.TemporaryDirectory(prefix='ms-bl-pc-host-') as tmp:
            harness = Path(tmp) / 'harness.c'
            exe = Path(tmp) / 'harness.exe'
            harness.write_text(HARNESS, encoding='utf-8')
            cmd = [
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                *inc_flags,
                str(MS / 'blacklevel.c'),
                str(MS / 'raw_precapture.c'),
                str(MS / 'raw_precapture_ops.c'),
                str(ROOT / 'src/memory.c'),
                str(harness),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'host build failed:\n{res.stdout}{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
            self.assertEqual(run.returncode, 0, f'host run failed:\n{run.stdout}{run.stderr}')
            self.assertIn('PASS blacklevel + raw_precapture', run.stdout)


if __name__ == '__main__':
    unittest.main()
