"""Host unit tests for camera.ai.model v1 (FxZ63ModuleService).

Covers:
  - Wire ABI sizes/constants match M6GA-Plugins fenestra_z63_sdk.h
  - Master-switch gating (fail-closed FX_INTERRUPTED)
  - R-ARCH-11 compliance (zero raw firmware hex addresses in ai_model.c)
  - STATUS / DETECT / APPLY / RESTORE / RESTORE_ALL / PUBLISH state machine
  - Z8M1 header, CRC32, cmd-head, extra-bytes, path traversal, variant checks
  - Short-read rollback during APPLY write phase
  - Mutex busy retry & lock release, stop() auto-restore of applied slots
  - Seek failure reopen fallback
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
PLUGIN_SDK = Path(
    os.path.join(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')), 'ai_model_switch', 'include', 'fenestra_z63_sdk.h')
)
RAW_ADDR_RE = re.compile(r'\b0x(?:40[0-9a-fA-F]{6}|42[0-9a-fA-F]{6}|a0[0-9a-fA-F]{7})(?:[uUlL]*)\b', re.I)

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "port_ai_model.h"

extern const FxZ63ModuleService fx_z63_ai_model_service;
void fx_z63_ai_model_tick(void);

static int g_master_on = 1;
int fx_z63_port_master_on(void) { return g_master_on; }

/* Simulated IPU address space */
#define SIM_LOAD_CNT   UINT64_C(0x10000000)
#define SIM_POOL_PTR   UINT64_C(0x10000008)
#define SIM_DESC_PTR   UINT64_C(0x10000010)
#define SIM_POOL_BASE  UINT64_C(0x20000000)
#define SIM_POOL_BYTES UINT32_C(0x00100000)
#define SIM_DESC_VA    (SIM_POOL_BASE + 0x00001000u)
#define SIM_TBL_VA     (SIM_POOL_BASE + 0x00002000u)
#define SIM_PCNNP_OFF  UINT32_C(0x00010000)
#define SIM_LAYOUT_END UINT32_C(0x00080000)

#define SIM_ROM700     UINT64_C(0x30000000)
#define SIM_ROM744     UINT64_C(0x30010000)
#define SIM_SLOT_HOFF  UINT32_C(0x40)
#define SIM_SLOT_PLEN  UINT32_C(0x200)
#define SIM_SLOT_SPAN  UINT32_C(0x1000)
#define SIM_SLOT700_VA (SIM_POOL_BASE + SIM_PCNNP_OFF + 0x0000u)
#define SIM_SLOT744_VA (SIM_POOL_BASE + SIM_PCNNP_OFF + 0x2000u)

static uint32_t g_load_cnt;
static uint64_t g_pool_ptr;
static uint64_t g_desc_ptr;
static uint8_t g_pool[SIM_POOL_BYTES];
static uint8_t g_rom700[SIM_SLOT_HOFF + SIM_SLOT_PLEN];
static uint8_t g_rom744[SIM_SLOT_HOFF + SIM_SLOT_PLEN];

static int g_view_fail;
static int g_mtx_locked;
static int g_mtx_busy;
static int g_clean_calls;
static int g_sleep_calls;
static int g_seek_fail;
static int g_short_read_on_second_pass;
static int g_in_second_pass;

static uint8_t g_file_buf[4096];
static uint32_t g_file_len;
static uint32_t g_file_pos;
static int g_file_open_cnt;
static int g_file_close_cnt;
static int g_ready = 1, g_changed;
static char g_drive;
int fx_z63_app_ready(void) { return g_ready; }

static uint32_t sim_crc32(uint32_t crc, const uint8_t *buf, uint32_t len) {
    static const uint32_t nibble[16] = {
        0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
        0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
        0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
        0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
    };
    uint32_t c = crc ^ ~UINT32_C(0);
    for (uint32_t i = 0u; i < len; ++i) {
        c ^= buf[i];
        c = (c >> 4) ^ nibble[c & 0x0Fu];
        c = (c >> 4) ^ nibble[c & 0x0Fu];
    }
    return c ^ ~UINT32_C(0);
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)v);
    wr32(p + 4, (uint32_t)(v >> 32));
}

static uint8_t *map_va(uint64_t va, uint64_t bytes) {
    if (g_view_fail) return 0;
    if (va == SIM_LOAD_CNT && bytes <= 4u) return (uint8_t *)&g_load_cnt;
    if (va == SIM_POOL_PTR && bytes <= 8u) return (uint8_t *)&g_pool_ptr;
    if (va == SIM_DESC_PTR && bytes <= 8u) return (uint8_t *)&g_desc_ptr;
    if (va >= SIM_POOL_BASE && va <= SIM_POOL_BASE + SIM_POOL_BYTES &&
        bytes <= SIM_POOL_BASE + SIM_POOL_BYTES - va)
        return g_pool + (va - SIM_POOL_BASE);
    if (va >= SIM_ROM700 && va <= SIM_ROM700 + sizeof(g_rom700) &&
        bytes <= SIM_ROM700 + sizeof(g_rom700) - va)
        return g_rom700 + (va - SIM_ROM700);
    if (va >= SIM_ROM744 && va <= SIM_ROM744 + sizeof(g_rom744) &&
        bytes <= SIM_ROM744 + sizeof(g_rom744) - va)
        return g_rom744 + (va - SIM_ROM744);
    return 0;
}

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    return map_va(at, bytes);
}
uint64_t fx_test_ticks(void) { return 0u; }

static uint64_t op_read_u64(void *ctx, uint64_t va) {
    (void)ctx;
    uint8_t *p = map_va(va, 8u);
    assert(p);
    uint64_t v = 0u;
    memcpy(&v, p, 8u);
    return v;
}
static uint32_t op_read_u32(void *ctx, uint64_t va) {
    (void)ctx;
    uint8_t *p = map_va(va, 4u);
    assert(p);
    uint32_t v = 0u;
    memcpy(&v, p, 4u);
    return v;
}
static void op_read_bytes(void *ctx, uint64_t va, void *dst, uint32_t len) {
    (void)ctx;
    uint8_t *p = map_va(va, len);
    assert(p);
    memcpy(dst, p, len);
}
static void op_write_bytes(void *ctx, uint64_t va, const void *src, uint32_t len) {
    (void)ctx;
    uint8_t *p = map_va(va, len);
    assert(p);
    memcpy(p, src, len);
}
static void op_dcache_clean(void *ctx, uint64_t va, uint32_t len) {
    (void)ctx; (void)va; (void)len;
    ++g_clean_calls;
}
static int op_mtx_trylock(void *ctx) {
    (void)ctx;
    if (g_mtx_busy) return 0;
    assert(!g_mtx_locked);
    g_mtx_locked = 1;
    return 1;
}
static void op_mtx_unlock(void *ctx) {
    (void)ctx;
    assert(g_mtx_locked);
    g_mtx_locked = 0;
}
static void op_sleep_ms(void *ctx, uint32_t ms) {
    (void)ctx; (void)ms;
    ++g_sleep_calls;
}
static int op_fs_open(void *ctx, const char *path) {
    (void)ctx;
    assert(g_ready);
    g_drive = path[0];
    if (!path || !g_file_len) return -1;
    g_file_pos = 0u;
    ++g_file_open_cnt;
    return 7;
}
static int op_fs_seek_set(void *ctx, int fd, uint32_t off) {
    (void)ctx;
    if (fd != 7 || g_seek_fail || off > g_file_len) return -1;
    g_file_pos = off;
    g_in_second_pass = 1;
    return 0;
}
static int op_fs_read(void *ctx, int fd, void *buf, uint32_t len) {
    (void)ctx;
    if (fd != 7) return -1;
    if (g_short_read_on_second_pass && g_in_second_pass) {
        if (g_short_read_on_second_pass == 1) {
            g_short_read_on_second_pass = 2;
            uint32_t part = len > 64u ? 64u : len;
            memcpy(buf, g_file_buf + g_file_pos, part);
            g_file_pos += part;
            return (int)part;
        }
        return -1;
    }
    uint32_t avail = g_file_pos < g_file_len ? g_file_len - g_file_pos : 0u;
    uint32_t take = len < avail ? len : avail;
    if (take) {
        memcpy(buf, g_file_buf + g_file_pos, take);
        if (g_changed && g_in_second_pass) ((uint8_t *)buf)[take - 1u] ^= 1u;
        g_file_pos += take;
    }
    return (int)take;
}
static void op_fs_close(void *ctx, int fd) {
    (void)ctx;
    if (fd == 7) ++g_file_close_cnt;
}

static const FxZ63AiOps k_ops = {
    .pool_base_ptr_va = SIM_POOL_PTR,
    .desc_ptr_va      = SIM_DESC_PTR,
    .load_cnt_va      = SIM_LOAD_CNT,
    .pool_lo          = SIM_POOL_BASE,
    .pool_hi          = SIM_POOL_BASE + SIM_POOL_BYTES * 2u,
    .pool_bytes       = SIM_POOL_BYTES,
    .read_u64         = op_read_u64,
    .read_u32         = op_read_u32,
    .read_bytes       = op_read_bytes,
    .write_bytes      = op_write_bytes,
    .dcache_clean     = op_dcache_clean,
    .mtx_trylock      = op_mtx_trylock,
    .mtx_unlock       = op_mtx_unlock,
    .sleep_ms         = op_sleep_ms,
    .fs_open          = op_fs_open,
    .fs_seek_set      = op_fs_seek_set,
    .fs_read          = op_fs_read,
    .fs_close         = op_fs_close,
};

static void init_pcnnp(uint8_t *buf, uint32_t fill) {
    memset(buf, 0, SIM_SLOT_HOFF + SIM_SLOT_PLEN);
    memcpy(buf, "PCNNP\0\0", 8u);
    wr32(buf + 0x18u, SIM_SLOT_HOFF);
    wr32(buf + 0x20u, SIM_SLOT_PLEN);
    for (uint32_t i = 0u; i < SIM_SLOT_PLEN; ++i)
        buf[SIM_SLOT_HOFF + i] = (uint8_t)((fill + i) & 0xFFu);
}

static void init_sim(void) {
    g_master_on = 1;
    g_view_fail = 0;
    g_mtx_locked = 0;
    g_mtx_busy = 0;
    g_clean_calls = 0;
    g_sleep_calls = 0;
    g_seek_fail = 0;
    g_short_read_on_second_pass = 0;
    g_in_second_pass = 0;
    g_file_len = 0u;
    g_file_pos = 0u;
    g_file_open_cnt = 0;
    g_file_close_cnt = 0;

    memset(g_pool, 0, sizeof(g_pool));
    g_load_cnt = Z63_IPU_MIN_LOAD_COUNT;
    g_pool_ptr = SIM_POOL_BASE;
    g_desc_ptr = SIM_DESC_VA;

    uint8_t *desc = g_pool + (SIM_DESC_VA - SIM_POOL_BASE);
    wr64(desc + 0x78u, SIM_TBL_VA);
    wr32(desc + 0x80u, SIM_PCNNP_OFF);
    wr32(desc + 0x88u, Z63_IPU_MIN_ENTRIES);
    wr32(desc + 0x98u, SIM_LAYOUT_END);

    uint8_t *tbl = g_pool + (SIM_TBL_VA - SIM_POOL_BASE);
    wr32(tbl + 0u, 700u);
    wr32(tbl + 4u, 0u);
    wr32(tbl + 8u, 0x0000u);
    wr32(tbl + 12u, SIM_SLOT_SPAN);

    wr32(tbl + 16u, 744u);
    wr32(tbl + 20u, 0u);
    wr32(tbl + 24u, 0x2000u);
    wr32(tbl + 28u, SIM_SLOT_SPAN);

    init_pcnnp(g_rom700, 0x10u);
    init_pcnnp(g_rom744, 0x40u);
    memcpy(g_pool + (SIM_SLOT700_VA - SIM_POOL_BASE), g_rom700, sizeof(g_rom700));
    memcpy(g_pool + (SIM_SLOT744_VA - SIM_POOL_BASE), g_rom744, sizeof(g_rom744));

    fx_z63_ai_test_reset();
    fx_z63_ai_test_set_ops(&k_ops);
}

static uint32_t build_z8m1(const uint8_t *stock_payload, uint32_t version,
                           uint8_t custom_tag, uint32_t extra_bytes, int corrupt_hdr_crc) {
    uint8_t payload[SIM_SLOT_PLEN];
    memcpy(payload, stock_payload, Z63_IPU_CMD_HEAD_BYTES);
    for (uint32_t i = Z63_IPU_CMD_HEAD_BYTES; i < SIM_SLOT_PLEN; ++i)
        payload[i] = (uint8_t)((custom_tag + i) & 0xFFu);
    uint32_t pcrc = sim_crc32(0u, payload, SIM_SLOT_PLEN);

    memset(g_file_buf, 0, sizeof(g_file_buf));
    wr32(g_file_buf + 0x00u, Z63_IPU_Z8M1_MAGIC);
    wr32(g_file_buf + 0x04u, Z63_IPU_Z8M1_VERSION);
    wr32(g_file_buf + 0x10u, SIM_SLOT_PLEN);
    wr32(g_file_buf + 0x14u, pcrc);
    wr32(g_file_buf + 0x1Cu, SIM_SLOT_HOFF);
    wr32(g_file_buf + 0x20u, version);
    uint32_t hcrc = sim_crc32(0u, g_file_buf, 0x3Cu);
    if (corrupt_hdr_crc) hcrc ^= 1u;
    wr32(g_file_buf + 0x3Cu, hcrc);
    memcpy(g_file_buf + Z63_IPU_Z8M1_HDR_BYTES, payload, SIM_SLOT_PLEN);
    g_file_len = Z63_IPU_Z8M1_HDR_BYTES + SIM_SLOT_PLEN + extra_bytes;
    g_file_pos = 0u;
    g_in_second_pass = 0;
    return pcrc;
}

static FxResult call_ai(uint32_t op, const void *data, uint32_t bytes, FxServiceReply *reply) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceRequest q;
    memset(&q, 0, sizeof(q));
    memset(reply, 0, sizeof(*reply));
    q.arg[2] = op;
    q.bytes = bytes;
    if (data && bytes) memcpy(q.data, data, bytes);
    return fx_z63_ai_model_service.call(&own, op, &q, reply);
}

int main(void) {
    FxServiceReply a;

    /* ABI size checks */
    assert(sizeof(FxZ63AiSpec) == 48u);
    assert(sizeof(FxZ63AiApply) == 128u);
    assert(sizeof(FxZ63AiRestoreAll) == 248u);
    assert(sizeof(FxZ63AiMirror) == 40u);
    assert(sizeof(FxZ63AiStatus) == 32u);

    init_sim();
    FxZ63AiSpec spec700 = {
        .stock_va = SIM_ROM700, .slot = FX_Z63_AI_SLOT_PEOPLE, .model_id = 700u,
        .hoff = SIM_SLOT_HOFF, .plen = SIM_SLOT_PLEN,
        .stock_crc = sim_crc32(0u, g_rom700 + SIM_SLOT_HOFF, SIM_SLOT_PLEN),
    };
    FxZ63AiSpec spec744 = {
        .stock_va = SIM_ROM744, .slot = FX_Z63_AI_SLOT_BIRD, .model_id = 744u,
        .hoff = SIM_SLOT_HOFF, .plen = SIM_SLOT_PLEN,
        .stock_crc = sim_crc32(0u, g_rom744 + SIM_SLOT_HOFF, SIM_SLOT_PLEN),
    };

    /* 1. Master switch fail-closed */
    g_master_on = 0;
    assert(call_ai(FX_Z63_AI_STATUS, 0, 0u, &a) == FX_INTERRUPTED);
    g_master_on = 1;

    /* 2. STATUS */
    assert(call_ai(FX_Z63_AI_STATUS, 0, 4u, &a) == FX_ARGUMENT);
    assert(call_ai(FX_Z63_AI_STATUS, 0, 0u, &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63AiStatus));
    FxZ63AiStatus st;
    memcpy(&st, a.data, sizeof(st));
    assert(st.pool_id == Z63_IPU_MIN_LOAD_COUNT);
    assert(st.pool_bytes == SIM_POOL_BYTES);
    assert(st.used_bytes == SIM_LAYOUT_END);
    assert(st.active_slot == UINT32_MAX);

    /* 3. DETECT stock */
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_STOCK);
    assert((uint32_t)a.value[1] == spec744.stock_crc);

    /* 4. Spec overflow check */
    FxZ63AiSpec bad_spec = spec744;
    bad_spec.hoff = 0xFFFFFFF0u;
    bad_spec.plen = 0x20u;
    assert(call_ai(FX_Z63_AI_DETECT, &bad_spec, sizeof(bad_spec), &a) == FX_ARGUMENT);

    /* 5. APPLY validation failures (path traversal, wrong prefix, bad variant, reserved) */
    uint32_t pcrc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xA0u, 0u, 0);
    FxZ63AiApply req;
    memset(&req, 0, sizeof(req));
    req.spec = spec744;
    req.variant = FX_Z63_AI_VARIANT_BIRD_V4;
    req.version = 4u;
    req.spec.v4_crc = req.payload_crc = pcrc;

    strcpy(req.path, "A:\\FENESTRA\\MODELS\\..\\evil.bin");
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    strcpy(req.path, "A:\\FENESTRA\\MODELS\\P744_V4.BIN");
    req.path[0] = 'C';
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    strcpy(req.path, "B:\\FENESTRA\\MODELS\\x\\P744_V4.BIN");
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    strcpy(req.path, "B:\\FENESTRA\\MODELS\\P744_V4.TXT");
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    strcpy(req.path, "A:\\FENESTRA\\MODELS\\");
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    strcpy(req.path, "A:\\FENESTRA\\MODELS\\P744_V4.BIN");
    req.reserved = 1u;
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    req.reserved = 0u;
    req.variant = FX_Z63_AI_VARIANT_OPT; /* invalid for bird slot */
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);
    req.variant = FX_Z63_AI_VARIANT_STOCK; /* cannot apply stock */
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_ARGUMENT);

    /* 6. APPLY header CRC / extra bytes / cmd mismatch */
    req.variant = FX_Z63_AI_VARIANT_BIRD_V4;
    g_ready = 0;
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_STATE);
    assert(!g_file_open_cnt);
    g_ready = 1;
    req.spec.v4_crc ^= 1u;
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_CAPABILITY);
    req.spec.v4_crc ^= 1u;
    build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xA0u, 0u, 1);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_CAPABILITY);
    assert(!g_mtx_locked);

    build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xA0u, 8u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_CAPABILITY);

    uint8_t bad_cmd[SIM_SLOT_PLEN];
    memcpy(bad_cmd, g_rom744 + SIM_SLOT_HOFF, SIM_SLOT_PLEN);
    bad_cmd[0] ^= 0xFFu;
    req.spec.v4_crc = req.payload_crc = build_z8m1(bad_cmd, 4u, 0xA0u, 0u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_CAPABILITY);

    /* 7. APPLY busy mutex */
    req.spec.v4_crc = req.payload_crc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xA0u, 0u, 0);
    g_mtx_busy = 1;
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_BUSY);
    assert(g_sleep_calls == Z63_IPU_LOCK_RETRIES);
    g_mtx_busy = 0;

    /* 8. APPLY success + seek-fail reopen fallback */
    assert(g_drive == 'A');
    req.spec.stock_crc ^= 1u;
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_CAPABILITY);
    req.spec.stock_crc ^= 1u;
    strcpy(req.path, "B:\\FENESTRA\\MODELS\\P744_V4.BIN");
    g_seek_fail = 1;
    int opens_before = g_file_open_cnt;
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_OK);
    assert(g_file_open_cnt == opens_before + 2);
    assert(g_drive == 'B');
    assert(g_file_open_cnt == g_file_close_cnt);
    assert(!g_mtx_locked);
    assert(g_clean_calls > 0);
    g_seek_fail = 0;

    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_CUSTOM);
    assert((uint32_t)a.value[1] == req.payload_crc);

    assert(call_ai(FX_Z63_AI_STATUS, 0, 0u, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.active_slot == FX_Z63_AI_SLOT_BIRD);

    /* 9. Short read on second pass rolls back slot to stock */
    g_short_read_on_second_pass = 1;
    req.spec.v4_crc = req.payload_crc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xB0u, 0u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_IO);
    assert(!g_mtx_locked);
    g_short_read_on_second_pass = 0;
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_STOCK);
    assert(call_ai(FX_Z63_AI_STATUS, 0, 0u, &a) == FX_OK);
    memcpy(&st, a.data, sizeof(st));
    assert(st.active_slot == UINT32_MAX);

    /* A second read may see a different card or file with identical length. */
    g_changed = 1;
    req.payload_crc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xB0u, 0u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_CAPABILITY);
    g_changed = 0;
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_STOCK);

    /* 10. APPLY then stop() automatically restores applied slot */
    req.spec.v4_crc = req.payload_crc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xC0u, 0u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_OK);
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_CUSTOM);
    fx_z63_ai_model_service.stop();
    assert(!g_mtx_locked);
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_STOCK);

    /* 10b. stop() keeps rollback intent across IPU mutex busy and master-off, tick finishes it */
    req.spec.v4_crc = req.payload_crc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xE0u, 0u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_OK);
    g_mtx_busy = 1;
    fx_z63_ai_model_service.stop();
    fx_z63_ai_model_tick();
    g_master_on = 0;
    fx_z63_ai_model_tick();
    g_master_on = 1;
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_CUSTOM);
    g_mtx_busy = 0;
    g_master_on = 0; /* master-off must not block hardware rollback */
    fx_z63_ai_model_tick();
    g_master_on = 1;
    assert(!g_mtx_locked);
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_STOCK);
    /* Once rollback completed, tick is a no-op. */
    fx_z63_ai_model_service.stop();
    fx_z63_ai_model_tick();

    /* 11. RESTORE_ALL + RESTORE NOT_READY semantics */
    req.spec.v4_crc = req.payload_crc = build_z8m1(g_rom744 + SIM_SLOT_HOFF, 4u, 0xD0u, 0u, 0);
    assert(call_ai(FX_Z63_AI_APPLY, &req, sizeof(req), &a) == FX_OK);
    FxZ63AiRestoreAll rall;
    memset(&rall, 0, sizeof(rall));
    rall.count = 2u;
    rall.specs[0] = spec700;
    rall.specs[1] = spec744;
    g_view_fail = 1;
    assert(call_ai(FX_Z63_AI_RESTORE_ALL, &rall, 8u + 2u * sizeof(FxZ63AiSpec), &a) != FX_OK);
    g_view_fail = 0;
    assert(call_ai(FX_Z63_AI_RESTORE_ALL, &rall, 8u + 2u * sizeof(FxZ63AiSpec), &a) == FX_OK);
    assert(call_ai(FX_Z63_AI_DETECT, &spec744, sizeof(spec744), &a) == FX_OK);
    assert((int32_t)(uint32_t)a.value[0] == Z63_IPU_STATE_STOCK);

    g_load_cnt = 1u;
    assert(call_ai(FX_Z63_AI_RESTORE, &spec744, sizeof(spec744), &a) == FX_STATE);
    g_load_cnt = Z63_IPU_MIN_LOAD_COUNT;

    /* 12. PUBLISH mirror validation */
    FxZ63AiMirror mirror;
    memset(&mirror, 0, sizeof(mirror));
    mirror.subject = FX_Z63_AI_BIRD;
    mirror.variants[FX_Z63_AI_SLOT_BIRD] = FX_Z63_AI_VARIANT_BIRD_V4;
    mirror.active_mask = UINT32_C(1) << FX_Z63_AI_SLOT_BIRD;
    assert(call_ai(FX_Z63_AI_PUBLISH, &mirror, sizeof(mirror), &a) == FX_OK);
    mirror.active_mask = UINT32_C(1) << FX_Z63_AI_SLOT_COUNT;
    assert(call_ai(FX_Z63_AI_PUBLISH, &mirror, sizeof(mirror), &a) == FX_ARGUMENT);

    /* 13. Unmapped firmware memory fails closed in STATUS */
    g_view_fail = 1;
    assert(call_ai(FX_Z63_AI_STATUS, 0, 0u, &a) == FX_STATE);

    printf("MS AI MODEL HOST TESTS PASS\n");
    return 0;
}
'''


class MsAiModelTests(unittest.TestCase):
    def test_model_profiles(self) -> None:
        from host.z63_ai_layout import _variant_files, VARIANT_FILES

        with tempfile.TemporaryDirectory() as tmp:
            models = Path(tmp)
            self.assertEqual(_variant_files(models), VARIANT_FILES)
            (models / 'BIRDFIND.BIN').touch()
            (models / 'BIRDEXAM.BIN').touch()
            files = _variant_files(models)
            self.assertEqual([s for s, _, _ in files], list(range(5)))
            self.assertEqual(files[2], (2, 3, 'BIRDFIND.BIN'))
            (models / 'PCNNP744_V3.BIN').touch()
            with self.assertRaisesRegex(ValueError, 'mix'):
                _variant_files(models)

    def test_layout_input_guards(self) -> None:
        import struct
        import zlib
        from host.z63_ai_layout import _read_stock_slots, _inspect_z8m1

        with self.assertRaisesRegex(ValueError, 'target profile'):
            _read_stock_slots(b'incomplete')
        payload = bytes(range(32))
        hdr = bytearray(64)
        struct.pack_into('<II', hdr, 0, 0x314D385A, 1)
        struct.pack_into('<II', hdr, 16, len(payload), zlib.crc32(payload))
        struct.pack_into('<II', hdr, 28, 64, 4)
        struct.pack_into('<I', hdr, 60, zlib.crc32(hdr[:60]))
        slot = dict(plen=len(payload), hoff=64, slot=2, cmd_head=payload[:16])
        with tempfile.TemporaryDirectory() as tmp:
            model = Path(tmp) / 'fixture.dat'
            model.write_bytes(hdr + payload)
            self.assertEqual(_inspect_z8m1(model, slot), (4, zlib.crc32(payload)))
            with self.assertRaisesRegex(ValueError, 'subject'):
                _inspect_z8m1(model, dict(slot, slot=1))
            with self.assertRaisesRegex(ValueError, 'command prefix'):
                _inspect_z8m1(model, dict(slot, cmd_head=bytes(16)))
            model.write_bytes(hdr + payload[:-1] + b'x')
            with self.assertRaisesRegex(ValueError, 'payload CRC'):
                _inspect_z8m1(model, slot)

    def test_r_arch_11_no_raw_addrs_in_c(self) -> None:
        text = (MS / 'ai_model.c').read_text(encoding='utf-8')
        clean = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
        clean = re.sub(r'//.*', '', clean)
        hits = RAW_ADDR_RE.findall(clean)
        self.assertEqual(hits, [], f'raw firmware addresses found in ai_model.c: {hits}')

    def test_abi_matches_plugin_sdk(self) -> None:
        if not PLUGIN_SDK.is_file():
            self.skipTest('plugin SDK header not present')
        port_hdr = (MS / 'port_abi/port_ai_model.h').read_text(encoding='utf-8')
        sdk_hdr = PLUGIN_SDK.read_text(encoding='utf-8')
        for token in (
            '"camera.ai.model"',
            'FX_Z63_AI_MODEL_VERSION 1u',
            'sizeof(FxZ63AiSpec) == 48u',
            'sizeof(FxZ63AiApply) == 128u',
            'sizeof(FxZ63AiRestoreAll) == 248u',
            'sizeof(FxZ63AiMirror) == 40u',
            'sizeof(FxZ63AiStatus) == 32u',
        ):
            self.assertIn(token, port_hdr)
            compact_sdk = token.replace(' == ', '==')
            self.assertIn(compact_sdk, sdk_hdr)

    def test_host_state_machine_and_validation(self) -> None:
        cc = shutil.which('clang') or os.path.join(os.environ.get('FENESTRA_LLVM_BIN', ''), 'clang.exe')
        if not Path(cc).is_file() and not shutil.which(cc):
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('ai_model_test.exe' if os.name == 'nt' else 'ai_model_test')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                '-I', str(ROOT / 'include'),
                '-I', str(MS),
                '-I', str(MS / 'port_abi'),
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/card_payload.c'),
                str(MS / 'ai_model.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('MS AI MODEL HOST TESTS PASS', run.stdout)


if __name__ == '__main__':
    unittest.main()
