"""Host & AArch64 freestanding verification for z63.nlog_nr v2 and camera.video.desqueeze v1."""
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
CLANG = os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'clang.exe')
PLUGINS_NLOG_SDK = Path(os.path.join(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')), 'nlog_nr', 'include', 'fenestra_z63_sdk.h'))

RAW_ADDR_RE = re.compile(r'\b0x(?:40[0-9a-fA-F]{6}|a0[0-9a-fA-F]{7})(?:[uUlL]*)\b', re.I)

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
#include "recording_state.h"
#include "nlog_nr_addrs.h"
#include "desqueeze_addrs.h"
#include "port_nlog_nr.h"
#include "port_desqueeze.h"

extern const FxZ63ModuleService fx_z63_nlog_nr_service;
extern const FxZ63ModuleService fx_z63_legacy_tone_service;
extern const FxZ63ModuleService fx_z63_desqueeze_service;

/* Shared test hooks for firmware.h & services.h */
static int g_master_on = 1;
static int g_ready = 1, g_nr_gate = 1;
int fx_z63_app_ready(void) { return g_ready; }
static unsigned g_refreshes;
void fx_z63_nlog_nr_menu_changed(void) { ++g_refreshes; }
int fx_test_video_gate(uint32_t id) { return id == 40u && g_nr_gate; }
static uint32_t g_route_word = 0x14000000u; /* synthetic B instruction = FW_ROUTE_READY */
static uint64_t g_lv_window = 0u;
static uint32_t g_lv_mode = 8u;
static uint32_t g_movie_ready = 1u;
static uint32_t g_movie_work = 0u;
static uint32_t g_movie_out = 0u;
static uint32_t g_pipe_state = 2u;
static uint32_t g_pipe_class = 6u; /* bit 6 in 0xFC0 */

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return 24000000u; }

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)bytes;
    switch (at) {
    case Z63_DESQ_LV_WINDOW:   return (const volatile uint8_t *)&g_lv_window;
    case Z63_DESQ_LV_MODE:     return (const volatile uint8_t *)&g_lv_mode;
    case Z63_DESQ_MOVIE_READY: return (const volatile uint8_t *)&g_movie_ready;
    case Z63_DESQ_MOVIE_WORK:  return (const volatile uint8_t *)&g_movie_work;
    case Z63_DESQ_MOVIE_OUT:   return (const volatile uint8_t *)&g_movie_out;
    case Z63_DESQ_PIPE_STATE:  return (const volatile uint8_t *)&g_pipe_state;
    case Z63_DESQ_PIPE_CLASS:  return (const volatile uint8_t *)&g_pipe_class;
    default:                   return (const volatile uint8_t *)&g_route_word;
    }
}

/* Host stubs for nlog_nr stock calls */
static uint32_t g_r115_ret = 2u;
static uint32_t g_stock_level = 3u;
static uint32_t g_menu_level = 3u;
static uint32_t g_file_type = 3u, g_tone = 2u, g_curve;
static uint32_t g_fail_tone_read, g_last_tone_read;
uint32_t fx_z63_log_pipeline_active_type(void) { return g_curve; }
static uint32_t g_last_set_key = 0u, g_last_set_val = 0u, g_set_calls = 0u;

uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key) { (void)key; return g_r115_ret; }
uint32_t fx_z63_nlog_nr_stock_level(uint32_t key) { (void)key; return g_stock_level; }
uint32_t fx_z63_nlog_nr_video_get(uint32_t key, uint32_t *value) {
    if (key == 0x40000301u && value && g_menu_level < 4u) { *value = g_menu_level; return 1u; }
    if (key == 0x06000f06u && value) { *value = g_file_type; return 1u; }
    if ((key == Z63_NLOG_NR_TONE_H265 || key == Z63_NLOG_NR_TONE_PRORES) && value) {
        g_last_tone_read = key;
        if (g_fail_tone_read) return 0u;
        *value = g_tone;
        return 1u;
    }
    return 0u;
}
uint32_t fx_z63_nlog_nr_video_set(uint32_t key, uint32_t value) {
    g_last_set_key = key;
    g_last_set_val = value;
    g_menu_level = value;
    g_set_calls++;
    return 1u;
}

uint32_t fx_z63_vc_native_get(uint32_t key, uint32_t *value) {
    return fx_z63_nlog_nr_video_get(key, value);
}
uint32_t fx_z63_vc_native_set(uint32_t key, uint32_t value) {
    return fx_z63_nlog_nr_video_set(key, value);
}

/* Host stubs for desqueeze stock calls */
static uint16_t g_last_af_c[4], g_last_af_s[4];
static uint16_t g_last_touch[2];
static uint64_t g_last_mode_a0 = 0u;
static int g_pb_call_count = 0;

int16_t fx_z63_desq_stock_inset(uint32_t output) { return output == 0u ? 2 : 0; }
void *fx_z63_desq_stock_window(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a4; (void)a5; (void)a6; (void)a7;
    return (void *)(uintptr_t)a3;
}
void *fx_z63_desq_stock_af(uint64_t out, uint64_t centre, uint64_t size, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    memcpy(g_last_af_c, (const void *)(uintptr_t)centre, sizeof(g_last_af_c));
    memcpy(g_last_af_s, (const void *)(uintptr_t)size, sizeof(g_last_af_s));
    return (void *)(uintptr_t)out;
}
void *fx_z63_desq_stock_touch(uint64_t point, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    memcpy(g_last_touch, (const void *)(uintptr_t)point, sizeof(g_last_touch));
    return (void *)(uintptr_t)point;
}
void *fx_z63_desq_stock_lit(uint64_t bits, uint64_t record, uint64_t count, uint64_t out,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)bits; (void)record; (void)count; (void)out; (void)a4; (void)a5; (void)a6; (void)a7;
    return (void *)(uintptr_t)1u;
}
static int16_t pb_get16(const uint8_t *p) {
    return (int16_t)(uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static void pb_put16(uint8_t *p, int16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)((uint16_t)v >> 8);
}
void *fx_z63_desq_stock_pb_fit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a5; (void)a6; (void)a7;
    uint8_t *buf = (uint8_t *)(uintptr_t)a4;
    const uint8_t *in = (const uint8_t *)(uintptr_t)a3;
    ++g_pb_call_count;
    if (in) {
        memcpy(buf, in, 0x1c);
        int x0 = pb_get16(in + 6), y0 = pb_get16(in + 8);
        int x1 = pb_get16(in + 10), y1 = pb_get16(in + 12);
        int bw = x1 - x0, bh = y1 - y0;
        if (in[0] && bw > 0 && bh > 0) {
            /* 16:9 video fit inside input box, matching stock behavior. */
            int h = (bw * 9) / 16;
            int w = (h * 16) / 9;
            if (h > bh) { h = bh & ~7; w = (h * 16) / 9; }
            w &= ~15;
            int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
            pb_put16(buf + 2, (int16_t)((w + 63) & ~63));
            pb_put16(buf + 4, (int16_t)(h & ~7));
            pb_put16(buf + 6, (int16_t)(cx - w / 2));
            pb_put16(buf + 8, (int16_t)((cy - h / 2) & ~1));
            pb_put16(buf + 10, (int16_t)(cx - w / 2 + w));
            pb_put16(buf + 12, (int16_t)(((cy - h / 2) & ~1) + (h & ~7)));
            return buf;
        }
    }
    pb_put16(buf + 6, 0); pb_put16(buf + 8, 0);
    pb_put16(buf + 10, 1024); pb_put16(buf + 12, 682);
    return buf;
}
uint64_t fx_z63_desq_stock_mode(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    g_last_mode_a0 = a0;
    return 0x55u;
}

static uint32_t pack_sel(uint16_t y0, uint16_t y1, uint16_t oy0, uint16_t oy1) {
    return ((uint32_t)(y0 >> 1) & 0x7fu) |
           (((uint32_t)(y1 >> 1) & 0x1ffu) << 7) |
           (((uint32_t)(oy0 >> 1) & 0x7fu) << 16) |
           (((uint32_t)(oy1 >> 1) & 0x1ffu) << 23);
}

static void test_nlog_nr(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q; FxServiceReply a;
    int32_t detail = -1;
    assert(fx_z63_nlog_nr_routes_check(&detail) == 0u && detail == 0);

    /* Reject bad reserved / missing keys */
    FxZ63NlogNrPlan bad = {0};
    bad.reserved = 1u;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &bad, sizeof(bad)); q.bytes = sizeof(bad);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_ARGUMENT);

    memset(&bad, 0, sizeof(bad));
    bad.active = 1u;
    memcpy(q.data, &bad, sizeof(bad)); q.bytes = sizeof(bad);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_ARGUMENT);

    /* Valid configure */
    FxZ63NlogNrPlan plan = {0};
    plan.active = 1u;
    plan.r115_stock_result = 2u;
    plan.r115_key0 = Z63_NLOG_NR_TONE_H265;
    plan.r115_key1 = Z63_NLOG_NR_TONE_PRORES;
    plan.frame_tone = 2u;
    plan.file_type_key = 0x06000f06u;
    plan.file_type0 = 3u;
    plan.file_type1 = 4u;
    plan.level_key = 0x40000301u;
    plan.level_count = 4u;
    plan.rollback_level = 1u;
    plan.rollback_valid = 1u;
    plan.mirror_allowed = 1u;
    plan.mirror_selected = 1u;
    plan.mirror_level = 3u;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    /* A plan must never turn stop into a write to a plugin-selected setting. */
    bad = plan;
    bad.level_key = plan.file_type_key;
    memcpy(q.data, &bad, sizeof(bad));
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_ARGUMENT);
    bad = plan;
    bad.frame_tone = 1u;
    memcpy(q.data, &bad, sizeof(bad));
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_ARGUMENT);
    memcpy(q.data, &plan, sizeof(plan));
    g_ready = 0;
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_ready = 1;
    g_nr_gate = 0;
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_nr_gate = 1;
    g_tone = 0u;
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_tone = 2u; g_curve = 1u;
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_curve = 0u; g_file_type = 6u;
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_file_type = 3u;
    g_route_word = Z63_NLOG_NR_FRAME_STOCK;
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_CAPABILITY);
    g_route_word = 0x14000000u;
    fx_z63_recording_begin();
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_BUSY);
    fx_z63_recording_stopped();
    fx_z63_nlog_nr_service.stop();
    assert(!g_set_calls);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);

    FxZ63NlogNrMirror mir = {0};
    fx_z63_nlog_nr_mirror_state(&mir);
    assert(mir.allowed == 1u && mir.selected == 1u && mir.level == 3u);

    assert(g_refreshes);
    uint32_t level = 0;
    assert(!fx_z63_nlog_nr_menu_level(own.owner, own.generation + 1u, &level));
    for (uint32_t i = 0; i < 4u; ++i) {
        assert(fx_z63_nlog_nr_menu_level(own.owner, own.generation, &level) && level == plan.mirror_level);
        assert(!fx_z63_nlog_nr_apply((level + 1u) % 4u));
        q.bytes = 0u;
        assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_OK);
        assert(a.value[0] == i);
        plan.mirror_level = i;
        memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
        assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    }
    assert(fx_z63_nlog_nr_apply(4u) == -1);
    g_nr_gate = 0;
    assert(!fx_z63_nlog_nr_menu_level(own.owner, own.generation, &level));
    assert(fx_z63_nlog_nr_apply(1u) == -1);
    g_nr_gate = 1;

    /* r115 hook suppresses shared tone result for H265/ProRes keys only */
    g_r115_ret = 2u;
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 0u);
    g_file_type = 4u;
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_PRORES) == 0u);
    g_curve = 2u;
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_PRORES) == 2u);
    assert(fx_z63_nlog_nr_apply(1u) == -1);
    g_curve = 0u; g_file_type = 3u;
    assert(fx_z63_nlog_nr_r115(0x12345678u) == 2u);
    g_r115_ret = 1u;
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 1u);
    g_r115_ret = 2u;

    /* frame_c updates frame+0x5c0 and frame+0x5bc */
    uint8_t frame[0x600] = {0};
    uint8_t snap[0x80] = {0};
    uint32_t tone = 2u;
    memcpy(snap + 0x70u, &tone, 4u);
    g_file_type = 3u;
    g_stock_level = 3u;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)snap, 0x40000100u);
    uint32_t got_lvl = 0u;
    memcpy(&got_lvl, frame + 0x5c0u, 4u);
    assert(got_lvl == 3u && frame[0x5bcu] == 1u);

    /* Unreadable level must leave the stock frame untouched. */
    g_stock_level = 99u;
    fx_z63_nlog_nr_frame_c((uint64_t)(uintptr_t)frame, (uint64_t)(uintptr_t)snap, 0x40000100u);
    memcpy(&got_lvl, frame + 0x5c0u, 4u);
    assert(got_lvl == 3u && frame[0x5bcu] == 1u);
    g_stock_level = 0u; g_curve = 1u;
    fx_z63_nlog_nr_frame_c((uintptr_t)frame, (uintptr_t)snap, 0x40000100u);
    assert(frame[0x5bcu] == 1u);
    g_curve = 0u;

    /* A committed tone and older frame snapshot may differ in either direction.
     * Match the current format's independently read tone; preserve stock fields
     * on transitions, unsupported formats, and inaccessible tone settings. */
    for (uint32_t file_type = 1u; file_type <= 6u; ++file_type) {
        g_file_type = file_type;
        for (uint32_t current = 0u; current <= 2u; ++current) {
            g_tone = current;
            for (uint32_t snapshot = 0u; snapshot <= 2u; ++snapshot) {
                memcpy(snap + 0x70u, &snapshot, 4u);
                for (uint32_t level = 0u; level < 4u; ++level) {
                    g_stock_level = level;
                    for (uint32_t failed = 0; failed <= 1u; ++failed) {
                        g_fail_tone_read = failed;
                        g_last_tone_read = 0u;
                        memset(frame, 0xa5, sizeof(frame));
                        fx_z63_nlog_nr_frame_c((uintptr_t)frame, (uintptr_t)snap, 0x40000100u);
                        memcpy(&got_lvl, frame + 0x5c0u, 4u);
                        const int supported = file_type == 3u || file_type == 4u;
                        const int apply = supported && current == 2u && snapshot == 2u && !failed;
                        assert(got_lvl == (apply ? level : 0xa5a5a5a5u));
                        assert(frame[0x5bcu] == (apply ? (level != 0u) : 0xa5u));
                        const uint32_t key = file_type == 4u ?
                            Z63_NLOG_NR_TONE_PRORES : Z63_NLOG_NR_TONE_H265;
                        assert(g_last_tone_read == (supported && snapshot == 2u ? key : 0u));
                    }
                }
            }
        }
    }
    g_fail_tone_read = 0u;
    g_file_type = 3u; g_tone = 2u; g_stock_level = 3u;
    tone = 2u;
    memcpy(snap + 0x70u, &tone, 4u);

    /* Do not add a setting read for a different frame parameter table. */
    g_last_tone_read = 0u;
    memset(frame, 0xa5, sizeof(frame));
    fx_z63_nlog_nr_frame_c((uintptr_t)frame, (uintptr_t)snap, 0x40000200u);
    assert(!g_last_tone_read && frame[0x5bcu] == 0xa5u);

    /* master off passes through */
    g_master_on = 0;
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 2u);
    g_master_on = 1;

    /* apply + take_request + recording busy */
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_EMPTY);
    assert(fx_z63_nlog_nr_apply(2u) == 0);
    FxPlatformOwner other = {.owner = own.owner, .generation = own.generation + 1u};
    assert(fx_z63_nlog_nr_service.call(&other, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_CAPABILITY);
    fx_z63_recording_begin();
    assert(fx_z63_nlog_nr_apply(1u) == -1);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_BUSY);
    fx_z63_recording_stopped();
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_OK);
    assert(a.value[0] == 2u);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_EMPTY);

    /* A plan alone does not authorize writing the supplied rollback value. */
    fx_z63_nlog_nr_service.stop();
    assert(!g_set_calls && g_menu_level == 3u);
    fx_z63_nlog_nr_mirror_state(&mir);
    assert(mir.allowed == 0u && mir.selected == 0u && mir.level == FX_Z63_NLOG_NR_OFF);
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 2u);

    /* Only a real SET creates a backup. A failed read cannot trigger a write. */
    assert(fx_z63_nlog_nr_apply(1u) == -1);
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    uint32_t change[] = {Z63_NLOG_NR_LEVEL, 1u};
    memcpy(q.data, change, sizeof(change)); q.bytes = sizeof(change);
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK);
    assert(g_set_calls == 1u && g_last_set_key == Z63_NLOG_NR_LEVEL && g_last_set_val == 1u);
    g_menu_level = 99u;
    assert(fx_z63_nlog_nr_clear() == FX_IO && g_set_calls == 1u);
    g_menu_level = 2u;
    assert(fx_z63_nlog_nr_clear() == FX_OK && g_set_calls == 1u);

    /* The NR plugin opens the 4-byte z63.tone ABI before configuring the hooks. */
    uint32_t kv[] = {0x40000301u, 0u}, value;
    g_menu_level = 2u;
    q.bytes = sizeof(kv); memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 0u, &q, &a) == FX_OK && a.bytes == 4u);
    memcpy(&value, a.data, 4u);
    assert(value == 2u);
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_CAPABILITY);
    kv[0] = 0x06000f06u; memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 0u, &q, &a) == FX_OK && a.bytes == 4u);
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    kv[0] = 0x40000301u; kv[1] = 4u; q.bytes = sizeof(kv); memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_ARGUMENT);
    kv[1] = 3u; memcpy(q.data, kv, sizeof(kv));
    FxPlatformOwner stale = {.owner = 1u, .generation = 2u};
    assert(fx_z63_legacy_tone_service.call(&stale, 1u, &q, &a) == FX_CAPABILITY);
    fx_z63_recording_begin();
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_BUSY && g_set_calls == 1u);
    fx_z63_recording_stopped();
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == 3u);
    g_nr_gate = 0;
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 2u);
    kv[1] = 2u; memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == 2u);
    kv[1] = 0u; memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 0u, &q, &a) == FX_OK && a.bytes == 4u);
    assert(fx_z63_legacy_tone_service.call(&stale, 0u, &q, &a) == FX_CAPABILITY);
    g_nr_gate = 1; g_menu_level = 1u;
    plan.rollback_valid = 0u;
    plan.mirror_level = 1u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    kv[1] = 2u; q.bytes = sizeof(kv); memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == 2u);
    fx_z63_nlog_nr_service.stop();
    assert(g_menu_level == 1u);

    /* WLM step_stop sends SET(saved) before detaching, even with the gate on. */
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    kv[1] = 2u; q.bytes = sizeof(kv); memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == 2u);
    g_menu_level = 3u;
    uint32_t writes = g_set_calls;
    kv[1] = 1u; memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK);
    fx_z63_nlog_nr_service.stop();
    assert(g_menu_level == 3u && g_set_calls == writes);

    /* Changing Log can disarm both hooks before WLM restores its saved level. */
    plan.mirror_level = 3u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    kv[1] = 2u; q.bytes = sizeof(kv); memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == 2u);
    plan.active = plan.mirror_allowed = plan.mirror_selected = 0u;
    plan.rollback_valid = 1u; plan.rollback_level = 3u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 2u);
    kv[1] = 1u; q.bytes = sizeof(kv); memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_CAPABILITY);
    kv[1] = 3u; memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&stale, 1u, &q, &a) == FX_CAPABILITY);
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == 3u);

    /* A busy detach must disable hooks and permit a guarded retry when idle. */
    plan.active = plan.mirror_allowed = plan.mirror_selected = 1u;
    plan.rollback_level = 1u;
    memcpy(q.data, &plan, sizeof(plan)); q.bytes = sizeof(plan);
    assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_CONFIGURE, &q, &a) == FX_OK);
    g_menu_level = 1u;
    for (uint32_t i = 0; i < 4; ++i) {
        assert(fx_z63_nlog_nr_apply(i) == 0);
        q.bytes = 0;
        assert(fx_z63_nlog_nr_service.call(&own, FX_Z63_NLOG_NR_TAKE_REQUEST, &q, &a) == FX_OK);
        assert(a.value[0] == i);
        kv[1] = i; memcpy(q.data, kv, sizeof(kv)); q.bytes = sizeof(kv);
        assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_OK && g_menu_level == i);
    }
    g_tone = 0; kv[1] = 0; memcpy(q.data, kv, sizeof(kv));
    assert(fx_z63_legacy_tone_service.call(&own, 1u, &q, &a) == FX_CAPABILITY && g_menu_level == 3u);
    g_tone = 2;
    fx_z63_recording_begin();
    assert(fx_z63_nlog_nr_clear() == FX_BUSY && g_menu_level == 3u);
    assert(fx_z63_nlog_nr_r115(Z63_NLOG_NR_TONE_H265) == 2u);
    fx_z63_recording_stopped();
    fx_z63_nlog_nr_tick();
    assert(g_menu_level == 1u);
    writes = g_set_calls;
    fx_z63_nlog_nr_tick();
    assert(writes == g_set_calls);

    /* route check detects stock word = FW_ROUTE_FAILED */
    g_route_word = Z63_NLOG_NR_R115_STOCK;
    assert(fx_z63_nlog_nr_routes_check(&detail) == 2u && detail == 1);
    g_route_word = 0x14000000u;
}

static void pb_run(uint64_t mode, int out_flag, uint16_t max_w, uint16_t max_h,
                   uint8_t out_box[0x1c]) {
    uint8_t in[0x1c] = {0};
    in[0] = 1u;
    pb_put16(in + 2, (int16_t)max_w); pb_put16(in + 4, (int16_t)max_h);
    pb_put16(in + 6, 0); pb_put16(in + 8, 0);
    pb_put16(in + 10, (int16_t)max_w); pb_put16(in + 12, (int16_t)max_h);
    pb_put16(in + 14, 1); pb_put16(in + 16, 1);
    pb_put16(out_box + 14, 1); pb_put16(out_box + 16, 1);
    fx_z63_desq_pb_fit(1920u, 1080u, mode, (uint64_t)(uintptr_t)in,
                       (uint64_t)(uintptr_t)out_box, 0u, 0u, 0u);
    if (out_flag == 0) out_box[0] = 0u;
}

static void check_stock_playback(void) {
    uint8_t out[0x1c] = {0};
    g_pb_call_count = 0;
    pb_run(0u, 1, 1024u, 682u, out);
    assert(g_pb_call_count == 1);
    assert(pb_get16(out + 2) == 1024 && pb_get16(out + 4) == 576);
    assert(pb_get16(out + 6) == 0 && pb_get16(out + 8) == 52 &&
           pb_get16(out + 10) == 1024 && pb_get16(out + 12) == 628);
}

static void check_playback_fit_active(uint16_t sy0, uint16_t sy1) {
    uint8_t out[0x1c] = {0}, expected[0x1c] = {0};
    g_master_on = 0;
    pb_run(0u, 1, 1024u, 682u, expected);
    g_master_on = 1;
    pb_run(0u, 1, 1024u, 682u, out);
    int32_t h = pb_get16(expected + 12) - pb_get16(expected + 8);
    int32_t nh = (((h * (sy1 - sy0) + 288) / 576) & ~1);
    int32_t ny0 = (((pb_get16(expected + 8) + pb_get16(expected + 12)) / 2) - nh / 2) & ~1;
    assert(nh > 0 && nh < h && ny0 >= 0);
    assert(pb_get16(out + 2) == 1024 && pb_get16(out + 4) == 576);
    assert(pb_get16(out + 6) == 0 && pb_get16(out + 8) == ny0 &&
           pb_get16(out + 10) == 1024 && pb_get16(out + 12) == ny0 + nh);
    /* EVF slot 1600x1200 and non-zero modes stay stock. */
    uint8_t evf[0x1c] = {0}, evf_stock[0x1c] = {0};
    pb_run(0u, 1, 1600u, 1200u, evf_stock);
    pb_run(0u, 1, 1600u, 1200u, evf);
    assert(!memcmp(evf, evf_stock, sizeof(evf)));
    uint8_t m3[0x1c] = {0}, m3_stock[0x1c] = {0};
    /* mode 3 passes through stock_pb_fit without modification in real FW too. */
    pb_run(3u, 1, 1024u, 682u, m3_stock);
    g_master_on = 0;
    pb_run(3u, 1, 1024u, 682u, m3);
    assert(!memcmp(m3, m3_stock, sizeof(m3)));
    g_master_on = 1;
}

static void test_desqueeze(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q; FxServiceReply a;
    int32_t detail = -1;
    assert(fx_z63_desq_routes_check(&detail) == 0u && detail == 0);
    check_stock_playback();

    /* No desqueeze owner has ever published a window. Preserve the first stock mask. */
    assert(fx_z63_desq_mask_bits(0u) == 0u);
    assert(fx_z63_desq_mask_bits(2u) == 0u);
    /* Reject bad reserved / invalid rows */
    FxDesqueezeSet req = {0};
    req.reserved[0] = 1u;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_desqueeze_service.call(&own, FX_DESQUEEZE_SET, &q, &a) == FX_ARGUMENT);

    memset(&req, 0, sizeof(req));
    req.packed_rows = pack_sel(50u, 630u, 0u, 682u); /* y0 < 54 invalid */
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_desqueeze_service.call(&own, FX_DESQUEEZE_SET, &q, &a) == FX_ARGUMENT);

    /* Valid 1.5x-like rows: normal 150..534 (h=384), open 114..568 (h=454) */
    uint32_t packed = pack_sel(150u, 534u, 114u, 568u);
    req.packed_rows = packed;
    req.h265_open_allowed = 0u;
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_desqueeze_service.call(&own, FX_DESQUEEZE_SET, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(FxDesqueezeStatus));
    FxDesqueezeStatus st;
    memcpy(&st, a.data, sizeof(st));
    assert(st.active == 1u && st.packed_rows == packed && st.route_status == 0u);
    check_playback_fit_active(150u, 534u);
    for (uint64_t output = 1u; output <= 2u; ++output) {
        FxZ63DesqRect other = {0u, 54u, 1024u, 630u};
        (void)fx_z63_desq_window(output, 1u, 0u, (uint64_t)(uintptr_t)&other, 0u, 0u, 0u, 0u);
        assert(other.y0 == 54u && other.y1 == 630u);
    }

    /* mask_bits signals change (5) then steady (0) */
    uint32_t mb = fx_z63_desq_mask_bits(0u);
    assert((mb & 5u) == 5u);
    assert(fx_z63_desq_mask_bits(0u) == 0u);

    /* window hook rewrites normal movie rect (54..630 -> 150..534) */
    FxZ63DesqRect rect = {0u, 54u, 1024u, 630u};
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect, 0u, 0u, 0u, 0u) == &rect);
    assert(rect.y0 == 150u && rect.y1 == 534u);
    check_playback_fit_active(150u, 534u);
    g_master_on = 0;
    check_stock_playback();
    g_master_on = 1;
    /* Inactive flag / non-LCD max slot / wrong mode pass through stock fit. */
    {
        uint8_t a[0x1c] = {0}, b[0x1c] = {0};
        pb_run(0u, 0, 1024u, 682u, a); pb_run(0u, 0, 1024u, 682u, b);
        assert(a[0] == 0u && !memcmp(a + 2, b + 2, 16));
        pb_run(3u, 1, 1024u, 682u, a); pb_run(3u, 1, 1024u, 682u, b);
        assert(!memcmp(a, b, sizeof(a)));
    }

    /* AF remap */
    uint16_t af_c[4] = {512u, 342u, 0u, 0u};
    uint16_t af_s[4] = {100u, 100u, 0u, 0u};
    (void)fx_z63_desq_af(1u, (uint64_t)(uintptr_t)af_c, (uint64_t)(uintptr_t)af_s, 0u, 0u, 0u, 0u, 0u);
    assert(g_last_af_c[1] == 342u); /* midpoint stays centered */
    assert(g_last_af_s[1] == 150u); /* 100 * 576 / 384 = 150 */

    /* touch remap */
    uint16_t pt[2] = {512u, 150u};
    (void)fx_z63_desq_touch((uint64_t)(uintptr_t)pt, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(g_last_touch[1] == 54u);

    /* lit point scaling: inset=1, y0=round_div(-1*384,576)+1=0, y1=round_div(577*384,576)-1=384 */
    int16_t lit_rect[4] = {0, 0, 100, 576};
    uint32_t rec[2] = {0u, 0u};
    (void)fx_z63_desq_lit(0u, (uint64_t)(uintptr_t)rec, 1u, (uint64_t)(uintptr_t)lit_rect, 0u, 0u, 0u, 0u);
    assert(lit_rect[1] == 0 && lit_rect[3] == 384);

    /* Open-gate H.265 3:2 view transition + stop_event restore */
    req.packed_rows = packed;
    req.h265_open_allowed = 1u;
    memcpy(q.data, &req, sizeof(req)); q.bytes = sizeof(req);
    assert(fx_z63_desqueeze_service.call(&own, FX_DESQUEEZE_SET, &q, &a) == FX_OK);
    assert(fx_z63_desq_mask_bits(0u) == 5u);
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_desqueeze_service.call(&own, FX_DESQUEEZE_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.h265_view == 1u);

    FxZ63DesqRect og_rect = {0u, 54u, 1024u, 630u};
    assert(fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&og_rect, 0u, 0u, 0u, 0u) == &og_rect);
    assert(og_rect.y0 == 114u && og_rect.y1 == 568u);

    g_lv_window = ((uint64_t)114u << 16) | ((uint64_t)1024u << 32) | ((uint64_t)568u << 48);
    (void)fx_z63_desq_stop_event(9u, 0u, 0u, 0u, 0u, 0u, 0u, 0u);
    assert(g_last_mode_a0 == 9u);
    assert(g_lv_window == (((uint64_t)150u << 16) | ((uint64_t)1024u << 32) | ((uint64_t)534u << 48)));
    assert(fx_z63_desq_mask_bits(0u) == 0u); /* h265_view 2 -> 0 */

    check_playback_fit_active(150u, 534u);

    /* stop() resets and fails closed */
    fx_z63_desqueeze_service.stop();
    check_stock_playback();
    FxZ63DesqRect rect2 = {0u, 54u, 1024u, 630u};
    (void)fx_z63_desq_window(0u, 1u, 0u, (uint64_t)(uintptr_t)&rect2, 0u, 0u, 0u, 0u);
    assert(rect2.y0 == 54u && rect2.y1 == 630u);

    /* Route failure detection on site #23 */
    g_route_word = Z63_DESQ_PB7_STOCK;
    assert(fx_z63_desq_routes_check(&detail) == 2u && detail == 23);
    g_route_word = 0x14000000u;
}

int main(void) {
    test_nlog_nr();
    test_desqueeze();
    printf("PASS nlog_nr + desqueeze\n");
    return 0;
}
'''


class NlogNrDesqueezeModuleServiceTests(unittest.TestCase):
    def test_r_arch_11_no_raw_firmware_addrs_in_c(self) -> None:
        for name in ('nlog_nr.c', 'desqueeze.c', 'desqueeze_ops.c', 'desqueeze_internal.h'):
            text = (MS / name).read_text(encoding='utf-8')
            hits = RAW_ADDR_RE.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {name}: {hits}')

    def test_pie_safe_gates_and_rel_ro(self) -> None:
        nnr_s = (MS / 'nlog_nr_gates.S').read_text(encoding='utf-8')
        self.assertIn('.macro PIE_JUMP target', nnr_s)
        self.assertIn('PIE_JUMP Z63_NLOG_NR_STOCK_FRAME', nnr_s)
        self.assertNotIn('\n    b fx_z63_nlog_nr_stock_frame', nnr_s)

        dsq_s = (MS / 'desqueeze_gates.S').read_text(encoding='utf-8')
        self.assertIn('.section .data.rel.ro.fx_z63_desq_service,"aw",%progbits', dsq_s)
        self.assertIn('.quad fx_z63_desq_mask_bits', dsq_s)
        self.assertIn('.quad Z63_DESQ_STOCK_MEMCMP', dsq_s)
        self.assertIn('.quad Z63_DESQ_INSET_TABLE', dsq_s)
        self.assertNotIn('bl fx_z63_desq_stock_memcmp', dsq_s)

    def test_unique_route_tables_and_plugin_abi(self) -> None:
        nnr_h = (MS / 'nlog_nr_addrs.h').read_text(encoding='utf-8')
        nnr_sites = re.findall(r'^#define\s+(Z63_NLOG_NR_\w+_SITE)\s+NNR_U64\((0x[0-9a-fA-F]+)\)', nnr_h, re.M)
        self.assertEqual(len(nnr_sites), 2)

        dsq_h = (MS / 'desqueeze_addrs.h').read_text(encoding='utf-8')
        dsq_sites = re.findall(r'^#define\s+(Z63_DESQ_\w+_SITE)\s+DESQ_U64\((0x[0-9a-fA-F]+)\)', dsq_h, re.M)
        self.assertEqual(len(dsq_sites), 23)

        all_addrs = [int(addr, 16) for _, addr in nnr_sites + dsq_sites]
        self.assertEqual(len(all_addrs), len(set(all_addrs)), 'duplicate route site address')

        if PLUGINS_NLOG_SDK.is_file():
            sdk = PLUGINS_NLOG_SDK.read_text(encoding='utf-8')
            port_h = (MS / 'port_abi/port_nlog_nr.h').read_text(encoding='utf-8')
            for needle in ('"z63.nlog_nr"', 'FX_Z63_NLOG_NR_VERSION 2u',
                           'FX_Z63_NLOG_NR_CONFIGURE = 0u', 'FX_Z63_NLOG_NR_TAKE_REQUEST = 1u'):
                self.assertIn(needle, sdk)
                self.assertIn(needle, port_h)

    def test_aarch64_freestanding_compile(self) -> None:
        clang = CLANG if Path(CLANG).is_file() else shutil.which('clang')
        self.assertIsNotNone(clang, 'clang not found')
        inc_flags = [f'-I{p}' for p in INCLUDES]
        with tempfile.TemporaryDirectory(prefix='ms-nnr-dsq-a64-') as tmp:
            for src in ('nlog_nr.c', 'nlog_nr_gates.S', 'desqueeze.c', 'desqueeze_ops.c', 'desqueeze_gates.S'):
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
        with tempfile.TemporaryDirectory(prefix='ms-nnr-dsq-host-') as tmp:
            harness = Path(tmp) / 'harness.c'
            exe = Path(tmp) / 'harness.exe'
            harness.write_text(HARNESS, encoding='utf-8')
            cmd = [
                clang, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                *inc_flags,
                str(MS / 'nlog_nr.c'),
                str(MS / 'video_tone_svc.c'),
                str(MS / 'desqueeze.c'),
                str(MS / 'desqueeze_ops.c'),
                str(MS / 'recording_state.c'),
                str(ROOT / 'src/memory.c'),
                str(harness),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
            self.assertEqual(res.returncode, 0, f'host build failed:\n{res.stdout}{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=15)
            self.assertEqual(run.returncode, 0, f'host run failed:\n{run.stdout}{run.stderr}')
            self.assertIn('PASS nlog_nr + desqueeze', run.stdout)


if __name__ == '__main__':
    unittest.main()
