"""Host regression tests for thin Plan A camera.debug.control v2 (ABI 2) interface."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
_PLUGINS_ENV = os.environ.get("FENESTRA_PLUGINS_DIR")
PLUGINS_DBG_INC = Path(_PLUGINS_ENV) / "plugins/debug_bridge/include" if _PLUGINS_ENV else None

STUB_PROFILE = r'''
#ifndef PLATFORM_PORT_PROFILE_H
#define PLATFORM_PORT_PROFILE_H
#include <stdint.h>
#define FX_PORT_SETUP_PAGE_ID 690u
#define FX_PORT_SETUP_STOCK_ROW_COUNT 16u
#define FX_PORT_STOCK_TEXT_COUNT 100u
#define FX_PORT_STOCK_LANGUAGE_COUNT 2u
#define FX_PORT_CARD_OPEN 0x1000u
#define FX_PORT_CARD_READ 0x1001u
#define FX_PORT_CARD_WRITE 0x1002u
#define FX_PORT_CARD_CLOSE 0x1003u
#define FX_PORT_CARD_UNLINK 0x1004u
#define FX_PORT_CARD_RENAME 0x1005u
#define FX_PORT_CARD_DIR_OPEN 0x1006u
#define FX_PORT_CARD_DIR_NEXT 0x1007u
uint32_t test_card_dir_close(int32_t fd);
#define FX_PORT_CARD_DIR_CLOSE ((uintptr_t)test_card_dir_close)
#define FX_PORT_CARD_SEEK64 0x1009u
#define FX_TARGET_BOOT_FLAG_PATH "A:\\FENESTRA\\B_236BBD.FLG"
#define FX_TARGET_STARTUP_SLOT0_PATH "A:\\FENESTRA\\S_236BBD.0"
#define FX_TARGET_STARTUP_SLOT1_PATH "A:\\FENESTRA\\S_236BBD.1"
#endif
'''

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __APPLE__
/* Keep the SDK declarations, then let fenestra_memory.h supply the module macros. */
#undef memset
#undef memcpy
#undef memmove
#endif

#include "z63_debug_control.h"
#include "module_services/ms_addrs.h"

#include "module_services/recording_state.h"
#include "module_services/port_abi/port_module_memory.h"

static FxZ63RecordingSnapshot g_take;
static uint32_t g_pool_total = 6u << 20, g_pool_largest = 4u << 20;
static uint32_t g_pool_calls, g_change_at, g_after_total, g_after_largest, g_begin_at;
FxZ63RecordingSnapshot fx_z63_recording_snapshot(void) { return g_take; }
void module_memory_pool(uint32_t *total, uint32_t *largest) {
    ++g_pool_calls;
    int change = g_change_at && g_pool_calls >= g_change_at;
    *total = change ? g_after_total : g_pool_total;
    *largest = change ? g_after_largest : g_pool_largest;
    if (g_pool_calls == g_begin_at) {
        g_take.session = 7u;
        g_take.phase = FX_Z63_RECORDING_PREPARE;
    }
}

#ifdef __APPLE__
/* Mach-O needs definitions for these optional ELF weak hooks. This fixture
 * has no verified touch backend, so injection must remain unreachable. */
int fx_z63_ui_tap_preimage_ok(void) { return 0; }
int fx_z63_ui_tap_inject(uint32_t x, uint32_t y, uint32_t action) {
    (void)x; (void)y; (void)action;
    abort();
}
#endif

typedef struct {
    char name[128];
    uint8_t data[40960];
    uint32_t size;
    int used;
    int is_dir;
    uint32_t pos;
} FakeFile;

static FakeFile g_files[16];
_Atomic uint32_t fx_port_media_lost;
static int g_fd_map[16];
static uint32_t g_read_calls = 0u;
static uint32_t g_last_read_len = 0u;
static uint32_t g_time_ms = 100u;
static int disconnect_on_read;
static int g_preimage_ok = 1;
static uint32_t g_last_key_mask = 0u, g_last_key_w1 = 0u, g_last_key_id = 0u;
static uint32_t g_last_nav_page = 0u;
static int g_last_gate_set_fid = 0;
static int g_last_gate_set_on = 0;
static FxPtp g_ptp;
static FxPortState g_port;
static FxZ63FeatureState g_fs;
static FxNativePage g_page;
static uint8_t g_evf;
static uint32_t g_lcd[0x3000u / 4u];
static uint8_t g_color[1024u * 682u * 2u], g_alpha[1024u * 682u];
static const uint64_t g_color_addr = FX_Z63_DEBUG_RAM_BEGIN + 0x1000000u;
static const uint64_t g_alpha_addr = FX_Z63_DEBUG_RAM_BEGIN + 0x1200000u;

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    if (at == Z63_DS_EVF_SELECTED && bytes == 1u) return &g_evf;
    if (at == g_color_addr && bytes == sizeof(g_color)) return g_color;
    if (at == g_alpha_addr && bytes == sizeof(g_alpha)) return g_alpha;
    if (at >= Z63_DS_REAR && at <= Z63_DS_REAR + sizeof(g_lcd) - 4u && bytes == 4u)
        return (const uint8_t *)g_lcd + (at - Z63_DS_REAR);
    return 0;
}

static void display_tuple(void) {
    g_page.identity = 0x7000u << 16;
    atomic_store(&g_port.menu_attached, 1u);
    g_lcd[0x1200u / 4u] = g_lcd[0x2100u / 4u] = 3u;
    g_lcd[0x132cu / 4u] = 1024u;
    g_lcd[0x1328u / 4u] = 682u;
    g_lcd[0x2200u / 4u] = 6u;
    g_lcd[0x2204u / 4u] = g_lcd[0x2400u / 4u] = (682u << 16) | 1024u;
    g_lcd[0x2440u / 4u] = (uint32_t)(g_color_addr + Z63_DS_BUS);
    g_lcd[0x2444u / 4u] = (uint32_t)((g_color_addr + Z63_DS_BUS) >> 32);
    g_lcd[0x2500u / 4u] = (uint32_t)(g_alpha_addr + Z63_DS_BUS);
    g_lcd[0x2504u / 4u] = (uint32_t)((g_alpha_addr + Z63_DS_BUS) >> 32);
    g_lcd[0x2580u / 4u] = 2048u;
    g_lcd[0x25c0u / 4u] = 1024u;
    g_lcd[0x2640u / 4u] = 1u;
    g_lcd[0x2864u / 4u] = 0x5a0040u;
    g_lcd[0x2868u / 4u] = 0xd2ea40u;
    g_lcd[0x286cu / 4u] = 0x007140u;
    memset(g_alpha, 255, sizeof(g_alpha));
    memcpy(g_color, "menu", 4u);
}

static int find_file(const char *rel) {
    for (int i = 0; i < 16; ++i)
        if (g_files[i].used && strcmp(g_files[i].name, rel) == 0) return i;
    return -1;
}
static int alloc_file(const char *rel, int is_dir) {
    int i = find_file(rel);
    if (i >= 0) return i;
    for (i = 0; i < 16; ++i) {
        if (!g_files[i].used) {
            memset(&g_files[i], 0, sizeof(g_files[i]));
            g_files[i].used = 1; g_files[i].is_dir = is_dir;
            strncpy(g_files[i].name, rel, sizeof(g_files[i].name) - 1u);
            return i;
        }
    }
    return -1;
}

/* Reuses real Port path validator from z63_core_svcs.c logic. */
int fx_z63_file_rel_allowed(const char *name, uint32_t name_bytes) {
    if (!name || !name_bytes) return 0;
    uint32_t len = 0u;
    while (len < name_bytes && name[len]) ++len;
    if (!len || name[0] == '\\' || name[0] == '/' || (len >= 2u && name[1] == ':')) return 0;
    for (uint32_t i = 0u; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 0x20u || c == 0x7fu || c == ':' || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|') return 0;
    }
    uint32_t seg = 0u;
    for (uint32_t i = 0u; i <= len; ++i) {
        if (i < len && name[i] != '\\' && name[i] != '/') continue;
        uint32_t sl = i - seg;
        if (!sl || (sl == 1u && name[seg] == '.') || (sl == 2u && name[seg] == '.' && name[seg + 1u] == '.'))
            return 0;
        seg = i + 1u;
    }
    return 1;
}

uint32_t fx_z63_test_debug_time_ms(void) { return g_time_ms; }
int fx_z63_test_debug_preimage_ok(void) { return g_preimage_ok; }
int fx_z63_test_debug_key(uint32_t key_id, uint32_t w1, uint32_t mask) {
    g_last_key_id = key_id; g_last_key_w1 = w1; g_last_key_mask = mask; return 1;
}
uint32_t fx_z63_test_debug_nav(uint32_t page_id) { g_last_nav_page = page_id; return 1u; }
int fx_z63_card_write_power_ok(void) { return 1; }

int fx_z63_test_raw_stat(const char *rel, uint64_t *size) {
    int i = find_file(rel);
    if (i < 0 || g_files[i].is_dir) return -1;
    *size = g_files[i].size;
    return 0;
}
int fx_z63_test_raw_open(const char *rel, uint32_t mode) {
    int i = (mode == FX_Z63_FS_MODE_CREATE) ? alloc_file(rel, 0) : find_file(rel);
    if (mode == FX_Z63_FS_MODE_APPEND && i < 0) i = alloc_file(rel, 0);
    if (i < 0 || g_files[i].is_dir) return -1;
    if (mode == FX_Z63_FS_MODE_CREATE) g_files[i].size = 0u;
    g_files[i].pos = (mode == FX_Z63_FS_MODE_APPEND) ? g_files[i].size : 0u;
    for (int f = 1; f < 16; ++f) {
        if (g_fd_map[f] < 0) { g_fd_map[f] = i; return f; }
    }
    return -1;
}
int fx_z63_test_raw_seek(int32_t fd, int64_t off, uint32_t whence, uint64_t *pos) {
    if (fd <= 0 || fd >= 16 || g_fd_map[fd] < 0) return -1;
    FakeFile *ff = &g_files[g_fd_map[fd]];
    int64_t base = whence == 0u ? 0 : whence == 1u ? (int64_t)ff->pos : (int64_t)ff->size;
    int64_t next = base + off;
    if (next < 0) return -1;
    ff->pos = (uint32_t)next;
    *pos = ff->pos;
    return 0;
}
int fx_z63_test_raw_read(int32_t fd, uint8_t *out, uint32_t len, uint32_t *got) {
    if (fd <= 0 || fd >= 16 || g_fd_map[fd] < 0) return -1;
    ++g_read_calls;
    if (disconnect_on_read) {
        assert(atomic_load(&g_fs.debug->owner_users) == 1u);
        fx_z63_debug_ctrl_on_disconnect(&g_port);
        assert(!fx_z63_debug_session() && !fx_z63_debug_ctrl_quiesced(&g_port));
        assert(g_fd_map[fd] >= 0);
    }
    g_last_read_len = len;
    FakeFile *ff = &g_files[g_fd_map[fd]];
    uint32_t rem = ff->pos < ff->size ? ff->size - ff->pos : 0u;
    uint32_t n = len < rem ? len : rem;
    if (n) memcpy(out, ff->data + ff->pos, n);
    ff->pos += n; *got = n;
    return 0;
}
int fx_z63_test_raw_write(int32_t fd, const uint8_t *in, uint32_t len, uint32_t *put) {
    if (fd <= 0 || fd >= 16 || g_fd_map[fd] < 0) return -1;
    FakeFile *ff = &g_files[g_fd_map[fd]];
    if (ff->pos + len > sizeof(ff->data)) return -1;
    memcpy(ff->data + ff->pos, in, len);
    ff->pos += len;
    if (ff->pos > ff->size) ff->size = ff->pos;
    *put = len;
    return 0;
}
int fx_z63_test_raw_close(int32_t fd) {
    if (fd > 0 && fd < 16) g_fd_map[fd] = -1;
    return 0;
}
int fx_z63_test_raw_unlink(const char *rel) {
    int i = find_file(rel); if (i < 0) return -1; g_files[i].used = 0; return 0;
}
int fx_z63_test_raw_rename(const char *from, const char *to) {
    int i = find_file(from); if (i < 0) return -1;
    int dst = find_file(to); if (dst >= 0 && dst != i) g_files[dst].used = 0;
    strncpy(g_files[i].name, to, sizeof(g_files[i].name) - 1u); return 0;
}
int fx_z63_test_raw_mkdir(const char *rel) { return alloc_file(rel, 1) >= 0 ? 0 : -1; }
static unsigned dir_index;
static int empty_dir, media_walk, media_opens, media_closes;

uint32_t fx_port_shim_test_dir_open(const char *path, int32_t *fd) {
    empty_dir = strcmp(path, "A:\\FENESTRA\\EMPTY") == 0;
    media_walk = !strcmp(path,"A:\\DCIM\\153_JXCZ") || !strcmp(path,"A:\\");
    if (media_walk) ++media_opens;
    assert(media_walk || empty_dir || strcmp(path, "A:\\FENESTRA") == 0);
    dir_index = 0;
    *fd = 10;
    return 0;
}

uint32_t fx_port_shim_test_dir_next(int32_t fd, void *data) {
    assert(fd == 10);
    uint8_t *raw = data;
    const unsigned idx = dir_index++;
    if (media_walk) {
        if (idx >= 3693) return 0x80000030u;
        if (idx < 64u) { raw[0x20e] = 8u; return 0; }
        if (idx == 64u) { memcpy(raw, "DCIM", 5); raw[0x20e] = 0x10u; return 0; }
        if (idx == 3692u) {
            static const uint16_t file[] = u"DSC_3850.GRAW";
            memcpy(raw + 14, file, sizeof(file));
            uint64_t size = 148688;
            memcpy(raw + 0x218, &size, sizeof(size));
        } else snprintf((char *)raw, 13, "IMG%04u.NEF", idx);
        return 0;
    }
    if (idx == 0) {
        memcpy(raw, ".", 2);
        raw[0x20e] = 0x10u;
    } else if (empty_dir || idx > 13) {
        return 0x80000030u;
    } else if (idx == 1) {
        /* SFN-only and a size whose high word is nonzero. */
        memcpy(raw, "BOOTREC.TXT", 12);
        raw[0x20e] = 0x20u;
        raw[0x218] = 7u;
        raw[0x21c] = 1u;
    } else if (idx == 2) {
        static const uint16_t lfn[] = u"LogsArchive";
        memcpy(raw + 14, lfn, sizeof(lfn));
        raw[0x20e] = 0x10u;
    } else {
        snprintf((char *)raw, 13, "PAGE%02u.TXT", idx);
        raw[0x20e] = 0x20u;
        raw[0x218] = (uint8_t)idx;
    }
    return 0;
}

uint32_t test_card_dir_close(int32_t fd) { assert(fd == 10); if (media_walk) ++media_closes; return 0; }

int fx_port_menu_ptp_active(void) { return 1; }
FxPortState *fx_port_state(void) { return &g_port; }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return &g_ptp; }
void *fx_port_allocate(uint32_t bytes) { return calloc(1u, bytes ? bytes : 1u); }
void fx_port_release(void *p) { free(p); }
static void *current_page(void) { return g_page.identity ? &g_page : 0; }
const FxPortHal *fx_port_hal(void) {
    static const FxPortHal hal = {.ui.current_page = current_page};
    return &hal;
}
int fx_z63_gate_get_feature(FxZ63FeatureState *fs, uint32_t id_code) {
    if (id_code == Z63_FEATURE_DEBUG_BRIDGE || id_code == Z63_FEATURE_CARD_WRITE)
        return atomic_load(&fs->gate.master_on) && atomic_load(&fs->gate.dev_mode);
    return (fs->gate.enabled_mask & (1ULL << (id_code - 1u))) != 0u;
}
int fx_z63_gate_set_master(FxPortState *s, int on) {
    (void)s; atomic_store(&g_fs.gate.master_on, on ? 1u : 0u);
    if (!on) atomic_store(&g_fs.gate.dev_mode, 0u);
    return Z63_GATE_OK;
}
int fx_z63_gate_set_feature(FxPortState *s, uint32_t id_code, int on) {
    (void)s; g_last_gate_set_fid = (int)id_code; g_last_gate_set_on = on;
    if (on) g_fs.gate.enabled_mask |= (1ULL << (id_code - 1u));
    else g_fs.gate.enabled_mask &= ~(1ULL << (id_code - 1u));
    return Z63_GATE_OK;
}
int fx_z63_gate_save_to_card(FxPortState *s) { (void)s; return Z63_GATE_OK; }
int fx_z63_gate_code_bit(uint32_t id_code, uint32_t *out_bit) {
    if (id_code < 1u || id_code > 40u || id_code == 6u || id_code == 11u || id_code == 16u || id_code == 18u)
        return 0;
    if (out_bit) *out_bit = (uint8_t)(id_code == 24u ? 21u : id_code == 31u ? 30u : id_code - 1u);
    return 1;
}
int fx_z63_gate_record_decode(const uint8_t *raw, uint32_t bytes, int *m, uint64_t *mask) {
    if (bytes < 16u) return Z63_GATE_ERR_INVALID;
    memcpy(m, raw + 8, 4); memcpy(mask, raw + 12, 8); return Z63_GATE_OK;
}
uint32_t fx_z63_toggle_locked(FxZ63FeatureState *fs, uint32_t slot) {
    fs->menu2.slots[slot].value = !fs->menu2.slots[slot].value;
    return 1u;
}
static FxServiceReply call_raw(uint64_t token, uint64_t *cookie, uint32_t cmd,
                               const void *data, uint32_t bytes) {
    FxServiceRequest q; FxServiceReply a;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = cmd; q.bytes = bytes;
    if (data && bytes) memcpy(q.data, data, bytes);
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_CALL, 0, 0, token, cookie, &q, &a) == FX_OK);
    return a;
}
static uint32_t put_io(uint64_t token, uint64_t *cookie, uint32_t cmd,
                       uint32_t arg0, uint32_t arg1, uint64_t addr,
                       const void *payload, uint32_t pbytes, FxServiceReply *out) {
    FxZ63DebugControlCall c; memset(&c, 0, sizeof(c));
    c.command = cmd; c.arg0 = arg0; c.arg1 = arg1; c.address = addr; c.bytes = pbytes;
    if (payload && pbytes) memcpy(c.payload, payload, pbytes);
    FxServiceReply a = call_raw(token, cookie, cmd, &c, sizeof(c));
    if (out) *out = a;
    return (uint32_t)a.value[0];
}

int main(void) {
    for (int i = 0; i < 16; ++i) g_fd_map[i] = -1;
    fx_ptp_init(&g_ptp);
    fx_ptp_enable(&g_ptp, 1);
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    atomic_init(&g_fs.gate.master_on, 1u);
    atomic_init(&g_fs.gate.dev_mode, 0u);
    g_port.feature_state = &g_fs;
    assert(fx_z63_debug_ctrl_init(&g_fs) == 1);

    uint8_t hello[64];
    /* USB debug session works when master_on=1 and ptp.enabled=1 even with dev_mode=0. */
    atomic_store(&g_fs.gate.dev_mode, 0u);
    assert(!fx_z63_debug_session());
    assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
    uint64_t first_session = fx_z63_debug_session();
    assert(first_session && first_session == fx_ptp_get64(hello + 8));
    g_fs.debug_slot = 2u;
    g_fs.gate.next_mask = 0u;
    assert(!fx_z63_debug_session());
    g_fs.gate.next_mask = UINT64_C(1) << 41;
    assert(fx_z63_debug_session() == first_session);
    g_fs.debug_slot = 0u;
    g_fs.gate.next_mask = 0u;
    fx_ptp_disconnect(&g_ptp);
    assert(atomic_load(&g_ptp.backend_session) && !fx_z63_debug_session());
    fx_ptp_enable(&g_ptp, 1);
    assert(!fx_z63_debug_session());
    assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
    assert(fx_z63_debug_session() == fx_ptp_get64(hello + 8));
    assert(fx_z63_debug_session() != first_session);
    atomic_store(&g_fs.gate.master_on, 0u);
    assert(!fx_z63_debug_session());
    atomic_store(&g_fs.gate.master_on, 1u);
    fx_ptp_enable(&g_ptp, 0);
    assert(!fx_z63_debug_session());
    fx_ptp_enable(&g_ptp, 1);
    assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK && fx_z63_debug_session());

    /* 1. No owner attached: op 10 returns UNSUPPORTED cleanly, owns_queued fails closed. */
    int handled = 0; uint32_t out_n = 99u;
    assert(fx_z63_debug_ctrl_backend_extra(&g_port, FX_PTP_Z63_DEBUG, 0, 0, 0, &out_n, &handled) == FX_PTP_UNSUPPORTED);
    assert(handled == 1 && out_n == 0u);
    atomic_store(&g_fs.gate.dev_mode, 1u);
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 0);
    /* 1b. On-demand startup window: debug_slot authorized (bit 41) before owner attach. */
    g_fs.debug_slot = 2u;
    g_fs.gate.enabled_mask = UINT64_C(1) << 41;
    g_fs.gate.next_mask = UINT64_C(1) << 41;
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 1);
    {
        uint64_t sess_w = fx_ptp_get64(hello + 8);
        uint8_t sreq[FX_PTP_HEADER + 32]; memset(sreq, 0, sizeof(sreq));
        memcpy(sreq, "FXP2", 4u);
        fx_ptp_put32(sreq + 4, FX_PTP_VERSION | (FX_PTP_Z63_DEBUG << 16));
        fx_ptp_put64(sreq + 8, sess_w);
        fx_ptp_put32(sreq + 16, 1u); fx_ptp_put32(sreq + 20, 32u);
        fx_ptp_put32(sreq + 28, fx_ptp_crc(sreq, sizeof(sreq)));
        assert(fx_ptp_submit(&g_ptp, sreq, sizeof(sreq)) == FX_PTP_OK);
        assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 1);
        fx_ptp_disconnect(&g_ptp);
        fx_ptp_enable(&g_ptp, 1);
        assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
        sess_w = fx_ptp_get64(hello + 8);
        memset(sreq, 0, sizeof(sreq));
        memcpy(sreq, "FXP2", 4u);
        fx_ptp_put32(sreq + 4, FX_PTP_VERSION | (FX_PTP_STATUS << 16));
        fx_ptp_put64(sreq + 8, sess_w);
        fx_ptp_put32(sreq + 16, 1u); fx_ptp_put32(sreq + 20, 0u);
        fx_ptp_put32(sreq + 28, fx_ptp_crc(sreq, FX_PTP_HEADER));
        assert(fx_ptp_submit(&g_ptp, sreq, FX_PTP_HEADER) == FX_PTP_OK);
        assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 0);
        fx_ptp_disconnect(&g_ptp);
        fx_ptp_enable(&g_ptp, 1);
        assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
    }
    g_fs.isolated_slots = UINT64_C(1) << 1;
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 0);
    g_fs.isolated_slots = 0u;
    g_fs.stopping_slots = UINT64_C(1) << 1;
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 0);
    g_fs.stopping_slots = 0u;
    g_fs.debug_slot = 0u;
    g_fs.gate.enabled_mask = 0u;
    g_fs.gate.next_mask = 0u;
    atomic_store(&g_fs.gate.dev_mode, 0u);

    /* 2. Attach owner; status reports dev_mode=0, attached=1. */
    uint64_t cookie = 0u, token = 0x5555u;
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_ATTACH, 0, 0, token, &cookie, 0, 0) == FX_OK);
    FxServiceReply rep;
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_STATUS, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    FxZ63DebugPortFacts facts; memcpy(&facts, rep.data, sizeof(facts));
    assert(facts.attached == 1u && facts.dev_mode == 0u && facts.master_on == 1u);

    FxServiceRequest probe = {0};
    probe.arg[2] = FX_Z63_DBG_IO_PTP_NEXT;
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_EMPTY);
    /* Sensitive dev-only controls stay DENIED when dev_mode=0, while reads/status stay OK. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_TIME_MS, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_MENU, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_MODULES, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_GET, 7u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_STATE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REGISTERS, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_READ_MEMORY, 4u, 0, 0xa00000000ULL, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 7u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_OK, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_GOTO, 0x7010u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_TAP, 500u, 500u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    /* Card FS read/write works with dev_mode=0 when USB debug is enabled. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0, 0, "USB.TXT", 7u, &rep) == FX_Z63_DEBUG_OK);
    uint32_t uh = (uint32_t)rep.data[0];
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_WRITE, uh, 0, 0, "ok", 2u, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_CLOSE, uh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_UNLINK, 0, 0, 0, "USB.TXT", 7u, &rep) == FX_Z63_DEBUG_OK);
    /* Turning master_on=0 or ptp.enabled=0 revokes session immediately. */
    atomic_store(&g_fs.gate.master_on, 0u);
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_CALL, 0, 0, token, &cookie, &probe, &rep) == FX_STATE);
    atomic_store(&g_fs.gate.master_on, 1u);
    atomic_store(&g_fs.gate.dev_mode, 1u);
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_EMPTY);

    /* 2b. Attached owner owns EMPTY, BUSY, and op-10; yields on non-op-10 and completed. */
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 1);
    atomic_store(&g_ptp.locked, 1u);
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 1);
    atomic_store(&g_ptp.locked, 0u);
    atomic_store(&g_ptp.completed, 1u);
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 0);
    atomic_store(&g_ptp.completed, 0u);
    {
        uint64_t sess_s = fx_ptp_get64(hello + 8);
        uint8_t sreq[FX_PTP_HEADER]; memset(sreq, 0, sizeof(sreq));
        memcpy(sreq, "FXP2", 4u);
        fx_ptp_put32(sreq + 4, FX_PTP_VERSION | (FX_PTP_STATUS << 16));
        fx_ptp_put64(sreq + 8, sess_s);
        fx_ptp_put32(sreq + 16, 1u); fx_ptp_put32(sreq + 20, 0u);
        fx_ptp_put32(sreq + 28, fx_ptp_crc(sreq, FX_PTP_HEADER));
        assert(fx_ptp_submit(&g_ptp, sreq, FX_PTP_HEADER) == FX_PTP_OK);
        assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 0);
        fx_ptp_disconnect(&g_ptp);
        fx_ptp_enable(&g_ptp, 1);
        assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
    }
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_EMPTY);

    /* 2c. IO_MENU returns 32-byte <IIIIQQ matching host z63_debug_cli.py. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_MENU, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(rep.bytes == 32u);
    assert(fx_ptp_get32(rep.data + 12u) == 0u);
    assert(fx_ptp_get64(rep.data + 16u) == (uint64_t)FX_PORT_SETUP_ID);
    assert(fx_ptp_get64(rep.data + 24u) == (uint64_t)(uintptr_t)&g_port.setup);

    /* The merged on-camera switch must agree through both public IDs. */
    for (uint32_t id = 24u; id <= 31u; id += 7u) {
        assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_GET, id, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
        assert(rep.bytes == 24u && fx_ptp_get32(rep.data + 8u) == 1u && !fx_ptp_get32(rep.data + 16u));
    }
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0, 0, "s_236bbd.dev", 12u, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_UNLINK, 0, 0, 0, "S_236BBD.DTP", 12u, &rep) == FX_Z63_DEBUG_DENIED);
    /* 3. GATE_SET allows reviewed non-volatile features 1..40 and hard-denies 24/31/32. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 24u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 31u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 32u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 6u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 41u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 7u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_gate_set_fid == 7 && g_last_gate_set_on == 1);
    /* Higher service IDs (25..40 excluding 31/32) are no longer blanket-rejected. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_GATE_SET, 25u, 1u, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_gate_set_fid == 25 && g_last_gate_set_on == 1);

    /* 4. Revoke even for an already attached owner when USB debug turns off. */
    fx_ptp_enable(&g_ptp, 0);
    probe.arg[2] = FX_Z63_DBG_IO_FS_OPEN;
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_CALL, 0, 0, token, &cookie, &probe, &rep) == FX_STATE);
    fx_ptp_enable(&g_ptp, 1);
    assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_EMPTY);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0, 0, "../X.TXT", 8u, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0, 0, "GATE.CFG", 8u, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_UNLINK, 0, 0, 0, "S_236BBD.0", 10u, &rep) == FX_Z63_DEBUG_DENIED);

    /* 5. Raw open/write/seek/read/close/rename/stat/dir/unlink cycle works under dev_mode=1. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_CREATE, 0, 0, "TMP.NEW", 7u, &rep) == FX_Z63_DEBUG_OK);
    uint32_t h = (uint32_t)rep.data[0];
    assert(h == 1u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_WRITE, h, 0, 0, "hello", 5u, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_CLOSE, h, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_RENAME, 7u, 0, 0, "TMP.NEWHI.TXT", 13u, &rep) == FX_Z63_DEBUG_OK);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_STAT, 0, 0, 0, "HI.TXT", 6u, &rep) == FX_Z63_DEBUG_OK);
    assert(rep.data[0] == 5u && rep.data[8] == 1u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_DIR, 0, 0, 0, "", 0, &rep) == FX_Z63_DEBUG_OK);
    assert(rep.bytes == 712u);
    FxZ63DebugRawDirPage dp;
    memcpy(&dp, rep.data, rep.bytes);
    assert(dp.total == 13u && dp.count == 11u);
    assert(strcmp(dp.entries[0].name, "bootrec.txt") == 0);
    assert(dp.entries[0].flags == 0u && dp.entries[0].size == UINT64_C(0x100000007));
    assert(strcmp(dp.entries[1].name, "logsarchive") == 0);
    assert(dp.entries[1].flags == 1u && dp.entries[1].size == 0u);

    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_DIR, 11, 0, 0, "", 0, &rep) == FX_Z63_DEBUG_OK);
    assert(rep.bytes == 136u); /* 8-byte header and two 64-byte entries. */
    memcpy(&dp, rep.data, rep.bytes);
    assert(dp.total == 13u && dp.count == 2u);
    assert(strcmp(dp.entries[0].name, "page12.txt") == 0 && dp.entries[0].size == 12u);

    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_DIR, 0, 0, 0, "EMPTY", 5, &rep) == FX_Z63_DEBUG_OK);
    assert(rep.bytes == 8u && fx_ptp_get64(rep.data) == 0u);

    /* H2. Active-card reads must stay separate from regular card operations. */
    const char file[] = "/DCIM/153_JXCZ/DSC_3850.GRAW";
    const char folder[] = "/DCIM/153_JXCZ";
    const uint32_t fn = sizeof(file)-1u, dn = sizeof(folder)-1u;
    atomic_store(&g_fs.gate.dev_mode, 0u);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,0,1,0,"/",1,&rep)==FX_Z63_DEBUG_DENIED);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_OPEN,FX_Z63_FS_MODE_READ,0,0,file,fn,&rep)==FX_Z63_DEBUG_DENIED);
    atomic_store(&g_fs.gate.dev_mode, 1u);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,0,1,0,"/",1,&rep)==FX_Z63_DEBUG_OK);
    assert(fx_ptp_get32(rep.data)==64 && fx_ptp_get32(rep.data+4)==0);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,64,dn,0,folder,dn,&rep)==FX_Z63_DEBUG_STALE);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,64,1,0,"/",1,&rep)==FX_Z63_DEBUG_OK);
    memcpy(&dp,rep.data,rep.bytes);
    assert(dp.entries[0].flags==1 && !strcmp(dp.entries[0].name,"dcim"));
    uint32_t cursor=0,seen=0;
    do {
        assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,cursor,dn,0,folder,dn,&rep)==FX_Z63_DEBUG_OK);
        memcpy(&dp,rep.data,rep.bytes);
        assert(dp.count<=8 && dp.total>cursor && rep.bytes==8+64*dp.count);
        seen+=dp.count; cursor=dp.total;
    } while (cursor!=UINT32_MAX);
    assert(seen==3693-64 && media_opens==2 && media_closes==2);
    assert(dp.count && !strcmp(dp.entries[dp.count-1].name,"dsc_3850.graw"));
    assert(dp.entries[dp.count-1].size==148688);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,1,dn,0,folder,dn,&rep)==FX_Z63_DEBUG_STALE);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,0,dn,0,folder,dn,&rep)==FX_Z63_DEBUG_OK);
    g_fs.debug->media_last_ms -= 11000;
    fx_z63_debug_ctrl_on_tick(&g_port,0,0,1);
    assert(media_closes==3);
    int media_index=alloc_file(file,0);
    assert(media_index>=0);
    memcpy(g_files[media_index].data,"M6GAGRY2",8);
    g_files[media_index].size=8;
    for (uint32_t m=0; m<=FX_Z63_FS_MODE_APPEND; ++m) {
        if (m!=FX_Z63_FS_MODE_READ)
            assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_OPEN,m,0,0,file,fn,&rep)==FX_Z63_DEBUG_DENIED);
    }
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_UNLINK,0,0,0,file,fn,&rep)==FX_Z63_DEBUG_DENIED);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_MKDIR,0,0,0,folder,dn,&rep)==FX_Z63_DEBUG_DENIED);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_OPEN,FX_Z63_FS_MODE_READ,0,0,file,fn,&rep)==FX_Z63_DEBUG_OK);
    uint32_t mh=fx_ptp_get32(rep.data);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_WRITE,mh,0,0,"X",1,&rep)==FX_Z63_DEBUG_DENIED);
    atomic_store(&g_fs.gate.dev_mode,0u);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_READ,mh,8,0,0,0,&rep)==FX_Z63_DEBUG_DENIED);
    atomic_store(&g_fs.gate.dev_mode,1u);
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_READ,mh,8,0,0,0,&rep)==FX_Z63_DEBUG_OK);
    assert(rep.bytes==8u && !memcmp(rep.data,"M6GAGRY2",8u));
    assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_CLOSE,mh,0,0,0,0,&rep)==FX_Z63_DEBUG_OK);
    static const char *invalid[]={"/A:/FILE","//DCIM","/..","/DCIM/../FILE","/DCIM\\X","/DCIM/NUL","/DCIM/","/A/B/C/D/E/F/G/H/I"};
    for (unsigned k=0;k<sizeof(invalid)/sizeof(invalid[0]);k++) {
        size_t n=strlen(invalid[k]);
        assert(put_io(token,&cookie,FX_Z63_DBG_IO_FS_DIR,0,n,0,invalid[k],n,&rep)==FX_Z63_DEBUG_DENIED);
    }

    /* 6. Remote key & UI goto check 20 stock words; UI tap fails closed. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_OK, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 1u && g_last_key_w1 == 1u && g_last_key_id == 5u && rep.bytes == 16u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_UP, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 0x20u && g_last_key_w1 == 0u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_DOWN, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 0x10u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_LEFT, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 0x40u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_RIGHT, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 0x80u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_MENU, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 0x8000u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_REMOTE_KEY, FX_Z63_DEBUG_KEY_BACK, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_key_mask == 0x80u && g_last_key_w1 == 0x80u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_GOTO, 0x7010u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_last_nav_page == 0x7010u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_GOTO, 0x9999u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_DENIED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_TAP, 500u, 500u, 0, 0, 0, &rep) == FX_Z63_DEBUG_UNSUPPORTED);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_TAP, 10001u, 500u, 0, 0, 0, &rep) == FX_Z63_DEBUG_ARGUMENT);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_UI_TAP, 500u, 500u, 3u, 0, 0, &rep) == FX_Z63_DEBUG_ARGUMENT);

    /* The 0.3.3 mailbox requests FS_CAPS while its FXP2 job is still queued.
     * The original Core accepts buffers only after explicit host release. */
    {
        const uint64_t live = fx_ptp_get64(hello + 8);
        const uint32_t gen = atomic_load(&g_ptp.generation);
        uint8_t packet[FX_PTP_HEADER + FX_Z63_DEBUG_HEADER] = {0};
        uint8_t ctl[FX_PTP_CONTROL_BYTES];
        memcpy(packet, "FXP2", 4u);
        fx_ptp_put32(packet + 4, FX_PTP_VERSION | FX_PTP_Z63_DEBUG << 16);
        fx_ptp_put64(packet + 8, live);
        fx_ptp_put32(packet + 20, FX_Z63_DEBUG_HEADER);
        memcpy(packet + FX_PTP_HEADER, "FDBG", 4u);
        fx_ptp_put32(packet + FX_PTP_HEADER + 4, FX_Z63_DEBUG_PROTOCOL_VERSION | FX_Z63_DEBUG_FS_CAPS << 16);
        fx_ptp_put32(packet + FX_PTP_HEADER + 8, 1u);
        fx_ptp_put32(packet + FX_PTP_HEADER + 12, 32768u);
        for (uint32_t i = 1u; i <= 8u; ++i) {
            assert(!g_fs.debug->bulk_req && !g_fs.debug->io_scratch && !g_ptp.ext_payload);
            fx_ptp_put32(packet + 16, i);
            fx_ptp_put32(packet + FX_PTP_HEADER + 28, i == 3u);
            fx_ptp_put32(packet + 28, fx_ptp_crc(packet, sizeof(packet)));
            assert(fx_ptp_submit(&g_ptp, packet, sizeof(packet)) == FX_PTP_OK);
            assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_OK);
            atomic_store(&g_fs.gate.dev_mode, i != 1u);
            g_preimage_ok = i != 2u;
            if (i == 4u) assert(fx_ptp_control(&g_ptp, live, i, FX_PTP_JOB_CANCEL, ctl) == FX_PTP_OK);
            assert(put_io(token, &cookie, FX_Z63_DBG_IO_PTP_CAPS, 32768u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
            assert(rep.bytes == 16u && fx_ptp_get32(rep.data) == 512u);
            assert(!fx_ptp_get32(rep.data+4) && !fx_ptp_get32(rep.data+8));
            assert(!g_fs.debug->bulk_req && !g_fs.debug->io_scratch && !g_ptp.ext_payload);
            if (i == 4u) continue;
            fx_z63_debug_ctrl_on_tick(&g_port, live, gen, 1);
            assert(!g_ptp.ext_payload && g_ptp.job == FX_PTP_QUEUED);
            assert(fx_ptp_commit_request(&g_ptp, gen, live, i, rep.data, rep.bytes, FX_PTP_OK) == FX_PTP_OK);
            fx_z63_debug_ctrl_on_tick(&g_port, live, gen, 1);
            assert(!g_ptp.ext_payload && g_ptp.job == FX_PTP_DONE);
            if (i == 5u) g_time_ms += 1001u;
            if (i == 6u) atomic_store(&g_fs.gate.dev_mode, 0u);
            if (i == 7u) assert(fx_ptp_control(&g_ptp, live, i, FX_PTP_JOB_CANCEL, ctl) == FX_PTP_OK);
            assert(fx_ptp_control(&g_ptp, live, i, FX_PTP_JOB_RELEASE, ctl) == FX_PTP_OK);
            fx_z63_debug_ctrl_on_tick(&g_port, live, gen, 1);
        }
        assert(g_ptp.ext_payload == 32832u && g_fs.debug->screen_bulk);
        assert(put_io(token, &cookie, FX_Z63_DBG_IO_PTP_CAPS, 32768u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
        assert(fx_ptp_get32(rep.data) == 32768u && fx_ptp_get32(rep.data+4) == 32832u);
        assert(fx_ptp_get32(rep.data+8) == FX_Z63_DEBUG_FS_CAPS_FLAG_READ_BULK);
        FxZ63DebugBulkFd blocked = {0};
        blocked.session = live;
        assert(call_raw(token, &cookie, FX_Z63_DBG_IO_BULK_WRITE_FD, &blocked, sizeof(blocked)).value[0] == FX_Z63_DEBUG_DENIED);
        blocked.length = 513u;
        assert(call_raw(token, &cookie, FX_Z63_DBG_IO_BULK_READ_FD_COMMIT, &blocked, sizeof(blocked)).value[0] == FX_Z63_DEBUG_DENIED);
        g_time_ms += 10001u;
        fx_z63_debug_ctrl_on_tick(&g_port, live, gen, 1);
        assert(!g_ptp.ext_payload && !g_fs.debug->screen_bulk && !g_fs.debug->io_scratch);
        fx_ptp_disconnect(&g_ptp);
        assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK);
        assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_EMPTY);
    }

    /* 7. Negotiate 32 KiB bulk buffers while idle, then op-10 async mailbox + zero-copy bulk FD bridge. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_PTP_CAPS, 32768u, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);

    uint64_t sess = fx_ptp_get64(hello + 8);
    uint8_t req[FX_PTP_HEADER + 32]; memset(req, 0, sizeof(req));
    memcpy(req, "FXP2", 4u);
    fx_ptp_put32(req + 4, FX_PTP_VERSION | (FX_PTP_Z63_DEBUG << 16));
    fx_ptp_put64(req + 8, sess);
    fx_ptp_put32(req + 16, 1u); fx_ptp_put32(req + 20, 32u);
    memcpy(req + FX_PTP_HEADER, "FDBG", 4u);
    fx_ptp_put32(req + 28, fx_ptp_crc(req, sizeof(req)));
    assert(fx_ptp_submit(&g_ptp, req, sizeof(req)) == FX_PTP_OK);
    assert(fx_z63_debug_ctrl_owns_queued(&g_port, &g_ptp) == 1);

    FxServiceReply nxt = call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0);
    assert((uint32_t)nxt.value[0] == FX_PTP_OK);
    FxZ63DebugControlPtpRequest pr; memcpy(&pr, nxt.data, sizeof(pr));
    assert(pr.frame_bytes == 32u);

    /* Open HI.TXT and bulk-commit straight into the queued op-10 reply! */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0, 0, "HI.TXT", 6u, &rep) == FX_Z63_DEBUG_OK);
    uint32_t rh = (uint32_t)rep.data[0];
    FxZ63DebugBulkFd bf; memset(&bf, 0, sizeof(bf));
    bf.session = pr.session; bf.generation = pr.generation; bf.request_id = pr.request_id;
    bf.handle = rh; bf.offset = 0u; bf.length = 5u; bf.echoed_id = 77u; bf.status = FX_Z63_DEBUG_FS_READ_CHUNK; bf.flags = 1u;
    FxServiceReply br = call_raw(token, &cookie, FX_Z63_DBG_IO_BULK_READ_FD_COMMIT, &bf, sizeof(bf));
    assert((uint32_t)br.value[0] == FX_Z63_DEBUG_OK && (uint32_t)br.value[1] == FX_PTP_OK);

    uint8_t fetched[FX_PTP_HEADER + 96]; uint32_t fb = 0u;
    assert(fx_ptp_fetch(&g_ptp, sess, 1u, 0u, fetched, sizeof(fetched), &fb) == FX_PTP_OK);
    assert(fb == FX_PTP_HEADER + 32u + 16u + 5u);
    assert(memcmp(fetched + FX_PTP_HEADER, "FDBR", 4u) == 0);
    /* Verify <4I chunk header: off=0, len=5, total=5, crc32("hello")=0x3610a686. */
    const uint8_t *ch = fetched + FX_PTP_HEADER + 32u;
    assert(fx_ptp_get32(ch + 0) == 0u);
    assert(fx_ptp_get32(ch + 4) == 5u);
    assert(fx_ptp_get32(ch + 8) == 5u);
    assert(fx_ptp_get32(ch + 12) == 0x3610a686u);
    assert(memcmp(ch + 16u, "hello", 5u) == 0);

    /* 7b. Verify FS_DIGEST_FD computes exact size, CRC32, and SHA-256 on HI.TXT. */
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_DIGEST_FD, rh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(rep.bytes == 48u);
    assert(fx_ptp_get32(rep.data + 0) == 5u && fx_ptp_get32(rep.data + 4) == 0u);
    assert(fx_ptp_get32(rep.data + 8) == 0x3610a686u);
    static const uint8_t hello_sha[32] = {
        0x2c,0xf2,0x4d,0xba,0x5f,0xb0,0xa3,0x0e,0x26,0xe8,0x3b,0x2a,0xc5,0xb9,0xe2,0x9e,
        0x1b,0x16,0x1e,0x5c,0x1f,0xa7,0x42,0x5e,0x73,0x04,0x33,0x62,0x93,0x8b,0x98,0x24
    };
    assert(memcmp(rep.data + 16u, hello_sha, 32u) == 0);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_CLOSE, rh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);

    /* 7c. Full 32 KiB single-shot aligned read + digest on BIG.BIN. */
    int bi = alloc_file("BIG.BIN", 0); assert(bi >= 0);
    for (uint32_t i = 0; i < 32768u; ++i) g_files[bi].data[i] = (uint8_t)((i * 37u + 13u) & 0xffu);
    g_files[bi].size = 32768u;
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0, 0, "BIG.BIN", 7u, &rep) == FX_Z63_DEBUG_OK);
    uint32_t bh = (uint32_t)rep.data[0];
    uint8_t req2[FX_PTP_HEADER + 32]; memset(req2, 0, sizeof(req2));
    memcpy(req2, "FXP2", 4u);
    fx_ptp_put32(req2 + 4, FX_PTP_VERSION | (FX_PTP_Z63_DEBUG << 16));
    fx_ptp_put64(req2 + 8, sess);
    fx_ptp_put32(req2 + 16, 2u); fx_ptp_put32(req2 + 20, 32u);
    memcpy(req2 + FX_PTP_HEADER, "FDBG", 4u);
    fx_ptp_put32(req2 + 28, fx_ptp_crc(req2, sizeof(req2)));
    assert(fx_ptp_submit(&g_ptp, req2, sizeof(req2)) == FX_PTP_OK);
    FxServiceReply nxt2 = call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0);
    FxZ63DebugControlPtpRequest pr2; memcpy(&pr2, nxt2.data, sizeof(pr2));
    g_read_calls = 0u; g_last_read_len = 0u;
    memset(&bf, 0, sizeof(bf));
    bf.session = pr2.session; bf.generation = pr2.generation; bf.request_id = pr2.request_id;
    bf.handle = bh; bf.offset = 0u; bf.length = 32768u; bf.total_hint = 32768u;
    bf.echoed_id = 88u; bf.status = FX_Z63_DEBUG_FS_READ_CHUNK; bf.flags = 1u;
    br = call_raw(token, &cookie, FX_Z63_DBG_IO_BULK_READ_FD_COMMIT, &bf, sizeof(bf));
    assert((uint32_t)br.value[0] == FX_Z63_DEBUG_OK && (uint32_t)br.value[1] == FX_PTP_OK);
    assert(g_read_calls == 1u && g_last_read_len == 32768u);
    uint8_t *big_fetch = (uint8_t *)malloc(FX_PTP_HEADER + 64u + 32768u); assert(big_fetch);
    assert(fx_ptp_fetch(&g_ptp, sess, 2u, 0u, big_fetch, FX_PTP_HEADER + 64u + 32768u, &fb) == FX_PTP_OK);
    assert(fb == FX_PTP_HEADER + 32u + 16u + 32768u);
    assert(fx_ptp_get32(big_fetch + FX_PTP_HEADER + 32u + 4u) == 32768u);
    assert(fx_ptp_get32(big_fetch + FX_PTP_HEADER + 32u + 8u) == 32768u);
    assert(memcmp(big_fetch + FX_PTP_HEADER + 32u + 16u, g_files[bi].data, 32768u) == 0);
    free(big_fetch);
    /* Single-call digest on 32 KiB file takes exactly 1 read syscall. */
    g_read_calls = 0u; g_last_read_len = 0u;
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_DIGEST_FD, bh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(fx_ptp_get32(rep.data + 0) == 32768u && g_read_calls == 2u && g_last_read_len == 32768u);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_CLOSE, bh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);

    /* Capture requires one stable menu plane. Transfer reads the frozen RAM copy. */
    display_tuple();
    _Static_assert(sizeof(FxZ63DebugControlState) == 216u, "C2.01 debug control size");
    {
#define CAPTURE_GUARD() put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep)
        const uint32_t frame = (uint32_t)(sizeof(g_color) + sizeof(g_alpha));
        const uint32_t total = PORT_MEMORY_RESERVE, piece = PORT_MEMORY_RESERVE_PIECE;
        g_take.session = 7u;
        for (uint32_t phase = FX_Z63_RECORDING_IDLE; phase <= FX_Z63_RECORDING_FINISHING; ++phase) {
            g_take.phase = phase;
            assert(CAPTURE_GUARD() == FX_Z63_DEBUG_BUSY);
            assert(!g_fs.debug->screen_pixels && !g_pool_calls);
        }
        g_take = (FxZ63RecordingSnapshot){0};
        g_pool_total = g_pool_largest = 0u;
        assert(CAPTURE_GUARD() == FX_Z63_DEBUG_NOT_READY);
        g_pool_total = total + frame + 31u;
        g_pool_largest = piece + frame + 32u;
        assert(CAPTURE_GUARD() == FX_Z63_DEBUG_NO_SPACE);
        ++g_pool_total; --g_pool_largest;
        assert(CAPTURE_GUARD() == FX_Z63_DEBUG_NO_SPACE);
        ++g_pool_largest;
        /* Reserve is rechecked after allocation and again before publication. */
        for (uint32_t at = 2u; at <= 3u; ++at) {
            g_pool_calls = 0u; g_change_at = at;
            g_after_total = total - 1u; g_after_largest = piece;
            assert(CAPTURE_GUARD() == FX_Z63_DEBUG_NO_SPACE && !g_fs.debug->screen_pixels);
            g_pool_calls = 0u;
            g_after_total = total; g_after_largest = piece - 1u;
            assert(CAPTURE_GUARD() == FX_Z63_DEBUG_NO_SPACE && !g_fs.debug->screen_pixels);
            g_pool_calls = 0u; g_change_at = 0u; g_begin_at = at;
            assert(CAPTURE_GUARD() == FX_Z63_DEBUG_BUSY && !g_fs.debug->screen_pixels);
            g_begin_at = 0u; g_take = (FxZ63RecordingSnapshot){0};
        }
        g_pool_calls = 0u; g_change_at = 2u;
        g_after_total = total; g_after_largest = piece;
        assert(CAPTURE_GUARD() == FX_Z63_DEBUG_OK && g_fs.debug->screen_pixels);
        g_take = (FxZ63RecordingSnapshot){7u, FX_Z63_RECORDING_PREPARE};
        fx_z63_debug_ctrl_on_tick(&g_port, sess, atomic_load(&g_ptp.generation), 1);
        assert(!g_fs.debug->screen_pixels);
        g_take = (FxZ63RecordingSnapshot){0};
        g_change_at = 0u; g_pool_total = 6u << 20; g_pool_largest = 4u << 20;
#undef CAPTURE_GUARD
    }
    g_lcd[0x2640u / 4u] = 3u;
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_NOT_READY);
    g_lcd[0x2640u / 4u] = 1u;
    g_lcd[0x2684u / 4u] = 1u;
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_NOT_READY);
    g_lcd[0x2684u / 4u] = 0u;
    memset(g_alpha, 0, sizeof(g_alpha));
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_NOT_READY);
    g_lcd[0x100u / 4u] = 3u;
    memset(g_alpha, 254, sizeof(g_alpha));
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    const uint32_t frame_id = fx_ptp_get32(rep.data);
    assert(rep.bytes == 24u && frame_id && fx_ptp_get32(rep.data + 4u) == 1024u);
    assert(fx_ptp_get32(rep.data + 8u) == 682u && fx_ptp_get32(rep.data + 16u) == 0x7000u);
    memcpy(g_color, "next", 4u);
    fx_ptp_put32(req2 + 16u, 3u);
    fx_ptp_put32(req2 + 28u, fx_ptp_crc(req2, sizeof(req2)));
    assert(fx_ptp_submit(&g_ptp, req2, sizeof(req2)) == FX_PTP_OK);
    nxt2 = call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0);
    memcpy(&pr2, nxt2.data, sizeof(pr2));
    memset(&bf, 0, sizeof(bf));
    bf.session = pr2.session; bf.generation = pr2.generation; bf.request_id = pr2.request_id;
    bf.handle = frame_id + 1u; bf.length = 4u; bf.status = FX_Z63_DEBUG_SCREENSHOT; bf.echoed_id = 89u;
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_SCREEN_READ_COMMIT, &bf, sizeof(bf)).value[0] == FX_Z63_DEBUG_STALE);
    bf.handle = frame_id; bf.offset = UINT64_MAX;
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_SCREEN_READ_COMMIT, &bf, sizeof(bf)).value[0] == FX_Z63_DEBUG_ARGUMENT);
    bf.offset = 0u;
    fx_port_media_lost = 1u;
    br = call_raw(token, &cookie, FX_Z63_DBG_IO_SCREEN_READ_COMMIT, &bf, sizeof(bf));
    fx_port_media_lost = 0u;
    assert(br.value[0] == FX_Z63_DEBUG_OK && br.value[1] == FX_PTP_OK);
    assert(fx_ptp_fetch(&g_ptp, sess, 3u, 0u, fetched, sizeof(fetched), &fb) == FX_PTP_OK);
    assert(fb == FX_PTP_HEADER + 32u + 16u + 4u);
    assert(fx_ptp_get32(fetched + FX_PTP_HEADER + 4u) ==
           (FX_Z63_DEBUG_SCREENSHOT << 16 | FX_Z63_DEBUG_PROTOCOL_VERSION));
    assert(fx_ptp_get32(ch + 8u) == sizeof(g_color) + sizeof(g_alpha));
    assert(memcmp(ch + 16u, "menu", 4u) == 0);
    /* A tail read does not close the token. A new job may request that
     * exact tail again, then return to a previously read head chunk. */
    for (uint32_t id = 4u; id <= 6u; ++id) {
        fx_ptp_put32(req2 + 16u, id);
        fx_ptp_put32(req2 + 28u, fx_ptp_crc(req2, sizeof(req2)));
        assert(fx_ptp_submit(&g_ptp, req2, sizeof(req2)) == FX_PTP_OK);
        nxt2 = call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0);
        memcpy(&pr2, nxt2.data, sizeof(pr2));
        bf.request_id = pr2.request_id;
        bf.offset = id == 6u ? 0u : sizeof(g_color) + sizeof(g_alpha) - 4u;
        br = call_raw(token, &cookie, FX_Z63_DBG_IO_SCREEN_READ_COMMIT, &bf, sizeof(bf));
        assert(br.value[0] == FX_Z63_DEBUG_OK && br.value[1] == FX_PTP_OK);
        assert(fx_ptp_fetch(&g_ptp, sess, id, 0u, fetched, sizeof(fetched), &fb) == FX_PTP_OK);
        assert(fx_ptp_get32(ch) == bf.offset && g_fs.debug->screen_pixels);
        if (id == 6u) assert(memcmp(ch + 16u, "menu", 4u) == 0);
        else assert(fx_ptp_get32(ch + 16u) == UINT32_C(0xfefefefe));
    }
    g_take = (FxZ63RecordingSnapshot){7u, FX_Z63_RECORDING_ACTIVE};
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_SCREEN_READ_COMMIT, &bf, sizeof(bf)).value[0] == FX_Z63_DEBUG_BUSY);
    assert(!g_fs.debug->screen_pixels);
    g_take = (FxZ63RecordingSnapshot){0};
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_SCREEN_READ_COMMIT, &bf, sizeof(bf)).value[0] == FX_Z63_DEBUG_STALE);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_SCREEN_CAPTURE, 0, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_OK);
    assert(g_fs.debug->screen_pixels && fx_ptp_get32(rep.data) != frame_id);

    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0, 0, "BIG.BIN", 7u, &rep) == FX_Z63_DEBUG_OK);
    bh = (uint32_t)rep.data[0];
    int32_t stale_fd = g_fs.debug->raw_fds[bh - 1u];
    fx_port_media_lost = 1u;
    bf.handle = bh; bf.length = 32768u;
    br = call_raw(token, &cookie, FX_Z63_DBG_IO_BULK_READ_FD_COMMIT, &bf, sizeof(bf));
    assert(br.value[0] == FX_Z63_DEBUG_NOT_READY);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_SEEK, bh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_NOT_READY);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_READ, bh, 4, 0, 0, 0, &rep) == FX_Z63_DEBUG_NOT_READY);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_MKDIR, 0, 0, 0, "NEW", 3u, &rep) == FX_Z63_DEBUG_NOT_READY);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_CLOSE, bh, 0, 0, 0, 0, &rep) == FX_Z63_DEBUG_NOT_READY);
    assert(g_fs.debug->raw_fds[bh - 1u] < 0 && g_fd_map[stale_fd] == bi);
    assert(g_read_calls == 2u && rep.bytes == 0u && find_file("NEW") < 0);

    atomic_store(&g_ptp.locked, 1u);
    fx_z63_debug_ctrl_on_disconnect(&g_port);
    assert(!g_fs.debug->screen_pixels);
    assert(!fx_z63_debug_session());
    assert(atomic_load(&g_fs.debug->cleanup_pending));
    atomic_store(&g_ptp.locked, 0u);
    fx_ptp_disconnect(&g_ptp);
    fx_z63_debug_ctrl_on_tick(&g_port, sess, atomic_load(&g_ptp.generation), 1);
    assert(fx_z63_debug_ctrl_quiesced(&g_port));
    assert(!atomic_load(&g_fs.debug->cleanup_pending));
    assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK && fx_z63_debug_session());
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_CALL, 0, 0, token, &cookie, &probe, &rep) == FX_STATE);
    fx_port_media_lost = 0u;
    assert(call_raw(token, &cookie, FX_Z63_DBG_IO_PTP_NEXT, 0, 0).value[0] == FX_PTP_EMPTY);
    assert(put_io(token, &cookie, FX_Z63_DBG_IO_FS_OPEN, FX_Z63_FS_MODE_READ, 0, 0, "BIG.BIN", 7u, &rep) == FX_Z63_DEBUG_OK);
    FxZ63DebugControlCall digest = {0};
    digest.command = FX_Z63_DBG_IO_FS_DIGEST_FD;
    digest.arg0 = rep.data[0];
    probe.arg[2] = digest.command;
    probe.bytes = sizeof(digest);
    memcpy(probe.data, &digest, sizeof(digest));
    disconnect_on_read = 1;
    g_read_calls = 0u;
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_CALL, 0, 0, token, &cookie, &probe, &rep) == FX_STATE);
    assert(g_read_calls == 1u && fx_z63_debug_ctrl_quiesced(&g_port));
    assert(fx_ptp_hello(&g_ptp, hello) == FX_PTP_OK && fx_z63_debug_session());
    fx_z63_debug_ctrl_on_revoke(&g_port);
    assert(!fx_z63_debug_session());

    /* 8. Detach closes all open raw handles and releases bulk buffers. */
    assert(fx_z63_debug_ctrl_resource(0, FX_RESOURCE_DETACH, 0, 0, token, &cookie, 0, 0) == FX_OK);
    assert(cookie == 0u && fx_z63_debug_ctrl_quiesced(&g_port) == 1);
    fx_z63_debug_ctrl_free(&g_port, &g_fs);
    printf("Z63 THIN DEBUG CONTROL V2 HOST TEST PASS\n");
    return 0;
}
'''


class Z63DebugControlHostTests(unittest.TestCase):
    def test_plan_a_abi_matches_plugins_repo(self) -> None:
        if PLUGINS_DBG_INC is None or not PLUGINS_DBG_INC.is_dir():
            self.skipTest("FENESTRA_PLUGINS_DIR not set or debug_bridge include dir missing")
        for name in ("fenestra_debug_control.h", "z63_debug_bridge.h"):
            self.assertEqual(
                (ROOT / "include" / name).read_text(encoding="utf-8"),
                (PLUGINS_DBG_INC / name).read_text(encoding="utf-8"),
                f"ABI header drift: {name}",
            )

    def test_thin_control_interface_and_bulk_fd_bridge(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("C compiler unavailable")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "platform_port_profile.h").write_text(STUB_PROFILE, encoding="utf-8")
            src = tdir / "harness.c"
            src.write_text(HARNESS, encoding="utf-8")
            exe = tdir / ("harness.exe" if os.name == "nt" else "harness")
            cmd = [
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-DFX_Z63_SHUTDOWN_CLEANUP=1", "-DFX_PORT_SHIM_TEST",
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f"-I{tdir}", f"-I{ROOT / 'include'}", f"-I{ROOT / 'src/platform/common'}",
                f"-I{ROOT / 'src/platform/z63_c201'}",
                str(src),
                str(ROOT / "src/ptp.c"),
                str(ROOT / "src/memory.c"),
                str(ROOT / "src/sha256.c"),
                str(ROOT / "src/platform/z63_c201/z63_debug_control.c"),
                str(ROOT / "src/platform/z63_c201/z63_debug_fs_io.c"),
                str(ROOT / "src/platform/z63_c201/z63_debug_proto.c"),
                str(ROOT / "src/platform/z63_c201/z63_debug_screen.c"),
                "-o", str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f"compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"test failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
