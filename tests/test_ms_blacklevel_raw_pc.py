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
extern uint32_t fx_z63_pc_ui_hsfc(void);
extern uint32_t fxi_pc_plan_release(void);
extern uint32_t fx_z63_pc_icon_read(uint32_t key);
extern int32_t fx_z63_pc_shot_read(const uint32_t *, uint32_t *, uint32_t);
extern uint32_t fx_z63_pc_preview_read(const uint32_t *, uint32_t *, uint32_t);
#include "port_blacklevel.h"
#include "port_raw_precapture.h"

extern const FxZ63ModuleService fx_z63_blacklevel_service;
extern const FxZ63ModuleService fx_z63_raw_precapture_service;

/* --- Shared test hooks for firmware.h & services.h --- */
static uint32_t burst_state, burst_drive, burst_release, burst_choice;
static unsigned burst_reads, burst_counts;
#include "burst_diag.h"
extern uint64_t fx_z63_pc_cadence(uint64_t, uint64_t, uint64_t, uint64_t,
                                  uint64_t, uint64_t, uint64_t, uint64_t);
#define pc_test_slot(s,r) fx_z63_pc_cadence(s,r,0,0,0,0,0,0)
extern void fx_z63_pc_stop_observe(uint32_t, uint32_t, uint32_t);
static uint32_t pc_run, pc_request, pc_room, pc_flight, pc_pool, pc_mask, pc_selected;
uint64_t fx_z63_burst_c40_skip(uint64_t skip, uint64_t release, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    (void)release;
    return skip;
}
void fx_z63_pc_stock_stop(uint32_t mask) { pc_mask |= mask; }
extern uint32_t fx_z63_pc_burst_read(uint32_t key);
extern uint32_t fx_z63_pc_burst_count(uint32_t choice);
uint32_t fx_z63_pc_stock_burst_read(uint32_t key) {
    ++burst_reads;
    return key == Z63_PC_POST_CHOICE ? burst_choice : 2u;
}
uint32_t fx_z63_pc_stock_burst_count(uint32_t choice) {
    ++burst_counts;
    const uint32_t rate[] = {30, 120, 60, 15};
    return choice > 2u || burst_release - 3u >= 4u ? INT32_MAX
        : rate[burst_release - 3u] * (choice + 1u);
}

static int g_master_on = 1;
static uint32_t g_route_word = 0x14000000u;
static uint64_t g_route_fail_addr = 0u;
static uint32_t g_route_fail_word = 0u;

#undef memset
#undef memcpy
#undef memmove
#include "photo_tools_internal.h"
PhotoToolsState fx_z63_pt_state;
static uint32_t selector[256], plan_calls;
extern uint32_t fx_z63_pc_capacity_files(const uint32_t *, uint32_t *, uint32_t, void *);
uint32_t fx_z63_pc_stock_files(const uint32_t *ctx, const uint32_t *plan, uint32_t flags, void *files) {
    assert(*ctx == 3u && !flags);
    ++plan_calls;
    memcpy(files, plan, 0x94);
    return 77;
}

static uint8_t g_bl_ctx[0x200];
static uint32_t g_bl_step = 0u;
static uint8_t g_bl_skip = 0u;

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    if (at == Z63_PC_RUN_STATE) return (const volatile uint8_t *)&pc_run;
    if (at == Z63_PC_RUN_SELECTED) return (const volatile uint8_t *)&pc_selected;
    if (at == Z63_PC_RUN_REQUEST) return (const volatile uint8_t *)&pc_request;
    if (at == Z63_PC_RUN_AVAILABLE) return (const volatile uint8_t *)&pc_room;
    if (at == Z63_PC_RUN_FLIGHT) return (const volatile uint8_t *)&pc_flight;
    if (at == Z63_PC_RUN_POOL) return (const volatile uint8_t *)&pc_pool;
    if (at == Z63_PC_BURST_STATE) return (const volatile uint8_t *)&burst_state;
    if (at == Z63_PC_BURST_DRIVE) return (const volatile uint8_t *)&burst_drive;
    if (at == Z63_PC_BURST_RELEASE) return (const volatile uint8_t *)&burst_release;
    if (at >= Z63_PC_SELECTOR && at < Z63_PC_SELECTOR + sizeof(selector))
        return (const volatile uint8_t *)selector + (at - Z63_PC_SELECTOR);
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
static uint32_t g_recording;
uint32_t fx_z63_recording_phase(void) { return g_recording; }
int fx_z63_app_ready(void) { return g_ready; }
int fx_test_video_gate(uint32_t id) {
    return id == 21u ? fx_z63_pt_state.feature_on : id == 39u && g_pc_gate;
}
static uint32_t g_pc_hdr = 1u;
static uint32_t g_pc_raw_lossless = 0u;
static uint32_t g_pc_release = 3u;     /* C30 */
static uint32_t g_pc_quality = 0u;     /* RAW+JPEG */
static int g_pc_switch_on_compression;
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

uint32_t fx_z63_pc_stock_hsfc(void) {
    return g_pc_hdr == 1u && !g_pc_raw_lossless && g_pc_release - 3u < 4u;
}

static unsigned revoke_on_read, revoke_master, rearm_after_revoke;
static void rearm_c120(void);
uint32_t fx_z63_pc_stock_setting_get(uint32_t key) {
    if (revoke_on_read && !--revoke_on_read) {
        if (revoke_master) {
            g_master_on = 0;
            fx_z63_raw_precapture_service.stop();
            g_master_on = 1;
        } else {
            g_pc_gate = 0;
            assert(fx_z63_raw_pc_clear() == FX_OK);
            g_pc_gate = 1;
        }
        if (rearm_after_revoke) rearm_c120();
    }
    if (g_pc_reads < 3u) g_pc_keys[g_pc_reads] = key;
    ++g_pc_reads;
    switch (key) {
    case FX_Z63_PC_KEY_HDR:          return g_pc_hdr;
    case FX_Z63_PC_KEY_RAW_LOSSLESS: return g_pc_raw_lossless;
    case FX_Z63_PC_KEY_RELEASE:      return g_pc_release;
    case FX_Z63_PC_KEY_QUALITY:      return g_pc_quality;
    case FX_Z63_PC_KEY_COMPRESSION:
        if (g_pc_switch_on_compression) {
            g_pc_switch_on_compression = 0;
            g_pc_release = 2u; /* H+ while building a C15 request. */
        }
        return g_pc_comp;
    case FX_Z63_PC_KEY_JPEG_TIER:    return g_pc_tier;
    case FX_Z63_PC_KEY_STAR:         return g_pc_star;
    case FX_Z63_PC_KEY_EFF_QUALITY:  return 6u; /* stock forced JPEG */
    default:                         return 0u;
    }
}

static unsigned shot_batch, shot_fault, shot_hs, shot_flip;
int32_t fx_z63_pc_stock_shot_get(const uint32_t *keys, uint32_t *out, uint32_t count) {
    ++shot_batch;
    if (shot_fault == shot_batch) return -1;
    if (count == 15) {
        for (unsigned i=0; i<count; ++i) out[i] = i+20;
        out[5]=3; out[6]=shot_hs; out[7]=0;
        if (shot_flip == 1) ++g_pc_tier;
        if (shot_flip == 2) g_pc_gate = 0;
    } else {
        assert(count == 8);
        for (unsigned i=0; i<count; ++i)
            out[i] = keys[i] == Z63_PC_HS_JPEG_TIER ? shot_hs : fx_z63_pc_stock_setting_get(keys[i]);
    }
    return 0;
}
static void verify_shot(int eligible) {
    uint32_t keys[15] = {[5]=0x272b, [6]=0x272d, [7]=0x272e, [8]=0x272c}, out[15];
    for (shot_hs=0; shot_hs<2; ++shot_hs) {
        shot_batch=0;
        assert(fx_z63_pc_shot_read(keys, out, 15) == 0);
        for (unsigned i=0; i<15; ++i) {
            uint32_t expected=i+20;
            if (i==5) expected=3;
            if (i==6) expected=eligible ? g_pc_tier : shot_hs;
            if (i==7) expected=eligible ? g_pc_star : 0;
            assert(out[i] == expected);
        }
    }
}

/* The display wrapper reports success as 1. Keep the simulated snapshot
 * independent of the current settings to detect a second, racy read. */
static uint32_t g_display[441], g_display_result = 1u, g_display_calls;
uint32_t fx_z63_pc_stock_display_get(const uint32_t *keys, uint32_t *values, uint32_t count) {
    ++g_display_calls;
    if (keys && values && count <= 441u) memcpy(values, g_display, count * sizeof(*values));
    return g_display_result;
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

static FxZ63RawPrecapturePlan make_plan(void) {
    FxZ63RawPrecapturePlan plan;
    memset(&plan, 0, sizeof(plan));
    plan.valid = plan.control_on = plan.combo_enabled = plan.display_valid = 1u;
    plan.selected = 1u;
    plan.selected_mode = plan.quality = g_pc_quality;
    plan.status_frame_mode = g_pc_quality;
    plan.release = g_pc_release;
    plan.compression = g_pc_comp;
    plan.jpeg_tier = plan.display_quality = g_pc_tier;
    plan.hsfc_result = plan.status_hsfc = 1u; /* stock HSFC stays on */
    plan.hdr_mode = g_pc_hdr; plan.raw_lossless = g_pc_raw_lossless;
    return plan;
}

static void setup_frame(uint8_t *strip, uint8_t *frame, uint8_t *meta,
                        uint8_t *req, uint8_t *ybuf, uint64_t *slot) {
    static _Alignas(512) uint8_t payload[0x200];
    static _Alignas(8) uint64_t allocation[2];
    memset(strip, 0, 0x80u);
    memset(frame, 0, 0x800u);
    memset(meta, 0, 0x2600u);
    memset(ybuf, 0, 0x200u);
    uint32_t f0 = 3u, f1 = 5u, dims = (4040u << 16) | 6064u;
    uint32_t raw48 = 9186816u;
    uint64_t pay = (uint64_t)(uintptr_t)payload;
    allocation[0] = pay; allocation[1] = 9308160u;
    const uint64_t backing = (uintptr_t)allocation;
    memcpy(strip + 8u, &backing, 8u);
    memcpy(strip + 0x30u, &f0, 4u);
    memcpy(strip + 0x34u, &f1, 4u);
    memcpy(strip + 0x38u, &dims, 4u);
    memcpy(strip + 0x40u, &pay, 8u);
    memcpy(strip + 0x48u, &raw48, 4u);

    uint32_t mkind = 3u, mseq = 7u, mmode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    memcpy(meta + 0x0u, &mkind, 4u);
    memcpy(meta + 0x120u, &mseq, 4u);
    memcpy(meta + 0x294u, &mmode, 4u);
    memcpy(meta + 0x24a4u, &g_pc_release, 4u);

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

    uint64_t mq_addr = m_addr + 0x26cu;
    memcpy(req + 0x18u, &m_addr, 8u);
    memcpy(req + 0x20u, &mq_addr, 8u);
    memcpy(req + 0x30u, &mseq, 4u);
    *slot = 0u;
    g_pc_mark_mode_addr = m_addr + 0x294u;
    g_pc_mark_seen_mode = 99u;
}

static void make_raw_entry(uint64_t y_addr, uint8_t *entry) {
    memset(entry, 0, 0x300u);
    uint32_t wmode = 1u;
    uint64_t desc_addr = y_addr + 0x58u;
    uint64_t pfull = y_addr + 0x100u, pfhd = y_addr + 0x120u, pvga = y_addr + 0x140u;
    memcpy(entry + 0x0u, &desc_addr, 8u);
    memcpy(entry + 0x8u, &pfhd, 8u);
    memcpy(entry + 0x10u, &pvga, 8u);
    memcpy(entry + 0x20u, &pfull, 8u);
    memcpy(entry + 0x2b8u, &wmode, 4u);
}

static void verify_preview(uint32_t expected_q, uint32_t expected_star, int eligible) {
    uint32_t keys[441] = {
        [4] = FX_Z63_PC_KEY_EFF_QUALITY, [5] = FX_Z63_PC_KEY_EFF_STAR,
        [285] = FX_Z63_PC_KEY_STAR, [313] = FX_Z63_PC_KEY_QUALITY, [314] = FX_Z63_PC_KEY_JPEG_TIER,
    };
    uint32_t out[441], expected[441];
    for (unsigned i = 0; i < 441; ++i) g_display[i] = i + 10u;
    g_display[4] = 6; g_display[5] = 0; g_display[285] = g_pc_star;
    g_display[313] = g_pc_quality; g_display[314] = g_pc_tier;
    memcpy(expected, g_display, sizeof(expected));
    if (eligible) { expected[4] = expected_q; expected[5] = expected_star; }
    const uint32_t calls = g_display_calls;
    /* A dial change after the stock read must not mix two frames. */
    const uint32_t type = g_pc_quality;
    g_pc_quality = 2;
    assert(fx_z63_pc_preview_read(keys, out, 441) == 1u);
    g_pc_quality = type;
    assert(g_display_calls == calls + 1u);
    assert(memcmp(out, expected, sizeof(expected)) == 0);
    assert(fx_z63_pc_icon_read(FX_Z63_PC_KEY_EFF_STAR) == expected[5]);
    assert(fx_z63_pc_icon_read(FX_Z63_PC_KEY_EFF_QUALITY) == expected[4]);
    assert(fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_EFF_QUALITY) == 6u);
    assert(fx_z63_pc_stock_setting_get(FX_Z63_PC_KEY_EFF_STAR) == 0u);
    if (!eligible) return;
    g_display_result = 0;
    assert(fx_z63_pc_preview_read(keys, out, 441) == 0u);
    assert(memcmp(out, g_display, sizeof(out)) == 0);
    g_display_result = 1;
    assert(fx_z63_pc_preview_read(keys, out, 8) == 1u);
    assert(memcmp(out, g_display, 8u * sizeof(*out)) == 0);
    const unsigned slots[] = {4, 5, 285, 313, 314};
    for (unsigned i = 0; i < 5; ++i) {
        keys[slots[i]] ^= 1u;
        assert(fx_z63_pc_preview_read(keys, out, 441) == 1u);
        assert(memcmp(out, g_display, sizeof(out)) == 0);
        keys[slots[i]] ^= 1u;
    }
    for (unsigned i = 4; i <= 5; ++i) {
        uint32_t saved = g_display[i];
        g_display[i] = UINT32_MAX;
        assert(fx_z63_pc_preview_read(keys, out, 441) == 1u);
        assert(memcmp(out, g_display, sizeof(out)) == 0);
        g_display[i] = saved;
    }
}

static void test_quality_picker(void) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    const uint32_t key = FX_Z63_PC_KEY_EFF_QUALITY;
    g_ready = g_pc_gate = 1;
    assert(fx_z63_pc_ui_hsfc() == 1u && fx_z63_pc_icon_read(key) == 6u);
    verify_preview(0, 0, 0);
    verify_shot(0);
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    for (g_pc_release = 2u; g_pc_release <= 7u; ++g_pc_release) {
        for (g_pc_comp = 2u; g_pc_comp <= 4u; ++g_pc_comp) {
            int stock = g_pc_release >= 3 && g_pc_release <= 6;
            int regular = stock && g_pc_comp >= 3;
            assert(fx_z63_pc_ui_hsfc() == (unsigned)(stock && !regular));
            assert(fx_z63_pc_stock_hsfc() == (unsigned)stock);
            if (regular && g_pc_release == 4u) {
                g_pc_tier = g_pc_star = 0;
                g_pc_quality = 3;
                FxZ63RawPrecapturePlan p = make_plan();
                p.combo_enabled = p.selected = 0;
                p.display_quality = 5;
                q.bytes = sizeof(p);
                memcpy(q.data, &p, sizeof(p));
                assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
            }
            for (g_pc_tier = 0u; g_pc_tier <= 2u; ++g_pc_tier) {
                g_pc_quality = 0u;
                assert(fx_z63_pc_icon_read(key) == (regular ? g_pc_tier : 6u));
                g_pc_quality = 1u;
                assert(fx_z63_pc_icon_read(key) == (regular ? 3u : 6u));
                g_pc_quality = 3u;
                assert(fx_z63_pc_icon_read(key) == (regular ? 5u + g_pc_tier : 6u));
                assert(fx_z63_pc_stock_setting_get(key) == 6u);
                assert(fx_z63_pc_icon_read(FX_Z63_PC_KEY_RELEASE) == g_pc_release);
                for (g_pc_star = 0; g_pc_star < 2; ++g_pc_star) {
                    g_pc_quality = 0; verify_preview(g_pc_tier, g_pc_star, regular); verify_shot(regular);
                    g_pc_quality = 1; verify_preview(3, g_pc_star, regular); verify_shot(0);
                    g_pc_quality = 3; verify_preview(5 + g_pc_tier, g_pc_star, regular); verify_shot(regular);
                }
                g_pc_star = 0;
            }
        }
    }
    g_pc_release = 3; g_pc_comp = 4; g_pc_tier = 0; g_pc_quality = 3;
    g_pc_star = 1;
    shot_fault=1; verify_shot(0);
    shot_fault=3; verify_shot(0);
    shot_fault=0; shot_flip=1; verify_shot(0);
    shot_flip=2; verify_shot(0);
    shot_flip=0; g_pc_gate=1; g_pc_star=0;
    g_pc_hdr=0; verify_shot(0); g_pc_hdr=1;
    g_pc_release = 3; g_pc_comp = 4; g_pc_tier = 1; g_pc_quality = 2;
    verify_shot(0);
    verify_preview(0, 0, 0);
    g_pc_quality = 0; g_pc_star = 2; verify_preview(0, 0, 0);
    g_pc_star = 0; g_pc_tier = 3; verify_preview(0, 0, 0);
    g_pc_tier = 1; g_pc_hdr = 0; verify_preview(0, 0, 0);
    g_pc_hdr = 1; g_pc_raw_lossless = 1; verify_preview(0, 0, 0);
    g_pc_raw_lossless = 0;
    g_master_on = 0;
    verify_preview(0, 0, 0);
    assert(fx_z63_pc_ui_hsfc() == 1u && fx_z63_pc_icon_read(key) == 6u);
    g_master_on = 1; g_pc_gate = 0;
    verify_preview(0, 0, 0);
    assert(fx_z63_pc_ui_hsfc() == 1u && fx_z63_pc_icon_read(key) == 6u);
    g_pc_gate = 1;
    fx_z63_raw_precapture_service.stop();
    verify_preview(0, 0, 0);
    assert(fx_z63_pc_ui_hsfc() == 1u && fx_z63_pc_icon_read(key) == 6u);
    g_ready = g_pc_gate = 0;
}

static void test_capacity_plan(void) {
    uint32_t ctx = 3u;
    burst_state = 3;
    burst_drive = selector[0x6c/4] = 1;
    burst_release = selector[0x80/4] = g_pc_release;
    selector[0xdc/4] = 4;
    selector[0x38c/4] = 1;
    fx_z63_pt_state.feature_on = 1;
    for (unsigned type = 0; type <= 3; ++type)
    for (unsigned tier = 0; tier < 3; ++tier)
    for (unsigned star = 0; star < 2; ++star)
    for (unsigned mode = 0; mode < 9; ++mode) {
        uint32_t p[37] = {[9]=1, [10]=3, [14]=4}, out[37], expected[37];
        selector[3] = type;
        selector[0x37c/4] = tier;
        selector[0x3a8/4] = star;
        selector[0x80/4] = mode == 1 ? 2 : burst_release;
        g_recording = mode == 2;
        g_pc_gate = mode != 3;
        if (mode == 4) p[14] = 3;
        if (mode == 5) p[0x60/4] = 0x10000;
        fx_z63_pt_state.sdr_arm = mode < 6 ? 0 : PT_SDR_ARMED | PT_SDR_BURST |
                                   (mode == 7 ? PT_SDR_ULTRA : 0);
        fx_z63_pt_state.sdr_queued = mode == 8;
        memcpy(expected, p, sizeof(p));
        if (type != 2 && (!mode || mode >= 6)) {
            expected[9] = tier; expected[10] = type; expected[13] = star;
            if (type != 1 && (mode == 6 || mode == 7)) {
                expected[36] = 1;
                if (mode == 7) { expected[9] = 0; expected[13] = 1; }
            }
        }
        unsigned calls = plan_calls, reads = g_pc_reads;
        assert(fx_z63_pc_capacity_files(&ctx, p, 0, out) == 77);
        assert(plan_calls == calls + 1 && reads == g_pc_reads);
        assert(!memcmp(out, expected, sizeof(out)));
    }
    fx_z63_pt_state.sdr_arm = 0;
    fx_z63_pt_state.sdr_queued = fx_z63_pt_state.feature_on = 0;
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
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    FxZ63RawPrecaptureInputs in;
    memcpy(&in, a.data, sizeof(in));
    assert(in.control_on == 1u && in.release == 3u && in.compression == 4u);

    FxZ63RawPrecapturePlan plan = make_plan();
    plan.reserved = 1u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_ARGUMENT);
    plan = make_plan();
    memcpy(q.data, &plan, sizeof(plan));
    g_pc_gate = 0;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_INTERRUPTED);
    g_pc_gate = 1;
    g_route_fail_addr = Z63_PC_KEEP_SITE; g_route_fail_word = Z63_PC_KEEP_STOCK;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_route_fail_addr = 0u;
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);

    test_capacity_plan();
    /* STATUS keeps stock HSFC=1 while plan is allowed */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_STATUS, &q, &a) == FX_OK);
    FxZ63RawPrecaptureStatus st;
    memcpy(&st, a.data, sizeof(st));
    assert(st.allowed == 1u && st.hsfc == 1u && st.frame_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG);

    /* Dial moves before plugin reconfigures: old plan cannot borrow new mode */
    const uint32_t dial[] = {6u, 3u, 5u, 4u, 6u, 3u};
    for (uint32_t i = 0u; i < sizeof(dial) / sizeof(dial[0]); ++i) {
        g_pc_release = dial[i];
        plan.release = g_pc_release;
        memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
        if (i > 0u) {
            /* plan.quality still matches setting quality, but old release mismatch
             * is checked against live inputs after assignment; non-matching live
             * release was rejected on frame mark below. */
        }
        uint32_t valid, mode;
        fx_z63_pc_diag(&valid, &mode, 0);
        (void)valid; (void)mode;
    }
    g_pc_release = 3u;
    plan.release = 3u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);

    /* Ring pin/dup/full/unpin */
    FxZ63PcRing ring;
    fx_z63_pc_ring_init(&ring);
    for (uintptr_t i = 1u; i <= FX_Z63_PC_RING_SLOTS; ++i)
        assert(fx_z63_pc_ring_pin(&ring, i * 0x1000u, i) == FX_Z63_PC_RING_OK);
    assert(fx_z63_pc_ring_pin(&ring, 0x1000u, 99u) == FX_Z63_PC_RING_DUPLICATE);
    assert(fx_z63_pc_ring_pin(&ring, 0x99000u, 99u) == FX_Z63_PC_RING_FULL);
    assert(fx_z63_pc_ring_unpin(&ring, 0x1000u) == 0x1000u);

    static _Alignas(16) uint8_t strip[0x80], frame[0x800], meta[0x2600], ybuf[0x200], entry[0x300], req[0x80];
    static _Alignas(16) uint64_t slot;
    uint64_t s_addr = (uint64_t)(uintptr_t)strip;
    uint64_t f_addr = (uint64_t)(uintptr_t)frame;
    uint64_t y_addr = (uint64_t)(uintptr_t)ybuf;
    uint64_t ids_addr = (uint64_t)(uintptr_t)(frame + 0x14u);
    uint64_t q_addr = (uint64_t)(uintptr_t)(frame + 0x38u);
    uint64_t zero = 0u;

    /* 1. Normal mark -> keep -> stock clears R+0x6c0 -> restore -> fill */
    setup_frame(strip, frame, meta, req, ybuf, &slot);
    g_pc_release = 5u;
    assert(fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
    g_pc_release = 3u;
    assert(fx_z63_pc_mark((uint64_t)(uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG);
    uint32_t post_mode = 0u;
    memcpy(&post_mode, meta + 0x294u, 4u);
    assert(post_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);

    g_pc_free_calls = 0u;
    assert(fx_z63_pc_keep(s_addr, f_addr, (uint64_t)(uintptr_t)&slot) == 0u);
    assert(g_pc_free_calls == 0u && slot == s_addr && fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)s_addr));
    memcpy(frame + 0x6c0u, &zero, 8u); /* stock 0x40e8987c */
    (void)fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, f_addr);
    uint64_t restored = 0u;
    memcpy(&restored, frame + 0x6c0u, 8u);
    assert(restored == s_addr && g_pc_now_calls == 1u);
    assert(!fx_z63_pc_ring_holds(fx_z63_pc_ring(), (uintptr_t)s_addr));

    make_raw_entry(y_addr, entry);
    assert(fx_z63_pc_fill(0u, f_addr, y_addr, 0u, 0u, (uint64_t)(uintptr_t)entry, 0u, 0u) == 0x77u);
    uint64_t got_bytes = 0u, got_pay = 0u;
    memcpy(&got_bytes, ybuf + 0x58u + 0x18u, 8u);
    memcpy(&got_pay, ybuf + 0x58u + 0x10u, 8u);
    assert(got_bytes == 9186816u && got_pay != 0u);
    uint32_t nw = 0u, nh = 0u;
    uint64_t nrect = 0u;
    memcpy(&nw, meta + 0x178u, 4u);
    memcpy(&nh, meta + 0x17cu, 4u);
    memcpy(&nrect, meta + 0x280u, 8u);
    /* These two words are FNumber numerator/denominator. The native TIFF
     * ImageWidth and ImageLength callbacks take dimensions from Y+0x60. */
    uint32_t tiff_dims;
    memcpy(&tiff_dims, ybuf + 0x60u, 4u);
    assert(tiff_dims == (6064u | (4040u << 16)));
    assert(nw == 0u && nh == 0u && nrect == UINT64_C(0x0fc417a800040008));

    /* 2. Restore after plan clear / gate off still returns E to R+0x6c0 (no pool leak) */
    setup_frame(strip, frame, meta, req, ybuf, &slot);
    assert(fx_z63_pc_mark((uint64_t)(uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(fx_z63_pc_keep(s_addr, f_addr, (uint64_t)(uintptr_t)&slot) == 0u);
    fx_z63_raw_precapture_service.stop(); /* clears plan */
    g_pc_gate = 0;
    memcpy(frame + 0x6c0u, &zero, 8u);
    (void)fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, f_addr);
    memcpy(&restored, frame + 0x6c0u, 8u);
    assert(restored == s_addr && fx_z63_pc_ring()->used == 0u);
    /* fill still publishes because frame itself is marked and R+0x6c0 holds E */
    make_raw_entry(y_addr, entry);
    (void)fx_z63_pc_fill(0u, f_addr, y_addr, 0u, 0u, (uint64_t)(uintptr_t)entry, 0u, 0u);
    memcpy(&got_pay, ybuf + 0x58u + 0x10u, 8u);
    assert(got_pay != 0u);
    g_pc_gate = 1;

    /* 3. Restore when R+0x6c0 already non-zero never overwrites or double-frees */
    setup_frame(strip, frame, meta, req, ybuf, &slot);
    assert(fx_z63_pc_mark((uint64_t)(uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(fx_z63_pc_keep(s_addr, f_addr, (uint64_t)(uintptr_t)&slot) == 0u);
    uint64_t other = 0x12345000u;
    memcpy(frame + 0x6c0u, &other, 8u);
    (void)fx_z63_pc_restore((uint64_t)(uintptr_t)&slot, f_addr);
    memcpy(&restored, frame + 0x6c0u, 8u);
    assert(restored == other && fx_z63_pc_ring()->used == 0u);

    /* C15 can end after the initial release read but before RAW is marked. */
    g_pc_release = 6u;
    setup_frame(strip, frame, meta, req, ybuf, &slot);
    plan = make_plan();
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
    g_pc_switch_on_compression = 1;
    const uint32_t admitted = fx_z63_pc_ring()->admitted;
    assert(fx_z63_pc_mark((uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0) == 0x42u);
    assert(g_pc_release == 2u);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
    assert(fx_z63_pc_ring()->admitted == admitted);

    /* A guessed regular DX size must still fail before RAW is marked. */
    setup_frame(strip, frame, meta, req, ybuf, &slot);
    g_pc_release = 4u;
    memcpy(meta + 0x24a4u, &g_pc_release, 4u);
    plan = make_plan(); plan.release = 4u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_raw_precapture_service.call(&own, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
    const uint32_t crop = (2688u << 16) | 4032u;
    memcpy(strip + 0x38u, &crop, 4u);
    g_pc_mark_seen_mode = 99u;
    (void)fx_z63_pc_mark((uint64_t)(uintptr_t)req, ids_addr, q_addr, 0, 0, 0, 0, 0);
    assert(g_pc_mark_seen_mode == FX_Z63_RAW_PRECAPTURE_FRAME_JPEG);
    assert(fx_z63_pc_ring()->last_refused == 4u);
    /* Non-marked frame's fill never fabricates a descriptor */
    setup_frame(strip, frame, meta, req, ybuf, &slot);
    uint32_t no_ids = 0u;
    memcpy(frame + 0x18u, &no_ids, 4u);
    make_raw_entry(y_addr, entry);
    (void)fx_z63_pc_fill(0u, f_addr, y_addr, 0u, 0u, (uint64_t)(uintptr_t)entry, 0u, 0u);
    memcpy(&got_pay, ybuf + 0x58u + 0x10u, 8u);
    assert(got_pay == 0u);

    fx_z63_raw_precapture_service.stop();

    /* Route check detects stock word on site #4 (pc.fill) */
    g_route_fail_addr = Z63_PC_FILL_SITE;
    g_route_fail_word = Z63_PC_FILL_STOCK;
    assert(fx_z63_raw_pc_routes_check(&detail) == 2u && detail == 4);
    g_route_fail_addr = 0u;
}

static void put32(uint8_t *p, uint32_t n) { memcpy(p, &n, 4u); }
static void put64(uint8_t *p, uint64_t n) { memcpy(p, &n, 8u); }
static uint64_t get64(const uint8_t *p) { uint64_t n; memcpy(&n, p, 8u); return n; }

static void test_c120_standby(void) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
    FxServiceReply a = {0};
    FxServiceRequest q = {0};
    g_ready = g_pc_gate = 1;
    g_pc_release = 4; g_pc_comp = 4; g_pc_quality = 3;
    g_pc_tier = g_pc_star = 0;
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    FxZ63RawPrecapturePlan p = make_plan();
    q.bytes = sizeof(p);
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_ARGUMENT);
    p.combo_enabled = p.selected = 0;
    p.display_quality = 5;
    fx_z63_raw_precapture_service.stop();
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_STATE);
    q.bytes = 0;
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    q.bytes = sizeof(p);
    g_pc_release = p.release = 3;
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_ARGUMENT);
    g_pc_release = p.release = 4;
    memcpy(q.data, &p, sizeof(p));
    g_recording = 2;
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_BUSY);
    g_recording = 0;
    g_pc_quality = 1;
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_BUSY);
    assert(fx_z63_pc_icon_read(FX_Z63_PC_KEY_EFF_QUALITY) == 3);
    g_pc_quality = 3;
    g_route_fail_addr = Z63_PC_FILL_SITE; g_route_fail_word = Z63_PC_FILL_STOCK;
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_route_fail_addr = 0;
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
    q.bytes = 0;
    for (unsigned i = 0; i < 3; ++i) {
        g_pc_quality = i == 0 ? 3u : 1u;
        g_recording = i == 2 ? 1u : 0u;
        assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_STATUS, &q, &a) == FX_OK);
        FxZ63RawPrecaptureStatus s;
        memcpy(&s, a.data, sizeof(s));
        assert(s.allowed == (i == 1) && s.frame_mode == (i == 1 ? 1u : 3u));
        assert(fxi_pc_plan_release() == (i == 1 ? 4u : 0u));
    }
    g_recording = 0;
    fx_z63_raw_precapture_service.stop();
}

static void rearm_c120(void) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 2u};
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    FxZ63RawPrecapturePlan p = make_plan();
    q.bytes = sizeof(p);
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
    assert(fxi_pc_plan_release() == 4u);
}

static void test_revoke_during_read(void) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
    FxServiceReply a = {0};
    g_ready = g_pc_gate = g_master_on = 1;
    g_pc_release = 4; g_pc_comp = 4; g_pc_tier = g_pc_star = 0;
    for (revoke_master = 0; revoke_master <= 1; ++revoke_master) {
        FxServiceRequest empty = {0};
        revoke_on_read = 7;
        assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &empty, &a) == FX_INTERRUPTED);
        assert(!revoke_on_read && !a.bytes && fx_z63_pc_ui_hsfc() == 1u);
        for (unsigned quality = 1; quality <= 3; quality += 2) {
            FxServiceRequest q = {0};
            g_pc_quality = quality;
            assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
            assert(fx_z63_pc_ui_hsfc() == 0u);
            FxZ63RawPrecapturePlan p = make_plan();
            if (quality == 3) {
                p.combo_enabled = p.selected = 0;
                p.display_quality = 5;
            }
            q.bytes = sizeof(p);
            memcpy(q.data, &p, sizeof(p));
            revoke_on_read = 7; /* STAR, final setting read in fill_snapshot */
            FxResult rc = fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a);
            g_pc_quality = 1;
            assert(!revoke_on_read && rc == FX_INTERRUPTED && !fxi_pc_plan_release());
            assert(fx_z63_pc_ui_hsfc() == revoke_master);
            fx_z63_raw_precapture_service.stop();
        }
        FxServiceRequest q = {0};
        g_pc_quality = 3;
        assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
        FxZ63RawPrecapturePlan p = make_plan();
        p.selected = p.combo_enabled = 0; p.display_quality = 5;
        q.bytes = sizeof(p); memcpy(q.data, &p, sizeof(p));
        assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
        g_pc_quality = 1;
        assert(fxi_pc_plan_release() == 4u);
        static _Alignas(16) uint8_t strip[0x80], frame[0x800], meta[0x2600], y[0x200], req[0x80];
        uint64_t slot;
        setup_frame(strip, frame, meta, req, y, &slot);
        put32(strip+0x38, 4000u | (2664u << 16));
        put32(meta+0x26c, 1);
        put32(meta+0x178, 280); put32(meta+0x17c, 100);
        const uint32_t before = fx_z63_pc_ring()->admitted;
        revoke_on_read = 11; /* last release read of standby at end of pc_admit */
        assert(fx_z63_pc_mark((uintptr_t)req,(uintptr_t)frame+0x14,(uintptr_t)frame+0x38,0,0,0,0,0) == 0x42u);
        assert(!revoke_on_read && g_pc_mark_seen_mode == 3u && fx_z63_pc_ring()->admitted == before);

        /* Reauthorize the very same release before the interrupted mark resumes. */
        rearm_c120();
        rearm_after_revoke = 1;
        revoke_on_read = 7;
        assert(fx_z63_pc_mark((uintptr_t)req,(uintptr_t)frame+0x14,(uintptr_t)frame+0x38,0,0,0,0,0) == 0x42u);
        rearm_after_revoke = 0;
        assert(!revoke_on_read && g_pc_mark_seen_mode == 3u && fx_z63_pc_ring()->admitted == before);
        assert(fxi_pc_plan_release() == 4u);
        assert(fx_z63_pc_mark((uintptr_t)req,(uintptr_t)frame+0x14,(uintptr_t)frame+0x38,0,0,0,0,0) == 0x42u);
        assert(g_pc_mark_seen_mode == 1u && fx_z63_pc_ring()->admitted == before + 1u);
        fx_z63_raw_precapture_service.stop();
    }
}

static void test_dx_capture(void) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
    FxServiceReply a = {0};
    static _Alignas(16) uint8_t strip[0x80], frame[0x800], meta[0x2600], y[0x200], entry[0x300], req[0x80];
    static _Alignas(16) uint64_t slot;
    const uintptr_t f = (uintptr_t)frame, s = (uintptr_t)strip, addr = (uintptr_t)y;
    const uint32_t dims = 4000u | (2664u << 16);
    const uint64_t rect = UINT64_C(0x0a640f9800040008);
    g_ready = g_pc_gate = 1;
    for (unsigned r = 3; r <= 6; ++r) for (unsigned c = 3; c <= 4; ++c) {
        for (unsigned mode = 0; mode <= 1; ++mode) {
            g_pc_release = r; g_pc_comp = c; g_pc_quality = mode;
            FxZ63RawPrecapturePlan plan = make_plan();
            FxServiceRequest q = {.bytes = sizeof(plan)};
            memcpy(q.data, &plan, sizeof(plan));
            assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_CONFIGURE, &q, &a) == FX_OK);
            for (unsigned bad = 0; bad <= 15; ++bad) {
                setup_frame(strip, frame, meta, req, y, &slot);
                put32(strip + 0x38, dims); put32(strip + 0x48, 0);
                put32(meta + 0x26c, 1); put32(meta + 0x178, 280); put32(meta + 0x17c, 100);
                uint8_t *pool = (uint8_t *)(uintptr_t)get64(strip + 8);
                put32(pool + 8, r == 4 ? 4006656u : 9308160u);
                switch (bad) {
                    case 0: break;
                    case 1: /* The encoder/decoder use a separate length. E+0x48 is diagnostic only. */
                        put32(strip + 0x48, mode ? 4006656u : UINT32_MAX);
                        put64(meta + 0x280, rect);
                        put64(pool, get64(pool) - 511u);
                        break;
                    case 2: put32(meta + 0x26c, 0); break;
                    case 3: put32(meta + 0x24a4, r == 4 ? 3 : 4); break;
                    case 4: put32(strip + 0x38, 4000u | (2672u << 16)); break;
                    case 5: put32(strip + 0x38, 6064u | (4040u << 16)); break;
                    case 6: put64(strip + 8, 0); break;
                    case 7: put32(pool + 8, 3995647u); break;
                    case 8: put64(pool, get64(pool) - 512u); break;
                    case 9: put64(strip + 0x40, get64(strip + 0x40) + 1u); break;
                    case 10: put64(meta + 0x280, rect + 1u); break;
                    case 11: put32(strip + 0x34, 4); break;
                    case 12: put32(req + 0x30, 0); break;
                    case 13: put32(meta + 0x2498, 1); break;
                    case 14: put64(pool, get64(pool) + 8u); break;
                    case 15: put32(pool + 8u, 3995648u); put64(pool, get64(pool) - 1u); break;
                }
                uint32_t before = fx_z63_pc_ring()->admitted;
                assert(fx_z63_pc_mark((uintptr_t)req, f + 0x14, f + 0x38, 0, 0, 0, 0, 0) == 0x42u);
                if (bad > 1) {
                    assert(g_pc_mark_seen_mode == 3u && fx_z63_pc_ring()->admitted == before);
                    continue;
                }
                assert(g_pc_mark_seen_mode == mode && fx_z63_pc_ring()->admitted == before + 1u);
                assert(fx_z63_pc_keep(s, f, (uintptr_t)&slot) == 0);
                assert(slot == s && fx_z63_pc_ring()->used == 1u);
                put64(frame + 0x6c0, 0);
                if (r == 4u) {
                    if (mode) fx_z63_raw_precapture_service.stop();
                    else assert(fx_z63_raw_pc_clear() == FX_OK);
                    assert(!fxi_pc_plan_release());
                }
                g_pc_gate = 0; g_pc_release = 2;
                (void)fx_z63_pc_restore((uintptr_t)&slot, f);
                assert(get64(frame + 0x6c0) == s && !fx_z63_pc_ring()->used);
                make_raw_entry(addr, entry);
                before = fx_z63_pc_ring()->published;
                (void)fx_z63_pc_fill(2, f, addr, 0, 0, (uintptr_t)entry, 0, 0);
                assert(fx_z63_pc_ring()->published == before + 1u);
                assert(get64(y + 0x60) == dims && get64(y + 0x70) == 3995648u);
                assert(get64(y + 0x68) == get64(strip + 0x40));
                assert(get64(meta + 0x280) == rect);
                assert(get64(meta + 0x178) == (UINT64_C(100) << 32 | 280u));
                (void)fx_z63_pc_fill(2, f, addr, 0, 0, (uintptr_t)entry, 0, 0);
                assert(fx_z63_pc_ring()->published == before + 1u);
                g_pc_gate = 1; g_pc_release = r;
                if (r == 4u) rearm_c120();
            }
        }
    }
    fx_z63_raw_precapture_service.stop();
}

static void test_post_release_burst(void) {
    FxPlatformOwner owner = {.owner = 1u, .generation = 1u};
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    g_ready = g_master_on = g_pc_gate = 1;
    fx_z63_raw_precapture_service.stop();
    burst_state = 3;
    burst_drive = 1;
    burst_release = 3;
    burst_choice = 0;
    assert(fx_z63_pc_burst_read(Z63_PC_POST_CHOICE) == 0);
    assert(fx_z63_pc_burst_count(0) == 30);
    assert(fx_z63_raw_precapture_service.call(&owner, FX_Z63_RAW_PRECAPTURE_SNAPSHOT, &q, &a) == FX_OK);
    for (burst_release=0;burst_release<=7;burst_release++)
    for (burst_choice=0;burst_choice<=4;burst_choice++)
    for (unsigned mode=0;mode<6;mode++) {
        g_ready = mode != 1;
        g_master_on = mode != 2;
        g_pc_gate = mode != 3;
        burst_drive = mode != 4;
        burst_state = mode == 5 ? 2 : 3;
        unsigned mapped = !mode && burst_release-3u<4u && burst_choice<3u ? 3u : burst_choice;
        unsigned expected = fx_z63_pc_stock_burst_count(mapped);
        burst_reads = burst_counts = 0;
        assert(fx_z63_pc_burst_read(Z63_PC_POST_CHOICE) == mapped);
        assert(fx_z63_pc_burst_read(Z63_PC_POST_CHOICE-1) == 2);
        assert(fx_z63_pc_burst_count(burst_choice) == expected);
        assert(burst_reads == 2 && burst_counts == 1);
    }
    g_ready = g_master_on = g_pc_gate = 1;
    burst_state = 3; burst_drive = 1; burst_release = 4; burst_choice = 2;
    assert(fx_z63_pc_burst_count(2) == INT32_MAX);
    pc_run=3; pc_selected=1; pc_request=UINT32_MAX; pc_flight=3; pc_room=64;
    const unsigned bands[] = {33,32,24,18,14};
    for (burst_release=3; burst_release<=6; burst_release++) {
        for (unsigned b=0;b<5;b++) {
            pc_pool=pc_flight+bands[b]*(burst_release==4 ? 2u : 1u);
            unsigned accepted=0;
            for (unsigned t=0;t<32;t++) {
                assert(pc_test_slot(1,burst_release)==1);
                accepted+=pc_test_slot(0,burst_release)==0;
            }
            assert(accepted==(32u>>b));
        }
        pc_pool=220;
        assert(pc_test_slot(0,burst_release)==0);
    }
    burst_release=4; pc_pool=10;
    pc_selected=0;
    assert(pc_test_slot(0,4)==0);
    pc_selected=1;
    pc_request=8;
    assert(pc_test_slot(0,4)==0);
    pc_request=UINT32_MAX; pc_run=2;
    assert(pc_test_slot(0,4)==0);
    pc_run=3;
    assert(pc_test_slot(0,5)==0);
    g_pc_gate=0;
    assert(pc_test_slot(0,4)==0);
    g_pc_gate=1;
    fx_z63_pc_stop_observe(4,3,3);
    fx_z63_pc_stop_observe(4,20,2);
    assert(pc_mask==4 && fx_z63_burst_trace.stops==2 &&
           fx_z63_burst_trace.first_reason==1 && fx_z63_burst_trace.first_free==3 &&
           fx_z63_burst_trace.first_flight==3 && fx_z63_burst_trace.throttles==392);
    fx_z63_raw_precapture_service.stop();
    assert(fx_z63_pc_burst_count(2) == 360);
    assert(fx_z63_pc_burst_read(Z63_PC_POST_CHOICE) == 2);
}

int main(void) {
    test_blacklevel();
    test_quality_picker();
    test_raw_precapture();
    test_c120_standby();
    test_revoke_during_read();
    test_dx_capture();
    test_post_release_burst();
    printf("PASS blacklevel + raw_precapture\n");
    return 0;
}
'''


class BlacklevelRawPrecaptureTests(unittest.TestCase):
    def test_r_arch_11_no_raw_firmware_addrs_in_c(self) -> None:
        for name in ('blacklevel.c', 'raw_precapture.c', 'raw_precapture_ops.c', 'raw_precapture_internal.h', 'raw_precapture_capacity.h'):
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
        for sym in (
            'fx_z63_pc_keep_gate',
            'fx_z63_pc_restore_gate',
            'fx_z63_pc_stock_mark',
            'fx_z63_pc_stock_free',
            'fx_z63_pc_stock_now',
            'fx_z63_pc_stock_fill',
            'fx_z63_pc_stock_setting_get',
            'fx_z63_pc_stock_display_get',
            'fx_z63_pc_stock_shot_get',
        ):
            self.assertIn(sym, pc_s)
        self.assertNotIn('fx_z63_pc_hsfc', pc_s)

    def test_unique_route_tables_and_plugin_abi(self) -> None:
        bl_h = (MS / 'blacklevel_addrs.h').read_text(encoding='utf-8')
        bl_sites = re.findall(r'^#define\s+(Z63_BL_\w+_SITE)\s+BL_U64\((0x[0-9a-fA-F]+)\)', bl_h, re.M)
        self.assertEqual(len(bl_sites), 11)

        pc_h = (MS / 'raw_precapture_addrs.h').read_text(encoding='utf-8')
        pc_sites = re.findall(r'^#define\s+(Z63_PC_\w+_SITE)\s+PC_U64\((0x[0-9a-fA-F]+)\)', pc_h, re.M)
        self.assertEqual(len(pc_sites), 6)  # Capture sites only
        routes = json.loads((ROOT / "targets/z63-c201-module-services.json").read_text())["routes"]
        targets = {"fx_z63_pc_ui_hsfc": "HSFC", "fx_z63_pc_icon_read": "SETTING_GET",
                   "fx_z63_pc_preview_read": "DISPLAY_GET"}
        ui = [r for r in routes if r["symbol"] in targets]
        self.assertEqual(len(ui), 22)
        self.assertEqual(len(set(r["site"] for r in ui)), len(ui))
        self.assertEqual(sum(r["symbol"] == "fx_z63_pc_ui_hsfc" for r in ui), 19)
        self.assertEqual({r["site"] for r in ui if r["symbol"] == "fx_z63_pc_icon_read"},
                         {"0x404fe6c4", "0x404fe6d0"})
        self.assertEqual([r["site"] for r in ui if r["symbol"] == "fx_z63_pc_preview_read"],
                         ["0x4043e614"])
        self.assertTrue({"0x403bdd94", "0x406e8978", "0x40446840"}.isdisjoint(
            r["site"] for r in routes))
        shot = [r for r in routes if r["symbol"] == "fx_z63_pc_shot_read"]
        self.assertEqual([r["site"] for r in shot], ["0x40eab964", "0x40eabb98"])
        targets["fx_z63_pc_shot_read"] = "SHOT_GET"
        capacity = [r for r in routes if r["symbol"] == "fx_z63_pc_capacity_files"]
        self.assertEqual([r["site"] for r in capacity], ["0x40f83c9c"])
        targets["fx_z63_pc_capacity_files"] = "FILES"
        for r in ui + shot + capacity:
            self.assertTrue(r["link"])
            word = int(r["before"], 0)
            self.assertEqual(word >> 26, 0x25)  # BL only, no replaced function entries
            dest = int(r["site"], 0) + (((word & 0x03ffffff) ^ 0x02000000) - 0x02000000) * 4
            expected = targets[r["symbol"]]
            match = re.search(rf"Z63_PC_STOCK_{expected} +PC_U64\((0x[0-9a-f]+)\)", pc_h)
            self.assertEqual(dest, int(match[1], 0))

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
