"""Host and AArch64 PIE build verification for nraw_tier and r3d_ne."""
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
PLUGINS = Path(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')))
NRAW_PLUGIN_ABI = PLUGINS / 'nraw_tier/include/fenestra_nraw_service.h'
R3D_PLUGIN_ABI = PLUGINS / 'r3d_ne/include/r3d_ne_policy.h'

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
#include <string.h>

#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "rewrite_port.h"
#include "fenestra_services.h"
#include "nraw_tier_addrs.h"
#include "port_nraw_tier.h"
#include "port_opengate.h"
#include "opengate_glue.h"
#include "r3d_ne_addrs.h"
#include "port_r3d_ne.h"

extern const FxZ63ModuleService fx_z63_nraw_tier_service;
extern const FxZ63ModuleService fx_z63_r3d_ne_service;

/* --- Shared mocks --- */
static int g_master_on = 1;
static uint32_t g_rec_phase = FX_Z63_RECORDING_IDLE;
static uint32_t g_file_type = 6u;
static int g_file_type_get_ok = 1;
static int g_file_type_set_ok = 1;
static int g_ready, g_selector_writes;
int fx_z63_app_ready(void) { return g_ready; }

int fx_z63_port_master_on(void) { return g_master_on; }
static void (*g_start_after_phase)(void);
uint32_t fx_z63_recording_phase(void) {
    uint32_t phase = g_rec_phase;
    if (g_start_after_phase) {
        void (*run)(void) = g_start_after_phase;
        g_start_after_phase = 0;
        run();
    }
    return phase;
}
static uint32_t g_rec_session = 1u;
uint32_t fx_z63_recording_session(void) { return g_rec_phase ? g_rec_session : 0u; }
FxZ63RecordingSnapshot fx_z63_recording_snapshot(void) {
    return (FxZ63RecordingSnapshot){fx_z63_recording_session(), g_rec_phase};
}
uint64_t fx_test_ticks(void) { return 24000000u; }

/* --- nraw_tier mocks --- */
static uint32_t g_nraw_stock_index, g_nraw_stock_dims;
static uint32_t g_nraw_stock_calls;
static uintptr_t g_nraw_original;
static int g_nraw_original_untouched;
static int g_nraw_reenter;
static int g_nraw_skip_store;
static uint32_t g_row_table[46][6];
static uint32_t g_plan_kind;
static int g_slots_ok;

uint32_t fx_z63_opengate_plan_kind(void) { return g_plan_kind; }
uint32_t fx_z63_opengate_latched_file_type(void) { return g_file_type; }
int fx_z63_opengate_slots_allow(uint32_t kind) { return g_slots_ok && kind == g_plan_kind; }

uint64_t fx_z63_nraw_host_stock(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    ++g_nraw_stock_calls;
    if (a0)
        memcpy(&g_nraw_stock_index, (const void *)(uintptr_t)(a0 + 0xb8u), 4u);
    if (g_nraw_original &&
        *(const uint32_t *)(const void *)(g_nraw_original + 0xb8u) == 2u)
        ++g_nraw_original_untouched;
    if (a0) {
        uint32_t active[2];
        memcpy(active, (const void *)(uintptr_t)(a0 + 0x30u), sizeof(active));
        memcpy(&g_nraw_stock_dims, (const void *)(uintptr_t)(a0 + ((active[0] || active[1]) ? 0x1au : 0x78u)), 4u);
        if (g_nraw_skip_store) {
            const uint32_t fresh = UINT32_C(0xabcd);
            memcpy((void *)(g_nraw_original + 0x88u), &fresh, 4u);
        } else {
            const uint32_t produced = g_nraw_stock_index * 1000u;
            memcpy((void *)(uintptr_t)(a0 + 0x88u), &produced, 4u);
        }
    }
    if (g_nraw_reenter) {
        g_nraw_reenter = 0;
        assert(fx_z63_nraw_budget((uint64_t)g_nraw_original, a1, a2, a3, a4, a5, a6, a7) ==
               (uint64_t)g_nraw_original);
    }
    return a0;
}

uint32_t fx_z63_nraw_video_get(uint32_t key, uint32_t *value)
{
    if (!value || !g_file_type_get_ok || key != Z63_NRAW_FILE_TYPE_KEY)
        return 0u;
    *value = g_file_type;
    return 1u;
}

uint32_t fx_test_z63_r3d_table_word(uint32_t row, uint32_t word)
{
    return row < 46u && word < 6u ? g_row_table[row][word] : 0u;
}

/* --- r3d_ne mocks --- */
static uint32_t g_fake_nraw_site = 0x14000001u;
static uint32_t g_prepare = 0x14000001u, g_describe = 0x94000001u, g_split = 0x94000001u;
static uint32_t g_create = 0x94000001u;
static int g_drop_readback;
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes)
{
    (void)bytes;
    if (at == Z63_NRAW_BL1_SITE || at == Z63_NRAW_BL2_SITE || at == Z63_NRAW_ROW_STORE_SITE)
        return (const volatile uint8_t *)&g_fake_nraw_site;
    if (at == Z63_R3D_PREPARE_SITE) return (const volatile uint8_t *)&g_prepare;
    if (at == Z63_R3D_DESCRIBE_SITE) return (const volatile uint8_t *)&g_describe;
    if (at == Z63_R3D_CREATE_SITE) return (const volatile uint8_t *)&g_create;
    if (at == Z63_R3D_SPLIT_SITE) return (const volatile uint8_t *)&g_split;
    return 0;
}
uint32_t fx_test_z63_r3d_video_get(uint32_t key, uint32_t *value)
{
    if (!value || !g_file_type_get_ok || key != Z63_R3D_FILE_TYPE_KEY)
        return 0u;
    if (g_drop_readback == 2) { g_drop_readback = 0; return 0u; }
    *value = g_file_type;
    return 1u;
}

uint32_t fx_test_z63_r3d_video_set(uint32_t key, uint32_t value)
{
    if (!g_file_type_set_ok || key != Z63_R3D_FILE_TYPE_KEY)
        return 0u;
    assert(value <= 6u);
    if (g_drop_readback) g_drop_readback = 2;
    ++g_selector_writes;
    g_file_type = value;
    return 1u;
}

/* --- Test helpers --- */
static void fill_nraw_policy(FxZ63NrawPolicySet *p, uint32_t tier, uint32_t rev)
{
    memset(p, 0, sizeof(*p));
    p->expected_revision = rev;
    p->tier = tier;
    p->type = 10u;
    p->index_count = 9u;
    p->factor_den = 80u;
    p->bytes_align = 512u;
    p->row_count = 46u;
    p->row_pair = 23u;
    p->row_high_index = 2u;
    p->row_norm_index = 7u;
    p->row_bias = 15u;
    p->row_den = 15u;
    static const uint32_t f10[9] = {10, 20, 30, 40, 50, 60, 70, 15, 25};
    memcpy(p->factor10, f10, sizeof(f10));
    for (uint32_t t = 0u; t < 4u; ++t)
        for (uint32_t i = 0u; i < 9u; ++i)
            p->lease_map[t][i] = i;
    p->lease_map[FX_Z63_NRAW_TIER_BASIC][7] = 0u; /* Normal 1.5 -> 1.0 */
    p->lease_map[FX_Z63_NRAW_TIER_FINE][2] = 1u;  /* High 3.0 -> 2.0 */
    p->lease_map[FX_Z63_NRAW_TIER_NORMAL][7] = 7u;
    p->lease_map[FX_Z63_NRAW_TIER_HIGH][2] = 2u;
}

static void set_row_pair(uint32_t idx, uint32_t w, uint32_t h, uint64_t hi, uint64_t lo)
{
    g_row_table[idx][0] = w | (h << 16);
    g_row_table[idx][4] = (uint32_t)hi;
    g_row_table[idx][5] = (uint32_t)(hi >> 32);
    g_row_table[idx + 23u][0] = w | (h << 16);
    g_row_table[idx + 23u][4] = (uint32_t)lo;
    g_row_table[idx + 23u][5] = (uint32_t)(lo >> 32);
}

static void test_nraw_tier(void)
{
    FxPlatformOwner owner1 = {.owner = 11u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    FxPlatformOwner owner2 = {.owner = 22u, .generation = 2u, .capabilities = FX_SDK_BINDING};
    FxPlatformOwner bad_owner = {.owner = 33u, .generation = 1u, .capabilities = 0u};
    FxServiceRequest q;
    FxServiceReply a;
    FxZ63NrawStatus st;
    FxZ63NrawPolicySet p;
    int32_t detail = -1;

    assert(sizeof(FxZ63NrawPolicySet) == 396u);
    assert(sizeof(FxZ63NrawStatus) == 72u);
    assert(fx_z63_nraw_routes_check(&detail) == FW_ROUTE_READY && detail == 0);

    /* Attach capability & exclusivity */
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_ATTACH, &bad_owner, 1u, 0, 0) == FX_ARGUMENT);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_ATTACH, &owner1, 100u, 0, 0) == FX_OK);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_ATTACH, &owner2, 200u, 0, 0) == FX_BUSY);

    /* Initial STATUS */
    memset(&q, 0, sizeof(q));
    memset(&a, 0, sizeof(a));
    q.arg[2] = FX_Z63_NRAW_STATUS;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(st));
    memcpy(&st, a.data, sizeof(st));
    assert(st.revision == 1u && st.readable == 1u && st.writable == 1u);
    assert(st.bound == 1u && st.active == 0u && st.tier == FX_Z63_NRAW_NONE);
    assert(st.owner == 11u && st.generation == 1u);

    /* Reject bad policy */
    fill_nraw_policy(&p, FX_Z63_NRAW_TIER_FINE, 1u);
    p.bytes_align = 500u; /* non-power-of-two */
    memset(&q, 0, sizeof(q));
    q.arg[2] = FX_Z63_NRAW_SET;
    q.bytes = sizeof(p);
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_ARGUMENT);

    /* Reject stale revision */
    fill_nraw_policy(&p, FX_Z63_NRAW_TIER_FINE, 99u);
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_STALE);

    /* Valid SET Fine */
    fill_nraw_policy(&p, FX_Z63_NRAW_TIER_FINE, 1u);
    memcpy(q.data, &p, sizeof(p));
    g_fake_nraw_site = Z63_NRAW_BL1_STOCK;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_INTEGRITY);
    g_fake_nraw_site = 0x14000001u;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);

    /* Check STATUS active */
    memset(&q, 0, sizeof(q));
    q.arg[2] = FX_Z63_NRAW_STATUS;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.revision == 2u && st.active == 1u && st.tier == FX_Z63_NRAW_TIER_FINE);
    assert(!fxi_nraw_open_ready()); /* ordinary-only policy */

    /* Budget hook: non-mutating copy, index 2 -> 1, +0x88 writeback */
    uint8_t req[Z63_NRAW_REQUEST_SPAN];
    memset(req, 0, sizeof(req));
    uint32_t v = 10u; memcpy(req + 0x00u, &v, 4u);        /* type 10 */
    v = 1u; memcpy(req + 0x30u, &v, 4u);                   /* primary present */
    uint16_t w = 6048u, h = 3402u;
    memcpy(req + 0x1au, &w, 2u);
    memcpy(req + 0x1cu, &h, 2u);
    v = 2u; memcpy(req + Z63_NRAW_REQUEST_FACTOR, &v, 4u); /* stock High (index 2) */
    g_nraw_original = (uintptr_t)req;
    g_nraw_original_untouched = 0;
    g_nraw_stock_index = 99u;
    g_nraw_stock_calls = 0u;
    g_nraw_reenter = 1;
    g_nraw_skip_store = 0;
    assert(fx_z63_nraw_budget((uint64_t)(uintptr_t)req, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)req);
    assert(g_nraw_stock_calls == 2u);
    assert(g_nraw_stock_index == 1u);
    assert(g_nraw_original_untouched == 2);
    uint32_t got_idx = 0u, got_budget = 0u;
    memcpy(&got_idx, req + Z63_NRAW_REQUEST_FACTOR, 4u);
    memcpy(&got_budget, req + Z63_NRAW_REQUEST_BUDGET, 4u);
    assert(got_idx == 2u && got_budget == 1000u);

    /* Sentinel guard: if stock does not write +0x88, caller's newer value stays */
    g_nraw_skip_store = 1;
    (void)fx_z63_nraw_budget((uint64_t)(uintptr_t)req, 0, 0, 0, 0, 0, 0, 0);
    memcpy(&got_budget, req + Z63_NRAW_REQUEST_BUDGET, 4u);
    assert(got_budget == UINT32_C(0xabcd));
    g_nraw_skip_store = 0;

    /* Non-type-10 passes through unchanged */
    v = 3u; memcpy(req + 0x00u, &v, 4u);
    assert(fx_z63_nraw_budget((uint64_t)(uintptr_t)req, 0, 0, 0, 0, 0, 0, 0) ==
           (uint64_t)(uintptr_t)req);
    assert(g_nraw_stock_index == 2u);

    /* Remaining-time row interpolation: Fine maps high(2)->1 (factor 20), bias=15, den=15 -> 1/3 delta */
    set_row_pair(0u, 6048u, 3402u, 4000u, 1000u);
    g_file_type = 6u;
    assert(fx_z63_r3d_nraw_row_bps(0u, 4000u) == 2000u);
    g_file_type = 7u; /* non-NRAW file type passes through */
    assert(fx_z63_r3d_nraw_row_bps(0u, 4000u) == 4000u);
    g_file_type = 6u;

    /* Busy blocks SET/CLEAR */
    g_rec_phase = FX_Z63_RECORDING_ACTIVE;
    memset(&q, 0, sizeof(q));
    q.arg[2] = FX_Z63_NRAW_CLEAR;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_BUSY);
    g_rec_phase = FX_Z63_RECORDING_IDLE;

    /* CLEAR and verify inactive */
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    q.arg[2] = FX_Z63_NRAW_STATUS;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.active == 0u && st.tier == FX_Z63_NRAW_NONE && st.revision == 3u);

    /* The v2 plugin publishes distinct ordinary and Open Gate maps. */
    fill_nraw_policy(&p, FX_Z63_NRAW_TIER_HIGH, st.revision);
    p.open_rows = 4040u;
    p.open_width_min = 4000u;
    p.open_width_max = 6064u;
    p.open_usable_bytes = 0x670e00u;
    p.cap_index = 1u;
    memcpy(p.open_lease_map, p.lease_map, sizeof(p.lease_map));
    q.arg[2] = FX_Z63_NRAW_SET;
    q.bytes = sizeof(p);
    p.open_lease_map[p.tier][2] = p.index_count;
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_ARGUMENT);
    p.open_lease_map[p.tier][2] = 8u;
    p.cap_index = 2u; /* Too large even after capping. */
    memcpy(q.data, &p, sizeof(p));
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_ARGUMENT);
    p.cap_index = 1u;
    /* Match the WLM's absolute High mapping from either stock row. */
    for (uint32_t i = 0; i < p.index_count; ++i) {
        p.lease_map[p.tier][i] = 2u;
        p.open_lease_map[p.tier][i] = 8u;
    }
    for (unsigned which = 0; which < 8; ++which) {
        FxZ63NrawPolicySet bad = p;
        switch (which) {
        case 0: bad.open_usable_bytes++; break;
        case 1: bad.factor10[8] = 10u; break;
        case 2: bad.factor_den *= 2u; break;
        case 3: bad.bytes_align = 1u; break;
        case 4: bad.row_pair--; break;
        case 5: bad.row_norm_index = 2u; break;
        case 6: bad.row_den++; break;
        case 7: bad.open_width_max = 6059u; break;
        }
        memcpy(q.data, &bad, sizeof(bad));
        assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_ARGUMENT);
        assert(!fxi_nraw_open_ready());
    }
    memcpy(q.data, &p, sizeof(p));
    g_rec_phase = FX_Z63_RECORDING_PREPARE;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_BUSY);
    g_rec_phase = FX_Z63_RECORDING_IDLE;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);

    assert(fxi_nraw_open_ready());
    v = 10u; memcpy(req, &v, 4u);
    v = 6060u | (4040u << 16); memcpy(req + 0x1au, &v, 4u);
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(g_nraw_stock_index == 1u);
    memcpy(&got_idx, req + Z63_NRAW_REQUEST_FACTOR, 4u);
    memcpy(&got_budget, req + Z63_NRAW_REQUEST_BUDGET, 4u);
    assert(got_idx == 2u && got_budget == 1000u);
    q.arg[2] = FX_Z63_NRAW_STATUS;
    q.bytes = 0u;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.source_index == 2u && st.last_index == 1u && st.capped == 1u);
    assert(st.last_dims == v && st.last_bytes == 6120960u);

    /* Secondary dimensions: the published open index fits at the lower bound. */
    memset(req + 0x30u, 0, 8u);
    req[0x80] = 1u;
    v = 4000u | (4040u << 16); memcpy(req + 0x78u, &v, 4u);
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(g_nraw_stock_index == 8u);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.last_index == 8u && !st.capped);

    /* C2.01's table only has stock dimensions, even under a live 6K plan. */
    set_row_pair(4u, 6060u, 3410u, 4000u, 1000u);
    v = 6060u | (3410u << 16); memcpy(req + 0x78u, &v, 4u);
    uint32_t source = 7u; memcpy(req + Z63_NRAW_REQUEST_FACTOR, &source, 4u);
    g_plan_kind = FX_Z63_OG_KIND_6K;
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(g_nraw_stock_index == 2u);
    assert(fx_z63_r3d_nraw_row_bps(4u, 4000u) == 4000u);
    g_slots_ok = 1;
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(g_nraw_stock_dims == (6060u | (4040u << 16)));
    assert(g_nraw_stock_index == 1u && !memcmp(req + 0x78u, &v, sizeof(v)));
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.source_index == 7u && st.last_index == 1u && st.capped == 1u);
    assert(st.last_dims == (6060u | (4040u << 16)) && st.last_bytes == 6120960u);
    assert(fx_z63_r3d_nraw_row_bps(4u, 4000u) == 2000u);
    assert(fx_z63_r3d_nraw_row_bps(27u, 1000u) == 2000u);
    source = 1u; memcpy(req + Z63_NRAW_REQUEST_FACTOR, &source, 4u);
    req[0x30u] = 1u; memcpy(req + 0x1au, &v, 4u);
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(g_nraw_stock_index == 1u && g_nraw_stock_dims == (6060u | (4040u << 16)));
    assert(!memcmp(req + 0x1au, &v, sizeof(v)));
    req[0x30u] = 0u;
    source = 7u; memcpy(req + Z63_NRAW_REQUEST_FACTOR, &source, 4u);
    g_file_type = 5u;
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(g_nraw_stock_index == 2u);
    g_file_type = 6u;
    g_plan_kind = FX_Z63_OG_KIND_4K;
    assert(fx_z63_r3d_nraw_row_bps(4u, 4000u) == 4000u);
    q.arg[2] = FX_Z63_NRAW_CLEAR;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner1, 100u, &q, &a) == FX_OK);
    (void)fx_z63_nraw_budget((uintptr_t)req, 0,0,0,0,0,0,0);
    assert(!fxi_nraw_open_ready() && g_nraw_stock_index == 7u);
    assert(fx_z63_r3d_nraw_row_bps(27u, 1000u) == 1000u);

    /* Wrong owner detach refused, right owner detaches */
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_DETACH, &owner2, 200u, 0, 0) == FX_STALE);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_DETACH, &owner1, 100u, 0, 0) == FX_OK);
    printf("PASS nraw_tier\n");
}

static FxZ63NrawStatus nraw_read_menu(FxPlatformOwner *owner, uint32_t picked)
{
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    FxZ63NrawStatus status;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, owner, 301u, &q, &a) == FX_OK);
    assert(a.bytes == sizeof status && a.value[3] == FX_Z63_NRAW_MENU_V1 && a.value[2] == picked);
    memcpy(&status, a.data, sizeof status);
    return status;
}

static void start_mid_pick(void)
{
    ++g_rec_session;
    g_rec_phase = FX_Z63_RECORDING_PREPARE;
    assert(fx_z63_r3d_nraw_row_bps(0u, 4000u) == 2000u);
}

static void test_nraw_native_menu(void)
{
    FxPlatformOwner owner = {.owner = 7u, .generation = 8u, .capabilities = FX_SDK_BINDING};
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    FxZ63NrawPolicySet p;
    g_plan_kind = 0u;
    g_file_type = 6u;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_ATTACH, &owner, 301u, 0, 0) == FX_OK);
    uint32_t revision = nraw_read_menu(&owner, 0u).revision;
    fill_nraw_policy(&p, FX_Z63_NRAW_TIER_FINE, revision);
    q.arg[2] = FX_Z63_NRAW_MENU_BIND;
    q.bytes = sizeof p - 1u;
    memcpy(q.data, &p, sizeof p);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_ARGUMENT);
    q.bytes++;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 302u, &q, &a) == FX_STALE);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_OK);
    assert(!a.bytes && !nraw_read_menu(&owner, 0u).active);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_STATE);
    q.arg[2] = FX_Z63_NRAW_SET;
    p.lease_map[0][2] = 1u;
    memcpy(q.data, &p, sizeof p);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_ARGUMENT);
    p.lease_map[0][2] = 2u;
    memcpy(q.data, &p, sizeof p);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_OK);
    ++revision;
    assert(nraw_read_menu(&owner, 0u).tier == FX_Z63_NRAW_TIER_FINE);
    assert(!fx_z63_video_menu_nraw(7u, 9u, 1u) && !fx_z63_video_menu_nraw(7u, 8u, 5u));
    g_master_on = 0;
    assert(!fx_z63_video_menu_nraw(7u, 8u, 4u));
    g_master_on = 1;
    assert(fx_z63_video_menu_nraw(7u, 8u, 2u));
    ++revision;
    /* A delayed click has already observed idle when the first row starts. */
    for (unsigned i = 0u; i < 3u; ++i) {
        g_start_after_phase = start_mid_pick;
        assert(!fx_z63_video_menu_nraw(7u, 8u, 4u));
        assert(g_rec_phase == FX_Z63_RECORDING_PREPARE && !g_start_after_phase);
        assert(nraw_read_menu(&owner, 2u).revision == revision);
        g_rec_phase = FX_Z63_RECORDING_ACTIVE;
        assert(!fx_z63_video_menu_nraw(7u, 8u, 3u));
        assert(fx_z63_r3d_nraw_row_bps(0u, 4000u) == 2000u);
        g_rec_phase = FX_Z63_RECORDING_IDLE;
    }
    for (uint32_t pick = 1u; pick <= 4u; ++pick) {
        assert(fx_z63_video_menu_nraw(7u, 8u, pick));
        FxZ63NrawStatus status = nraw_read_menu(&owner, pick);
        assert(status.revision == ++revision);
        assert(status.tier == (pick == 2u ? FX_Z63_NRAW_TIER_FINE :
                               pick == 4u ? FX_Z63_NRAW_TIER_BASIC : FX_Z63_NRAW_NONE));
    }
    p.expected_revision = revision;
    memcpy(q.data, &p, sizeof p);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_STALE);
    q.bytes = 0u;
    q.arg[2] = FX_Z63_NRAW_CLEAR;
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_CALL, &owner, 301u, &q, &a) == FX_OK);
    assert(!nraw_read_menu(&owner, 0u).active);
    assert(fx_z63_video_menu_nraw(7u, 8u, 4u));
    assert(nraw_read_menu(&owner, 4u).tier == FX_Z63_NRAW_TIER_BASIC);
    assert(fx_z63_nraw_tier_service.shared(FX_RESOURCE_DETACH, &owner, 301u, 0, 0) == FX_OK);
    puts("PASS nraw native menu and prepare interleavings");
}

static FxResult enable_r3d(FxPlatformOwner *owner)
{
    FxServiceRequest q = {0};
    FxServiceReply a;
    FxZ63R3dNeStatus st;
    assert(fx_z63_r3d_ne_service.call(owner, FX_Z63_R3D_NE_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    FxZ63R3dNeSet set = {st.revision, 1u, FX_Z63_R3D_NE_FILE_TYPE_NEV, 0u};
    q.bytes = sizeof(set);
    memcpy(q.data, &set, sizeof(set));
    return fx_z63_r3d_ne_service.call(owner, FX_Z63_R3D_NE_SET, &q, &a);
}

static void test_r3d_ne(void)
{
    FxPlatformOwner owner = {.owner = 42u, .generation = 1u, .capabilities = FX_SDK_BINDING};
    FxServiceRequest q;
    FxServiceReply a;
    FxZ63R3dNeStatus st;
    FxZ63R3dNeSet set;
    g_file_type = 6u;
    g_ready = 0;
    assert(enable_r3d(&owner) == FX_INTERRUPTED);
    g_ready = 1;
    g_prepare = Z63_R3D_PREPARE_STOCK;
    assert(enable_r3d(&owner) == FX_CAPABILITY);
    assert(fx_z63_r3d_ne_site_intact(Z63_R3D_PREPARE_SITE, g_prepare));
    g_prepare = 0x14000001u;
    g_describe = 0x14000001u;
    assert(enable_r3d(&owner) == FX_CAPABILITY);
    g_describe = 0x94000001u;
    g_create = Z63_R3D_CREATE_STOCK;
    assert(enable_r3d(&owner) == FX_CAPABILITY);
    g_create = 0x94000001u;
    g_split = Z63_R3D_SPLIT_STOCK;
    assert(enable_r3d(&owner) == FX_CAPABILITY);
    g_split = 0x94000001u;
    g_rec_phase = FX_Z63_RECORDING_PREPARE;
    assert(enable_r3d(&owner) == FX_BUSY);
    g_rec_phase = FX_Z63_RECORDING_IDLE;
    assert(!g_selector_writes && !fx_z63_r3d_ne_selected());
    memset(&q, 0, sizeof(q));
    memset(&a, 0, sizeof(a));
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_STATUS, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(st));
    memcpy(&st, a.data, sizeof(st));
    assert(st.state == (uint32_t)FX_Z63_R3D_STOCK && st.enabled == 0u &&
           st.mode_id == FX_Z63_R3D_NE_FILE_TYPE_NRAW &&
           (st.flags & FX_Z63_R3D_NE_FLAG_READY));

    /* Reject bad SET arguments */
    set = (FxZ63R3dNeSet){.expected_revision = st.revision, .enabled = 1u, .mode_selector = 6u, .flags = 0u};
    q.bytes = sizeof(set);
    memcpy(q.data, &set, sizeof(set));
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_SET, &q, &a) == FX_ARGUMENT);

    set.mode_selector = 7u;
    set.flags = 1u;
    memcpy(q.data, &set, sizeof(set));
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_SET, &q, &a) == FX_ARGUMENT);
    set.flags = 0u;
    memcpy(q.data, &set, sizeof(set));
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_SET, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.state == FX_Z63_R3D_ARMED && st.enabled && st.mode_id == 6u && st.revision == 1u);
    assert(!g_selector_writes && fx_z63_r3d_ne_selected());
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_SET, &q, &a) == FX_STALE);
    q.bytes = 0u;
    g_describe = Z63_R3D_DESCRIBE_STOCK;
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(!st.enabled && !(st.flags & FX_Z63_R3D_NE_FLAG_READY));
    g_describe = 0x94000001u;

    /* A new binding generation cannot adopt the old generation's writer. */
    FxPlatformOwner next = {.owner = owner.owner, .generation = owner.generation + 1u};
    q.bytes = 0u;
    assert(fx_z63_r3d_ne_service.call(&next, FX_Z63_R3D_NE_CLEAR, &q, &a) == FX_BUSY);
    assert(g_file_type == 6u && fx_z63_r3d_ne_state() == FX_Z63_R3D_ARMED);

    /* Busy blocks CLEAR */
    g_rec_phase = FX_Z63_RECORDING_ACTIVE;
    q.bytes = 0u;
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_CLEAR, &q, &a) == FX_BUSY);
    g_rec_phase = FX_Z63_RECORDING_IDLE;

    /* CLEAR releases both selector and writer; a later STOP has no lease. */
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_CLEAR, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(g_file_type == FX_Z63_R3D_NE_FILE_TYPE_NRAW);
    assert(st.state == FX_Z63_R3D_STOCK && !st.enabled && st.mode_id == g_file_type && st.revision == 2u);
    g_file_type = 4u;
    g_rec_phase = FX_Z63_RECORDING_ACTIVE;
    fx_z63_r3d_ne_service.stop();
    g_rec_phase = FX_Z63_RECORDING_IDLE;
    fx_z63_r3d_ne_tick();
    fx_z63_r3d_ne_service.stop();
    assert(g_file_type == 4u && g_selector_writes == 0);

    /* A busy detach survives loss of the binding and master switch. */
    g_file_type = 2u;
    assert(enable_r3d(&owner) == FX_OK);
    assert(enable_r3d(&owner) == FX_OK && g_selector_writes == 1);
    g_rec_phase = FX_Z63_RECORDING_PREPARE;
    fx_z63_r3d_ne_service.stop();
    g_master_on = 0;
    g_rec_phase = FX_Z63_RECORDING_FINISHING;
    fx_z63_r3d_ne_tick();
    assert(g_file_type == 6u && fx_z63_r3d_ne_state() == FX_Z63_R3D_ARMED);
    g_rec_phase = FX_Z63_RECORDING_IDLE;
    fx_z63_r3d_ne_tick();
    fx_z63_r3d_ne_tick();
    assert(g_file_type == 2u && g_selector_writes == 2 && fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    g_master_on = 1;

    /* The user can change the format before the first idle tick. */
    assert(enable_r3d(&owner) == FX_OK);
    g_rec_phase = FX_Z63_RECORDING_ACTIVE;
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_CLEAR, &q, &a) == FX_BUSY);
    g_file_type = 4u;
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_STATUS, &q, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.state == FX_Z63_R3D_ARMED && !st.enabled && st.mode_id == g_file_type);
    g_rec_phase = FX_Z63_RECORDING_IDLE;
    fx_z63_r3d_ne_tick();
    assert(g_file_type == 4u && g_selector_writes == 3 && fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);

    /* Failed SET leaves no stale backup; failed undo must not drop a live writer. */
    g_file_type_set_ok = 0;
    assert(enable_r3d(&owner) == FX_IO);
    assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
    g_file_type_set_ok = 1;
    g_file_type = 1u;
    assert(enable_r3d(&owner) == FX_OK);
    g_file_type_set_ok = 0;
    fx_z63_r3d_ne_service.stop();
    assert(g_file_type == 6u && fx_z63_r3d_ne_state() == FX_Z63_R3D_ARMED);
    g_file_type_set_ok = 1;
    fx_z63_r3d_ne_tick();
    assert(g_file_type == 1u && fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);

    /* An unconfirmed switch has to restore the original selection. */
    g_drop_readback = 1;
    assert(enable_r3d(&owner) == FX_IO && !fx_z63_r3d_ne_selected() && g_file_type == 1u);
    g_file_type_get_ok = 0;
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_STATUS, &q, &a) == FX_IO);
    g_file_type_get_ok = 1;
    for (uint32_t i = 0; i < 6u; ++i) {
        g_file_type = i;
        assert(enable_r3d(&owner) == FX_OK && g_file_type == 6u && fx_z63_r3d_ne_selected());
        fx_z63_r3d_ne_service.stop();
        assert(g_file_type == i && !fx_z63_r3d_ne_selected());
    }
    /* A stock selection of RAW (6 -> 6) wins over the previous MOV type. */
    assert(enable_r3d(&owner) == FX_OK);
    fx_z63_r3d_ne_stock_selected();
    assert(!fx_z63_r3d_ne_selected());
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_CLEAR, &q, &a) == FX_OK);
    fx_z63_r3d_ne_service.stop();
    assert(g_file_type == 6u);
    g_file_type = 7u;
    int writes = g_selector_writes;
    assert(fx_z63_r3d_ne_service.call(&owner, FX_Z63_R3D_NE_CLEAR, &q, &a) == FX_OK);
    assert(enable_r3d(&owner) == FX_STATE);
    assert(g_file_type == 7u && g_selector_writes == writes);
    printf("PASS r3d_ne\n");
}

int main(void)
{
    test_nraw_tier();
    test_nraw_native_menu();
    test_r3d_ne();
    return 0;
}
'''


def _tool(name: str, fallback: Path) -> str | None:
    found = shutil.which(name)
    if found:
        return found
    return str(fallback) if fallback.exists() else None


class NrawTierAndR3dNeTests(unittest.TestCase):
    def test_r_arch_11_and_pie_jump_rules(self) -> None:
        raw_addr = re.compile(r'\b0x(?:4[0-9a-fA-F]{7}|a0[0-9a-fA-F]{7})\b')
        for rel in ('nraw_tier.c', 'nraw_tier_ops.c', 'nraw_tier_internal.h',
                    'nraw_tier_gates.S', 'r3d_ne.c', 'r3d_ne_writer.c',
                    'r3d_ne_gates.S', 'r3d_ne_internal.h'):
            text = (MS / rel).read_text(encoding='utf-8')
            hits = raw_addr.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {rel}: {hits}')
        gates = (MS / 'nraw_tier_gates.S').read_text(encoding='utf-8')
        self.assertIn('PIE_JUMP', gates)
        self.assertIn('.quad', gates)
        self.assertNotIn('.data.rel.ro', gates)

    def test_plugin_abi_header_alignment(self) -> None:
        if NRAW_PLUGIN_ABI.exists():
            local_nraw = (MS / 'port_abi/port_nraw_tier.h').read_text(encoding='utf-8')
            for needle in (
                'FX_Z63_NRAW_BINDING "camera.video.codec_nraw"',
                'FX_Z63_NRAW_VERSION 2u',
                'FX_Z63_NRAW_MAP_INDICES 9u',
                'FX_Z63_NRAW_TIER_COUNT 4u',
                'FX_Z63_NRAW_STATUS = 0u',
                'FX_Z63_NRAW_SET = 1u',
                'FX_Z63_NRAW_CLEAR = 2u',
                'sizeof(FxZ63NrawPolicySet) == 396u',
                'sizeof(FxZ63NrawStatus) == 72u',
            ):
                self.assertIn(needle, local_nraw)
        if R3D_PLUGIN_ABI.exists():
            local_r3d = (MS / 'port_abi/port_r3d_ne.h').read_text(encoding='utf-8')
            for needle in (
                'FX_Z63_R3D_NE_BINDING        "camera.video.r3d_ne"',
                'FX_Z63_R3D_NE_VERSION        1u',
                'FX_Z63_R3D_NE_FILE_TYPE_NRAW 6u',
                'FX_Z63_R3D_NE_FILE_TYPE_NEV  7u',
                'FX_Z63_R3D_NE_STATUS = 0u',
                'FX_Z63_R3D_NE_SET = 1u',
                'FX_Z63_R3D_NE_CLEAR = 2u',
                'sizeof(FxZ63R3dNeSet) == 16u',
                'sizeof(FxZ63R3dNeStatus) == 24u',
            ):
                self.assertIn(needle, local_r3d)

    def test_aarch64_pie_freestanding_compile_and_symbols(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        nm = _tool('llvm-nm', NM_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            objs = []
            for rel, is_c in (
                ('nraw_tier.c', True),
                ('nraw_tier_ops.c', True),
                ('nraw_tier_gates.S', False),
                ('r3d_ne.c', True),
                ('r3d_ne_writer.c', True),
                ('r3d_ne_gates.S', False),
            ):
                out = Path(tmp) / f'{Path(rel).name}.o'
                flags = [
                    '-target', 'aarch64-none-elf',
                    '-fPIE', '-ffreestanding', '-DFX_FREESTANDING',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                ]
                if is_c:
                    flags += ['-std=c11', '-fno-builtin', '-mgeneral-regs-only',
                              '-Wconversion', '-Wshadow']
                cmd = [cc, *flags, *(f'-I{p}' for p in MS_INCLUDES), '-c', str(MS / rel), '-o', str(out)]
                res = subprocess.run(cmd, capture_output=True, text=True)
                self.assertEqual(res.returncode, 0, f'{rel} failed:\n{res.stderr}')
                objs.append(out)
            if nm:
                syms = subprocess.run([nm, '--defined-only', *(str(o) for o in objs)],
                                      capture_output=True, text=True, check=True).stdout
                for sym in (
                    'fx_z63_nraw_tier_service',
                    'fx_z63_nraw_budget',
                    'fx_z63_r3d_nraw_row_bps',
                    'fx_z63_nraw_routes_check',
                    'fx_z63_nraw_reset',
                    'fx_z63_nraw_budget_gate',
                    'fx_z63_nraw_row_store_gate',
                    'fx_z63_nraw_stock_row_word',
                    'fx_z63_r3d_ne_service',
                    'fx_z63_r3d_ne_site_intact',
                    'fx_z63_r3d_ne_state',
                    'fx_z63_r3d_ne_selected',
                    'fx_z63_r3d_ne_stock_selected',
                    'fx_z63_r3d_prepare_gate',
                    'fx_z63_r3d_describe',
                    'fx_z63_r3d_create_path',
                    'fx_z63_r3d_split_path',
                    'fx_z63_r3d_ne_tick',
                ):
                    self.assertIn(f' {sym}', syms, f'missing exported symbol {sym}')

    def test_host_nraw_tier_and_r3d_ne(self) -> None:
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
                str(MS / 'nraw_tier.c'),
                str(MS / 'nraw_tier_ops.c'),
                str(MS / 'r3d_ne.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'host compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'host test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS nraw_tier', run.stdout)
            self.assertIn('PASS r3d_ne', run.stdout)


if __name__ == '__main__':
    unittest.main()
