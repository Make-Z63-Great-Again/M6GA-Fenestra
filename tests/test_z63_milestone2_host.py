"""Host unit tests for Milestone 2A Z6III gate, menu2, callback, and file services."""
from __future__ import annotations

import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/platform/z63_c201/z63_features.h"
#include "fenestra_resources.h"

#include "src/platform/z63_c201/module_services/core/power_status.h"
static PowerReading battery;
static int ready = 1;
int fx_z63_app_ready(void) { return ready; }
FxCardMountState fx_card_port_boot_status(void) { return ready ? FX_CARD_MOUNT_READY : FX_CARD_MOUNT_PENDING; }
void power_status_read(PowerReading *p) { *p = battery; }
static FxPortState g_port;
static FxZ63FeatureState g_fs;
static unsigned sdr_revocations;
void fx_z63_photo_tools_sdr_revoke(void) { ++sdr_revocations; }
static FxPtp g_ptp;
static int g_font_detached;
static int g_linux_revoked;
static int g_ptp_enabled;
static int32_t g_open_fd = -1;
static char last_path[80];
_Atomic uint32_t fx_port_media_lost;
static uint8_t g_mock_file[Z63_GATE_V7_BYTES + 1u];
static unsigned gate_opens, gate_reads, gate_writes;
static uint32_t g_mock_file_len;
static int g_fail_save, g_fail_promote;
static uint8_t dev_file[17], dev_tmp[17];
static uint32_t dev_len, dev_tmp_len;
static unsigned dev_opens, dev_reads, dev_writes;
static int dev_fail_open, dev_fail_write, dev_fail_promote, dev_err;

uint32_t test_card_dir_open(const char *p, int32_t *fd) { (void)p; (void)fd; return 1u; }
uint32_t test_card_dir_close(int32_t fd) { (void)fd; return 1u; }
static int32_t mock_open(const char *p, uint32_t f, uint32_t a) {
    (void)f; (void)a;
    if (p && strstr(p, "S_236BBD.DEV")) { ++dev_opens; return dev_err ? dev_err : dev_len ? 44 : (int32_t)UINT32_C(0x80000010); }
    if (p && strstr(p, "S_236BBD.DTP")) {
        if (dev_fail_open) return -1;
        if (!f && !dev_tmp_len) return (int32_t)UINT32_C(0x80000010);
        return 45;
    }
    if (strstr(p, "GATE.")) ++gate_opens;
    snprintf(last_path, sizeof(last_path), "%s", p);
    if (p && strstr(p, "GATE.NEW")) return g_fail_save ? -1 : 42;
    if (p && strstr(p, "TEST")) return 43;
    if (p && strstr(p, "GATE.CFG") && g_mock_file_len) return 41;
    return -1;
}
static uint32_t mock_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) {
    if (fd == 44) {
        ++dev_reads; uint32_t c = n < dev_len ? n : dev_len;
        memcpy(buf, dev_file, c); *done = c; return 0u;
    }
    if (fd == 41) ++gate_reads;
    uint32_t c = n < g_mock_file_len ? n : g_mock_file_len;
    memcpy(buf, g_mock_file, c);
    *done = c;
    return 0u;
}
static uint32_t mock_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x) {
    if (fd == 45) {
        ++dev_writes; if (dev_fail_write) { *done = 0; return 1u; }
        uint32_t c = n < sizeof(dev_tmp) ? n : (uint32_t)sizeof(dev_tmp);
        memcpy(dev_tmp, buf, c); dev_tmp_len = c; *done = c; return 0u;
    }
    if (fd == 42) ++gate_writes;
    (void)x;
    uint32_t c = n <= sizeof(g_mock_file) ? n : (uint32_t)sizeof(g_mock_file);
    memcpy(g_mock_file, buf, c);
    g_mock_file_len = c;
    *done = c;
    return 0u;
}
static uint32_t mock_close(int32_t fd) { (void)fd; g_open_fd = -1; return 0u; }
static uint32_t mock_unlink(const char *p) {
    if (strstr(p, "S_236BBD.DEV")) dev_len = 0;
    else if (strstr(p, "S_236BBD.DTP")) dev_tmp_len = 0;
    return 0u;
}
static uint32_t mock_rename(const char *a, const char *b) {
    if (strstr(a, "S_236BBD.DTP") && strstr(b, "S_236BBD.DEV")) {
        if (dev_fail_promote) return 1u;
        memcpy(dev_file, dev_tmp, dev_tmp_len); dev_len = dev_tmp_len; return 0u;
    }
    if (g_fail_promote && strstr(b, "GATE.CFG")) {
        g_mock_file_len = 0; /* Old name unlinked, temporary file not promoted. */
        return 1u;
    }
    return 0u;
}

FxPortState *fx_port_state(void) { return &g_port; }
const FxPortHal *fx_port_hal(void) { abort(); }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return &g_ptp; }
void fx_ptp_enable(FxPtp *p, int on) { (void)p; g_ptp_enabled = on; }
void fx_linux_revoke(void) { g_linux_revoked = 1; }
void fx_z63_font_detach(FxPortState *s) { (void)s; g_font_detached = 1; }
void fx_z63_module_services_stop_all(void) {}
void fx_z63_rewrite_resume(void) {}
int fx_z63_opengate_can_toggle(void) { return 1; }
void fx_z63_module_services_tick(void) {}

/* Satisfy FX_PORT_CARD_* indirect calls by overriding pointers in host test via wrapper macros. */
#define MOCK_IO_DEFINED 1
'''

# To avoid executing raw firmware hex addresses from FX_PORT_CARD_READ/WRITE/CLOSE on host,
# we test the pure/service functions directly with a tiny platform_port_profile.h stub!
STUB_PROFILE = r'''
#ifndef FX_PLATFORM_PORT_PROFILE_H
#define FX_PLATFORM_PORT_PROFILE_H
#include <stdint.h>
int32_t test_card_open(const char *p, uint32_t f, uint32_t a);
uint32_t test_card_unlink(const char *p);
uint32_t test_card_rename(const char *a, const char *b);
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done);
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x);
uint32_t test_card_close(int32_t fd);
#define FX_PORT_CARD_READ ((uintptr_t)test_card_read)
#define FX_PORT_CARD_WRITE ((uintptr_t)test_card_write)
#define FX_PORT_CARD_CLOSE ((uintptr_t)test_card_close)
uint32_t test_card_dir_open(const char *p, int32_t *fd);
uint32_t test_card_dir_close(int32_t fd);
#define FX_PORT_CARD_DIR_OPEN ((uintptr_t)test_card_dir_open)
#define FX_PORT_CARD_DIR_CLOSE ((uintptr_t)test_card_dir_close)
#define FX_PORT_CARD_DIR_NEXT ((uintptr_t)0)
#define FX_PORT_CARD_OPEN ((uintptr_t)test_card_open)
#define FX_PORT_CARD_UNLINK ((uintptr_t)test_card_unlink)
#define FX_PORT_CARD_RENAME ((uintptr_t)test_card_rename)
#define FX_PORT_HEAP_ALLOCATE ((uintptr_t)0)
#define FX_PORT_HEAP_RELEASE ((uintptr_t)0)
#define FX_PORT_TASK_DELAY ((uintptr_t)0)
#define FX_PORT_SETUP_PAGE_ID 690u
#define FX_PORT_SETUP_STOCK_ROW_COUNT 50u
#define FX_PORT_SETUP_TEMPLATE_ROW_INDEX 47u
#define FX_PORT_SETUP_TEMPLATE_TEXT_ID 912u
#define FX_PORT_STOCK_TEXT_COUNT 3285u
#define FX_PORT_STOCK_LANGUAGE_COUNT 29u
#define FX_PORT_SETUP_DESCRIPTOR 0u
#define FX_PORT_FONT_MAP_ROOT 0u
#define FX_PORT_TEXT_ATTR_ROOT 0u
#define FX_PORT_MENU_NAV_TABLE 0u
#define FX_PORT_MENU_STAY_SELECTOR 0u
#define FX_PORT_GUI_MUTEX 0u
#define FX_PORT_MENU_NAVIGATE_GROUP 0u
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
#define FX_TARGET_BOOT_DRIVE 'B'
#endif
'''

MAIN_TEST = r'''
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return 0; }
void fx_port_worker_park(FxPortModuleWorker *w, int paused) { (void)w; (void)paused; }
FxResult fx_port_start_deferred(FxPortState *s, uint32_t i, uint32_t t, FxDemandCheck v) {
    (void)s; (void)i; (void)t; (void)v; return FX_CAPABILITY;
}
int32_t test_card_open(const char *p, uint32_t f, uint32_t a) { return mock_open(p, f, a); }
uint32_t test_card_unlink(const char *p) { return mock_unlink(p); }
uint32_t test_card_rename(const char *a, const char *b) { return mock_rename(a, b); }
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) { return mock_read(fd, buf, n, done); }
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x) { return mock_write(fd, buf, n, done, x); }
uint32_t test_card_close(int32_t fd) { return mock_close(fd); }

static void fix_crc(uint8_t *rec, uint32_t bytes) {
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0; i < bytes - 4u; ++i) {
        crc ^= rec[i];
        for (uint32_t b = 0; b < 8u; ++b)
            crc = (crc >> 1) ^ ((uint32_t)(-(int32_t)(crc & 1u)) & 0xedb88320u);
    }
    crc = ~crc;
    memcpy(rec + bytes - 4u, &crc, 4u);
}

static void set_record_version(uint8_t *rec, char version) {
    rec[4] = version;
    fix_crc(rec, Z63_GATE_RECORD_BYTES);
}

FxWorkerWait *fx_port_core_loader_wait(FxPortState *s) { (void)s; return 0; }
void fx_worker_wait_signal(void *w) { (void)w; assert(0); }


/* Only the on-camera menu can persist a provisioned profile. */

static void dev_record(uint32_t on) {
    memset(dev_file, 0, sizeof(dev_file)); memcpy(dev_file, "FXDEV01", 7);
    dev_file[8] = (uint8_t)on; dev_file[9] = (uint8_t)(on >> 8);
    dev_file[10] = (uint8_t)(on >> 16); dev_file[11] = (uint8_t)(on >> 24);
    fix_crc(dev_file, 16); dev_len = 16;
}
static void dev_boot(void) {
    memset(&g_port, 0, sizeof(g_port)); memset(&g_fs, 0, sizeof(g_fs));
    g_port.feature_state = &g_fs; ready = 1; atomic_store(&fx_port_media_lost, 0u);
    fx_z63_gate_init(&g_fs); atomic_store(&g_port.boot_settled, 1u);
    atomic_store(&g_fs.gate.booted, 1u); atomic_store(&g_fs.gate.master_on, 1u);
    atomic_store(&g_fs.gate.enabled_mask, UINT64_C(0x390ac081004092));
    atomic_store(&g_fs.gate.next_mask, UINT64_C(0x390ac081004092));
    atomic_store(&g_fs.debug_slot, 1u);
    assert(!fx_z63_gate_record_encode(1, g_fs.gate.enabled_mask, g_mock_file));
    g_mock_file_len = Z63_GATE_RECORD_BYTES; g_fs.gate.on_card_bytes = g_mock_file_len;
    memcpy(g_fs.gate.on_card, g_mock_file, g_mock_file_len);
    dev_tmp_len = 0; dev_opens = dev_reads = dev_writes = 0;
    dev_err = dev_fail_open = dev_fail_write = dev_fail_promote = 0;
}
#ifdef FX_Z63_TEST_CARD_MASK
static void test_dev_default(void) {
    dev_len = 0; dev_boot();
    unsigned cfg = gate_writes;
    fx_z63_dev_profile_poll(&g_port);
    assert(g_fs.gate.dev_mode && g_fs.gate.dirty && !dev_writes);
    assert(!fx_z63_gate_save_to_card(&g_port) && dev_len == 16 && dev_file[8] == 1);
    assert(!g_fs.gate.dirty && !memcmp(g_mock_file,g_fs.gate.on_card,24) && gate_writes == cfg);
    dev_boot(); fx_z63_dev_profile_poll(&g_port);
    assert(g_fs.gate.dev_mode && !g_fs.gate.dirty);
    assert(!fx_z63_gate_dev_menu(&g_port, 0) && !fx_z63_gate_save_to_card(&g_port));
    dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_len = 0; dev_boot(); dev_tmp_len = 16;
    fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_boot(); g_fs.gate.on_card[12] ^= 1; fix_crc(g_fs.gate.on_card, 24);
    fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_boot(); dev_file[8] = 1; dev_len = 9;
    fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_len = 0; dev_boot(); assert(!fx_z63_gate_set_master(&g_port, 0));
    assert(!fx_z63_gate_save_to_card(&g_port) && dev_len == 16 && dev_file[8] == 0);
    assert(!fx_z63_gate_set_master(&g_port, 1));
    fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    printf("TEST CARD DEFAULT PASS\n");
}
#endif
static void test_dev_profile(void) {
    /* No I/O at all until every boot condition is satisfied. */
    dev_record(1); dev_boot(); ready = 0;
    fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0 && !g_fs.gate.dev_mode);
    ready = 1; atomic_store(&g_port.boot_settled, 0u);
    fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0);
    atomic_store(&g_port.boot_settled, 1u); atomic_store(&g_fs.gate.booted, 0u);
    fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0);
    atomic_store(&g_fs.gate.booted, 1u); atomic_store(&g_fs.gate.master_on, 0u);
    fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0);
    atomic_store(&g_fs.gate.master_on, 1u); atomic_store(&g_fs.gate.enabled_mask, Z63_GATE_DEFAULT_MASK);
    fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0);
    atomic_store(&g_fs.gate.enabled_mask, UINT64_C(0x390ac081004092));
    g_fs.gate.on_card_bytes = 0u; fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0);
    g_fs.gate.on_card_bytes = g_mock_file_len; atomic_store(&fx_port_media_lost, 1u);
    fx_z63_dev_profile_poll(&g_port); assert(dev_opens == 0);
    atomic_store(&fx_port_media_lost, 0u);
    fx_z63_dev_profile_poll(&g_port); assert(g_fs.gate.dev_mode == 1u && dev_reads == 1u);
    fx_z63_dev_profile_poll(&g_port); assert(dev_reads == 1u);

    /* Missing, truncated, corrupt and out-of-range records stay session-only. */
    dev_len = 0; dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_record(1); dev_len = 15; dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_record(1); dev_file[12] ^= 1; dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_record(2); dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_record(1); dev_file[16] = 0; dev_len = 17; dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);

    /* Non-menu changes never persist. Menu changes persist both states, leaving other bits alone. */
    dev_record(1); dev_boot(); fx_z63_dev_profile_poll(&g_port);
    uint64_t old = atomic_load(&g_fs.gate.enabled_mask), oldnext = atomic_load(&g_fs.gate.next_mask);
    assert(!fx_z63_gate_set_dev_mode(&g_port, 0));
    assert(!fx_z63_gate_save_to_card(&g_port)); assert(dev_file[8] == 1 && dev_writes == 0);
    assert(!fx_z63_gate_dev_menu(&g_port, 0)); assert(!fx_z63_gate_save_to_card(&g_port));
    assert(dev_len == 16 && dev_file[8] == 0);
    assert(atomic_load(&g_fs.gate.enabled_mask) == old && atomic_load(&g_fs.gate.next_mask) == oldnext);
    dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    assert(!fx_z63_gate_dev_menu(&g_port, 1)); assert(!fx_z63_gate_save_to_card(&g_port));
    assert(dev_len == 16 && dev_file[8] == 1);
    dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(g_fs.gate.dev_mode);

    /* Failed writing preserves the prior complete preference and reports a failure. */
    dev_fail_open = 1; assert(!fx_z63_gate_dev_menu(&g_port, 0));
    assert(fx_z63_gate_save_to_card(&g_port) != Z63_GATE_OK);
    assert(dev_len == 16 && dev_file[8] == 1);
    dev_fail_open = 0; assert(!fx_z63_gate_save_to_card(&g_port)); assert(dev_file[8] == 0);

    /* Master-off and restore factory clear future automatic activation. */
    assert(!fx_z63_gate_dev_menu(&g_port, 1)); assert(!fx_z63_gate_save_to_card(&g_port));
    assert(!fx_z63_gate_set_master(&g_port, 0)); assert(!fx_z63_gate_save_to_card(&g_port));
    assert(dev_len == 0 || dev_file[8] == 0);
    dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    dev_record(1); dev_boot(); fx_z63_dev_profile_poll(&g_port);
    assert(!fx_z63_gate_restore_factory(&g_port)); assert(!fx_z63_gate_save_to_card(&g_port));
    assert(dev_len == 0 || dev_file[8] == 0);
    dev_boot(); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);
    /* The real FXGT6 13-module record must stay identical across both choices. */
    dev_record(1); dev_boot(); fx_z63_dev_profile_poll(&g_port);
    uint8_t original[Z63_GATE_RECORD_BYTES]; memcpy(original, g_mock_file, sizeof(original));
    unsigned cfg_writes = gate_writes;
    assert(!fx_z63_gate_dev_menu(&g_port, 0));
    dev_fail_write = 1; assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE);
    assert(g_fs.gate.dirty && g_fs.gate.save_error && dev_file[8] == 1 && !g_fs.gate.dev_mode);
    dev_fail_write = 0; assert(!fx_z63_gate_save_to_card(&g_port)); assert(dev_file[8] == 0);
    assert(!fx_z63_gate_dev_menu(&g_port, 1));
    dev_fail_promote = 1; assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE);
    assert(dev_len == 0 && g_fs.gate.dirty && g_fs.gate.dev_disk == Z63_DEV_UNCERTAIN);
    dev_fail_promote = 0; assert(!fx_z63_gate_dev_menu(&g_port, 0));
    assert(!fx_z63_gate_save_to_card(&g_port)); assert(dev_len == 16 && dev_file[8] == 0);
    assert(!memcmp(original, g_mock_file, sizeof(original)) && cfg_writes == gate_writes);

    /* A master-off boot may have no debug slot and no poll before the next save. */
    dev_record(1); dev_boot();
    assert(!fx_z63_gate_record_encode(0, UINT64_C(0x390ac081004092), g_mock_file));
    fx_z63_gate_init(&g_fs); fx_z63_gate_boot_from_card(&g_port);
    assert(!g_fs.gate.master_on && g_fs.gate.booted);
    assert(!fx_z63_gate_set_master(&g_port, 1));
    assert(!fx_z63_gate_save_to_card(&g_port));
    assert(!g_fs.gate.dev_mode && dev_len == 16 && dev_file[8] == 0);
    fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode);

    /* Reset must also reach the optional setting when it precedes the first poll. */
    dev_record(1); dev_boot(); assert(!fx_z63_gate_restore_factory(&g_port));
    assert(!fx_z63_gate_save_to_card(&g_port)); assert(dev_len == 16 && dev_file[8] == 0);
    assert(!g_fs.gate.dev_mode);

    /* Retry a transient read once. Missing and corrupt files are final for this boot. */
    dev_record(1); dev_boot(); dev_err = -1; fx_z63_dev_profile_poll(&g_port);
    assert(!g_fs.gate.dev_mode && dev_opens == 1); dev_err = 0;
    fx_z63_dev_profile_poll(&g_port); assert(g_fs.gate.dev_mode && dev_opens == 2);
    dev_record(1); dev_boot(); dev_err = -1;
    for (int i = 0; i < 10; i++) fx_z63_dev_profile_poll(&g_port);
    assert(!g_fs.gate.dev_mode && dev_opens == 2);
    dev_len = 0; dev_boot(); fx_z63_dev_profile_poll(&g_port);
    dev_record(1); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode && dev_opens == 1);
    dev_record(1); dev_file[15] ^= 1; dev_boot(); fx_z63_dev_profile_poll(&g_port);
    dev_record(1); fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode && dev_opens == 1);

    /* A locally queued OFF supersedes the old ON even before loader settlement. */
    dev_record(1); dev_boot(); g_port.boot_settled = 0;
    assert(!fx_z63_gate_set_master(&g_port, 0));
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE && g_fs.gate.dirty);
    assert(!dev_opens && dev_file[8] == 1);
    g_port.boot_settled = 1; assert(!fx_z63_gate_save_to_card(&g_port)); assert(dev_file[8] == 0);
    dev_record(1); dev_boot(); g_fs.gate.catalog_mask = Z63_GATE_DEBUG_MODULE;
    g_fs.gate.next_mask &= ~Z63_GATE_DEBUG_MODULE;
    fx_z63_dev_profile_poll(&g_port); assert(!g_fs.gate.dev_mode && !dev_opens);

}

static void test_gate(void) {
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    g_port.feature_state = &g_fs;
    fx_z63_gate_init(&g_fs);
    assert(fx_z63_gate_safe_format(&g_port, 1));
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STATE);
    fx_z63_gate_boot_from_card(&g_port);
    assert(fx_z63_gate_safe_format(&g_port, 0));

    uint8_t rec[Z63_GATE_RECORD_BYTES];
    assert(fx_z63_gate_record_encode(1, Z63_GATE_DEFAULT_MASK | Z63_GATE_VOLATILE_DEV_MASK, rec) == Z63_GATE_OK);
    int m = 0; uint64_t mask = 0;
    assert(fx_z63_gate_record_decode(rec, sizeof(rec), &m, &mask) == Z63_GATE_OK);
    assert(m == 1);
    assert(mask == Z63_GATE_DEFAULT_MASK);
    assert((mask & Z63_GATE_VOLATILE_DEV_MASK) == 0u);

    const uint64_t extra = (UINT64_C(1) << 40) | (UINT64_C(1) << 53);
    assert(!fx_z63_gate_record_encode(1, Z63_GATE_V5_MASK | extra | Z63_GATE_VOLATILE_DEV_MASK, rec));
    assert(!memcmp(rec, "FXGT6", 5) && !fx_z63_gate_record_decode(rec, sizeof(rec), &m, &mask));
    assert(mask == (Z63_GATE_V5_MASK | extra));
    set_record_version(rec, '5');
    assert(!fx_z63_gate_record_decode(rec, sizeof(rec), &m, &mask) && mask == Z63_GATE_V5_MASK);

    /* Alpha 5 must recognize both WLM names without allocating a second gate. */
    uint32_t bit = 0u;
    assert(fx_z63_gate_lookup_code(&g_fs, "nraw_opengate") == 30u);
    assert(fx_z63_gate_lookup_code(&g_fs, "opengate.mode") == 30u);
    assert(fx_z63_gate_code_bit(30u, &bit) && bit == 26u);
    assert(!fx_z63_gate_get_feature(&g_fs, 30u));
    assert(fx_z63_gate_set_feature(&g_port, Z63_MENU2_GATE_BASE + 26u, 1) == Z63_GATE_ERR_NOT_FOUND);
    assert(fx_z63_gate_set_feature(&g_port, 30u, 1) == Z63_GATE_OK);
    assert(!fx_z63_gate_get_feature(&g_fs, Z63_MENU2_GATE_BASE + 26u));
    uint8_t legacy[Z63_GATE_RECORD_BYTES];
    assert(!fx_z63_gate_record_encode(1, g_fs.gate.enabled_mask, legacy));
    assert(!fx_z63_gate_record_decode(legacy, sizeof(legacy), &m, &mask));
    assert(mask == (Z63_GATE_DEFAULT_MASK | (UINT64_C(1) << 26)));
    assert(!fx_z63_gate_set_feature(&g_port, 30u, 0));

    /* Corrupt CRC rejected */
    rec[20] ^= 0xffu;
    assert(fx_z63_gate_record_decode(rec, sizeof(rec), &m, &mask) != Z63_GATE_OK);

    /* Lookup precedes menu registration. Neither retired IDs nor old dynamic bits opt in. */
    assert(fx_z63_gate_lookup_code(&g_fs, "raw_precapture") == 39u);
    assert(fx_z63_gate_lookup_code(&g_fs, "rawprec.gate") == 39u);
    assert(fx_z63_gate_lookup_code(&g_fs, "item51.nlog_nr") == 40u);
    assert(fx_z63_gate_lookup_code(&g_fs, "org.m6ga.nlog_nr") == 40u);
    assert(fx_z63_gate_lookup_code(&g_fs, "nlog_nr.gate") == 40u);
    assert(fx_z63_gate_lookup_code(&g_fs, "safefmt.gate") == Z63_FEATURE_SAFE_FORMAT);
    assert(fx_z63_gate_lookup_code(&g_fs, "cfgmenu.gate") == Z63_FEATURE_CFGMENU);
    assert(fx_z63_gate_code_bit(39u, &bit) && bit == 38u);
    assert(fx_z63_gate_code_bit(40u, &bit) && bit == 39u);
    assert(!fx_z63_gate_get_feature(&g_fs, 39u) && !fx_z63_gate_get_feature(&g_fs, 40u));
    const uint32_t retired[] = {16u, 18u, 36u, 37u, 38u};
    for (unsigned i = 0; i < 5; ++i)
        assert(fx_z63_gate_set_feature(&g_port, retired[i], 1) == Z63_GATE_ERR_NOT_FOUND);
    const uint64_t old = Z63_GATE_DEFAULT_MASK | (UINT64_C(1) << 15) | (UINT64_C(1) << 17) |
                         (UINT64_C(7) << 35);
    assert(!fx_z63_gate_record_encode(1, old | Z63_GATE_V5_MASK, rec));
    for (char v = '3'; v <= '4'; ++v) {
        set_record_version(rec, v);
        assert(!fx_z63_gate_record_decode(rec, sizeof(rec), &m, &mask));
        assert(m && mask == old);
    }
    assert(!fx_z63_gate_set_feature(&g_port, 39u, 1));
    assert(!fx_z63_gate_get_feature(&g_fs, 40u) && !fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_RAW_QUALITY));
    assert(!fx_z63_gate_set_feature(&g_port, 40u, 1));
    assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_CFGMENU, 1));

    /* Master OFF skips unarmed rollbacks and clears dev_mode; disabling dev_mode keeps USB debug on. */
    g_ptp_enabled = 1;
    assert(fx_z63_gate_set_dev_mode(&g_port, 1) == Z63_GATE_OK);
    assert(atomic_load(&g_fs.gate.dev_mode) == 1u);
    g_linux_revoked = 0;
    assert(fx_z63_gate_set_dev_mode(&g_port, 0) == Z63_GATE_OK);
    assert(atomic_load(&g_fs.gate.dev_mode) == 0u && g_ptp_enabled == 1 && g_linux_revoked == 1);
    assert(fx_z63_gate_set_dev_mode(&g_port, 1) == Z63_GATE_OK);
    g_font_detached = g_linux_revoked = 0;
    assert(fx_z63_gate_set_master(&g_port, 0) == Z63_GATE_OK);
    assert(g_fs.gate.failed_rollback_mask == 0u);
    assert(atomic_load(&g_fs.gate.dev_mode) == 0u && g_ptp_enabled == 0);
    assert(g_linux_revoked == 1);

    FxServiceRequest q = {0}; FxServiceReply a = {0};
    FxZ63GateRequest req = {Z63_FEATURE_SAFE_FORMAT, 0u};
    uint64_t cookie = 1u;
    q.arg[2] = FX_Z63_GATE_GET; q.bytes = sizeof(req); memcpy(q.data, &req, sizeof(req));
    assert(fx_z63_gate_resource(0, FX_RESOURCE_CALL, 0, 0, 0, &cookie, &q, &a) == FX_OK);
    assert(a.value[0] == 1u && !a.value[1] && fx_z63_gate_safe_format(&g_port, 0));

    /* Dev mode strictly gated on master_on (3B) */
    assert(fx_z63_gate_set_dev_mode(&g_port, 1) == Z63_GATE_ERR_GATED);
    assert(atomic_load(&g_fs.gate.dev_mode) == 0u);

    /* Save/boot round-trip on active B: drive */
    assert(fx_z63_gate_set_master(&g_port, 1) == Z63_GATE_OK);
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_OK);
    assert(g_mock_file_len == Z63_GATE_RECORD_BYTES && g_mock_file[4] == '5');
    fx_z63_gate_init(&g_fs);
    atomic_store(&g_fs.gate.booted, 0u);
    fx_z63_gate_boot_from_card(&g_port);
    assert(atomic_load(&g_fs.gate.booted) == 1u);
    assert(atomic_load(&g_fs.gate.master_on) == 1u);
    assert(fx_z63_gate_get_feature(&g_fs, 39u) && fx_z63_gate_get_feature(&g_fs, 40u));
    assert(fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_CFGMENU));
    q.arg[2] = FX_Z63_GATE_SET;
    req.value = 2u;
    memcpy(q.data, &req, sizeof(req));
    assert(fx_z63_gate_resource(0, FX_RESOURCE_CALL, 0, 0, 0, &cookie, &q, &a) == FX_ARGUMENT);
    req.value = 0u;
    memcpy(q.data, &req, sizeof(req));
    assert(fx_z63_gate_resource(0, FX_RESOURCE_CALL, 0, 0, 0, &cookie, &q, &a) == FX_OK);
    assert(!fx_z63_gate_get_feature(&g_fs, req.id_code) && !fx_z63_gate_safe_format(&g_port, 0));
    assert(fx_z63_gate_safe_format(&g_port, 1));
    assert(!fx_z63_gate_safe_format(&g_port, 1));
    atomic_store(&g_fs.gate.saving, 1u);
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE);
    atomic_store(&g_fs.gate.saving, 0u);
    assert(!fx_z63_gate_get_feature(&g_fs, req.id_code));
    g_fail_save = 1;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE);
    assert(atomic_load(&g_fs.gate.dirty) && atomic_load(&g_fs.gate.save_error));
    assert(!fx_z63_gate_get_feature(&g_fs, req.id_code) && !fx_z63_gate_safe_format(&g_port, 0));
    g_fail_save = 0;
    assert(!fx_z63_gate_save_to_card(&g_port));
    fx_z63_gate_init(&g_fs);
    fx_z63_gate_boot_from_card(&g_port);
    assert(!fx_z63_gate_get_feature(&g_fs, req.id_code) && !fx_z63_gate_safe_format(&g_port, 0));
    assert(!fx_z63_gate_restore_factory(&g_port));
    assert(fx_z63_gate_get_feature(&g_fs, req.id_code) && fx_z63_gate_safe_format(&g_port, 0));
    assert(g_fs.gate.enabled_mask == Z63_GATE_DEFAULT_MASK);

    /* One static switch, with no WLM registered, survives a failed save and a reboot. */
    uint8_t row[384] = "fn3";
    strcpy((char *)row + 16, "org.m6ga.fn3"); strcpy((char *)row + 48, "fn3");
    row[80] = 18; row[88] = 1;
    uint64_t launch = 0;
    assert(fx_z63_install_switches(&g_port, row, 1, &launch) == FX_OK && !launch);
    assert(fx_z63_toggle_locked(&g_fs, 0) && g_fs.gate.dirty);
    assert(g_fs.switch_pending == 1 && !g_fs.switch_enable);
    assert(g_fs.gate.enabled_mask == Z63_GATE_DEFAULT_MASK && !g_fs.menu2.slots[0].event_count);
    g_fail_save = 1;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE && g_fs.gate.dirty);
    g_fail_save = 0;
    assert(!fx_z63_gate_save_to_card(&g_port) && !g_fs.gate.save_error && g_mock_file[4] == '6');
    fx_z63_gate_init(&g_fs);
    fx_z63_gate_boot_from_card(&g_port);
    assert(fx_z63_install_switches(&g_port, row, 1, &launch) == FX_OK && launch == 1);
    assert(g_fs.menu2.slots[0].value && !g_fs.menu2.gate_live[0] && !g_fs.gate.dev_mode);
    assert(fx_z63_toggle_locked(&g_fs, 0));
    assert(!fx_z63_gate_save_to_card(&g_port));
    assert(!fx_z63_gate_record_decode(g_mock_file, g_mock_file_len, &m, &mask));
    assert(m && mask == Z63_GATE_DEFAULT_MASK);
    /* Persist the catalog choice even if power is lost before the loader runs. */
    const uint64_t profile = UINT64_C(0x10c0354ee4c2), look = UINT64_C(1) << 49;
    uint8_t photo[384] = "photlook";
    strcpy((char *)photo + 16, "org.m6ga.photo_look"); strcpy((char *)photo + 48, "photo_look");
    photo[80] = FX_Z63_MENU_PLACE_CAT_PHOTO;
    assert(!fx_z63_gate_record_encode(1, profile, g_mock_file));
    for (unsigned boot = 0; boot < 3; ++boot) {
        fx_z63_menu_svc_init(&g_fs);
        fx_z63_gate_init(&g_fs);
        fx_z63_gate_boot_from_card(&g_port);
        assert(g_fs.gate.enabled_mask == (boot == 1 ? profile | look : profile));
        assert(fx_z63_install_switches(&g_port, photo, 1, &launch) == FX_OK && launch == (boot == 1));
        if (boot == 2) break;
        assert(fx_z63_toggle_locked(&g_fs, 0));
        assert(!fx_z63_gate_save_to_card(&g_port));
    }
    fx_z63_menu_svc_init(&g_fs);
    assert(!fx_z63_gate_record_encode(1, Z63_GATE_DEFAULT_MASK, g_mock_file));
    fx_z63_gate_init(&g_fs);
    fx_z63_gate_boot_from_card(&g_port);
}

static uint32_t register_switch(FxPlatformOwner *owner, const char *id, uint32_t place) {
    uint64_t cookie = 1;
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .place = place,
        .control = FX_Z63_MENU2_CONTROL_TOGGLE, .visible = 1, .enabled = 1};
    strcpy(row.id, id);
    FxServiceRequest q = {.bytes = sizeof(row)};
    FxServiceReply a = {0};
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    memcpy(q.data, &row, sizeof(row));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, owner, 99, &cookie, &q, &a) == FX_OK);
    return (uint32_t)a.value[0];
}

static int poll_switch(FxPlatformOwner *owner, uint32_t h) {
    uint64_t cookie = 1;
    FxServiceRequest q = {.bytes = 8};
    FxServiceReply a = {0};
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_EVENT;
    memcpy(q.data, &h, sizeof(h));
    FxResult rc = fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, owner, 99, &cookie, &q, &a);
    if (rc == FX_EMPTY) return -1;
    FxZ63Menu2Event ev;
    assert(rc == FX_OK && a.bytes == sizeof(ev));
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.handle == h && ev.event == FX_Z63_MENU2_CONTROL_TOGGLE);
    return (int)ev.value;
}

static void make_switch(uint8_t *row, const char *stem, const char *id) {
    memset(row, 0, 384);
    strcpy((char *)row, stem);
    snprintf((char *)row + 16, 32, "org.m6ga.%s", id);
    strcpy((char *)row + 48, id);
    row[80] = FX_Z63_MENU_PLACE_CAT_OTHER;
    row[88] = 1;
}

static void cold_gate(void) {
    fx_z63_menu_svc_init(&g_fs);
    fx_z63_gate_init(&g_fs);
    unsigned opens = gate_opens, reads = gate_reads;
    ready = 0;
    fx_z63_gate_boot_from_card(&g_port);
    assert(!g_fs.gate.booted && gate_opens == opens);
    ready = 1;
    fx_z63_gate_boot_from_card(&g_port);
    fx_z63_gate_boot_from_card(&g_port);
    assert(g_fs.gate.booted && gate_opens == opens + 1 && gate_reads == reads + 1);
    assert(!(g_fs.gate.enabled_mask & Z63_PORTABLE_MASK));
}

static void test_portable_switches(void) {
    const uint64_t old = Z63_GATE_DEFAULT_MASK | (UINT64_C(1) << 44);
    assert(!fx_z63_gate_record_encode(1, old, g_mock_file));
    g_mock_file_len = Z63_GATE_RECORD_BYTES;
    g_mock_file[19] = 0xff; /* Old transient bits must not opt in. */
    set_record_version(g_mock_file, '6');
    cold_gate();
    uint8_t rows[11][384];
    uint64_t launch = 0;
    static const char *reserved[] = {"burst_c40", "dev_mode", "card_write", "debug_bridge", "safe_format",
        "pixshift", "pixel_shift", "nraw_opengate", "cfgmenu", "fn3", "mismatch_012345678901234"};
    for (unsigned i = 0; i < sizeof(reserved)/sizeof(reserved[0]); ++i) {
        make_switch(rows[0], "demo", reserved[i]);
        assert(fx_z63_install_switches(&g_port, *rows, 1, &launch) == FX_INTEGRITY);
    }
    make_switch(rows[0], "pixshift", "demo");
    assert(fx_z63_install_switches(&g_port, *rows, 1, &launch) == FX_INTEGRITY);
    const unsigned invalid[][2] = {{80, 19}, {80, 5}, {88, 3}, {88, 0}, {380, 5}, {16, 'a'}, {48, 'b'}};
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(invalid[0]); ++i) {
        make_switch(rows[0], "demo", "example");
        rows[0][invalid[i][0]] = (uint8_t)invalid[i][1];
        assert(fx_z63_install_switches(&g_port, *rows, 1, &launch) == FX_INTEGRITY);
    }
    for (unsigned i = 0; i < 11; ++i) {
        char name[8]; snprintf(name, sizeof(name), "demo%u", i);
        make_switch(rows[i], name, name);
    }
    assert(fx_z63_install_switches(&g_port, *rows, 11, &launch) == FX_INTEGRITY);
    make_switch(rows[0], "altname", "demo1");
    assert(fx_z63_install_switches(&g_port, *rows, 2, &launch) == FX_INTEGRITY);
    make_switch(rows[0], "altname", "example");
    assert(!g_fs.menu2.catalog_count && !fx_z63_install_switches(&g_port, *rows, 10, &launch) && !launch);
    assert(g_fs.menu2.boot_bits[9] == 63 && fx_z63_toggle_locked(&g_fs, 9) && fx_z63_toggle_locked(&g_fs, 0));
    assert(g_fs.gate.enabled_mask == old && g_fs.gate.next_mask != old && !g_fs.gate.dev_mode);
    unsigned writes = gate_writes, opens = gate_opens;
    ready = 0;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE && gate_opens == opens);
    ready = 1;
    assert(!fx_z63_gate_save_to_card(&g_port) && !fx_z63_gate_save_to_card(&g_port));
    assert(gate_writes == writes + 1 && g_mock_file_len == 344 && !memcmp(g_mock_file, "FXGT7", 5));
    int master; uint64_t mask;
    assert(!fx_z63_gate_record_decode(g_mock_file, g_mock_file_len, &master, &mask) && master && mask == old);
    uint8_t saved[344]; memcpy(saved, g_mock_file, sizeof(saved));
    g_mock_file[20] ^= 1;
    assert(fx_z63_gate_record_decode(g_mock_file, 344, &master, &mask) == Z63_GATE_ERR_STATE);
    memcpy(g_mock_file, saved, sizeof(saved));
    memcpy(g_mock_file + 52, g_mock_file + 20, 32); fix_crc(g_mock_file, 344);
    assert(fx_z63_gate_record_decode(g_mock_file, 344, &master, &mask) == Z63_GATE_ERR_STATE);
    memcpy(g_mock_file, saved, sizeof(saved));
    g_mock_file[19] |= 0x80; fix_crc(g_mock_file, 344);
    assert(fx_z63_gate_record_decode(g_mock_file, 344, &master, &mask) == Z63_GATE_ERR_STATE);
    memcpy(g_mock_file, saved, sizeof(saved));
    g_mock_file_len = 345;
    cold_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 10, &launch) && !launch);
    g_mock_file_len = 344;
    cold_gate();
    assert(!fx_z63_gate_save_to_card(&g_port) && !memcmp(saved, g_mock_file, sizeof(saved)));
    make_switch(rows[0], "demo9", "demo9");
    make_switch(rows[1], "altname", "example");
    make_switch(rows[2], "fn3", "fn3");
    assert(!fx_z63_install_switches(&g_port, *rows, 3, &launch) && launch == 7);
    make_switch(rows[1], "altname", "changed");
    assert(fx_z63_install_switches(&g_port, *rows, 3, &launch) == FX_STALE);
    cold_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 3, &launch) && launch == 5);
    make_switch(rows[1], "newstem", "example");
    cold_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 3, &launch) && launch == 5);
    FxPlatformOwner owner = {.owner = 1, .generation = 1};
    FxZ63GateRequest req = {Z63_FEATURE_CARD_WRITE, 1};
    FxServiceRequest q = {.bytes = sizeof(req)};
    FxServiceReply a = {0}; uint64_t cookie = 1;
    q.arg[2] = FX_Z63_GATE_SET; memcpy(q.data, &req, sizeof(req));
    assert(fx_z63_gate_resource(0, FX_RESOURCE_CALL, 0, &owner, 99, &cookie, &q, &a) == FX_INTERRUPTED);
    assert(!g_fs.gate.dev_mode && !fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_CARD_WRITE));
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION,
        .place = FX_Z63_MENU_PLACE_CAT_OTHER, .control = FX_Z63_MENU2_CONTROL_TOGGLE};
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    const char *special[] = {"org.m6ga.card_write", "phototls.gate", "videocol.lut"};
    for (unsigned i = 0; i < sizeof(special)/sizeof(special[0]); ++i) {
        strcpy(row.id, special[i]);
        q.bytes = sizeof(row); memcpy(q.data, &row, sizeof(row));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 99, &cookie, &q, &a) == FX_INTERRUPTED);
    }
    uint32_t h = register_switch(&owner, "demo9.gate", FX_Z63_MENU_PLACE_CAT_OTHER);
    assert(!g_fs.menu2.slots[0].visible && poll_switch(&owner, h) == -1);
    assert(fx_z63_toggle_locked(&g_fs, 0) && !fx_z63_gate_save_to_card(&g_port));
    assert(g_mock_file_len == Z63_GATE_RECORD_BYTES && g_mock_file[4] == '6');
    assert(!fx_z63_gate_record_decode(g_mock_file, g_mock_file_len, &master, &mask) && mask == old);
    assert(fx_z63_toggle_locked(&g_fs, 0) && !fx_z63_gate_save_to_card(&g_port));
    assert(g_mock_file_len == 344);
    assert(!fx_z63_gate_restore_factory(&g_port) && !fx_z63_gate_save_to_card(&g_port));
    assert(g_mock_file_len == Z63_GATE_RECORD_BYTES && g_mock_file[4] == '4');
    cold_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 3, &launch) && !launch);
}

static void resume_gate(void) {
    /* fx_z63_resume resets the gate, retaining Menu2 and the loader owner slots. */
    unsigned reads = gate_reads;
    fx_z63_gate_init(&g_fs);
    fx_z63_gate_boot_from_card(&g_port);
    assert(g_fs.menu2.catalog_count == 2 && g_fs.gate.booted && gate_reads == reads + 1);
}

static void test_portable_resume(void) {
    uint8_t rows[2][384]; uint64_t launch;
    make_switch(rows[0], "one", "first_plugin");
    make_switch(rows[1], "two", "second_plugin");
    assert(!fx_z63_gate_record_encode(1, Z63_GATE_DEFAULT_MASK, g_mock_file));
    g_mock_file_len = Z63_GATE_RECORD_BYTES;
    cold_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(fx_z63_toggle_locked(&g_fs, 0));
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(g_fs.menu2.slots[0].value && g_fs.gate.dirty);
    assert(!fx_z63_gate_save_to_card(&g_port) && g_mock_file_len == 344);
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(!fx_z63_gate_save_to_card(&g_port) && g_mock_file_len == 344);
    resume_gate();
    assert(!fx_z63_toggle_locked(&g_fs, 0)); /* A retained slot is not yet validated. */
    assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_PHOTO_TOOLS, 1));
    assert(!fx_z63_gate_save_to_card(&g_port) && g_mock_file_len == 344);
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 1);
    assert(!fx_z63_gate_set_master(&g_port, 0));
    resume_gate(); /* Master OFF missed its shutdown save. */
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(!g_fs.gate.master_on && !fx_z63_gate_save_to_card(&g_port));
    assert(!fx_z63_gate_set_master(&g_port, 1) && !fx_z63_gate_save_to_card(&g_port));
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    resume_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 1);
    assert(fx_z63_toggle_locked(&g_fs, 0) && fx_z63_toggle_locked(&g_fs, 1));
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(!g_fs.menu2.slots[0].value && g_fs.menu2.slots[1].value);
    g_fail_save = 1;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE && g_fs.gate.dirty);
    g_fail_save = 0;
    assert(!fx_z63_gate_save_to_card(&g_port));
    resume_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 2);
    assert(fx_z63_toggle_locked(&g_fs, 1));
    g_fail_promote = 1;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE && !g_mock_file_len);
    g_fail_promote = 0;
    assert(fx_z63_toggle_locked(&g_fs, 1));
    assert(!fx_z63_gate_save_to_card(&g_port) && g_mock_file_len == 344);
    resume_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 2);
    /* Shutdown lost its I/O window: reapply the pending choice only to the same identities. */
    assert(fx_z63_toggle_locked(&g_fs, 1) && fx_z63_toggle_locked(&g_fs, 0));
    g_fail_save = 1;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE);
    resume_gate();
    g_fail_save = 0;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STATE && g_fs.gate.dirty);
    make_switch(rows[1], "two", "replacement");
    assert(fx_z63_install_switches(&g_port, *rows, 2, &launch) == FX_STALE);
    make_switch(rows[1], "two", "second_plugin");
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(g_fs.gate.dirty && g_fs.menu2.slots[0].value && !g_fs.menu2.slots[1].value);
    assert(!fx_z63_gate_save_to_card(&g_port));
    resume_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 1);
    assert(!fx_z63_gate_restore_factory(&g_port));
    g_fail_save = 1;
    assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_ERR_STORE);
    resume_gate();
    g_fail_save = 0;
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(!fx_z63_gate_save_to_card(&g_port) && g_mock_file_len == Z63_GATE_RECORD_BYTES);
    assert(fx_z63_toggle_locked(&g_fs, 1) && !fx_z63_gate_save_to_card(&g_port));
    resume_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 2);
    FxPlatformOwner owner = {.owner = 2, .generation = 1};
    uint32_t h = register_switch(&owner, "second.gate", FX_Z63_MENU_PLACE_CAT_OTHER);
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 2);
    assert(!g_fs.menu2.slots[1].visible && g_fs.menu2.slots[h-1].visible);
    assert(fx_z63_toggle_locked(&g_fs, h - 1)); /* live ON still queued at reset */
    assert(!fx_z63_gate_restore_factory(&g_port));
    assert(!g_fs.menu2.slots[h-1].value && poll_switch(&owner, h) == 0 && poll_switch(&owner, h) == -1);
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(!fx_z63_gate_save_to_card(&g_port) && g_mock_file_len == Z63_GATE_RECORD_BYTES);
    resume_gate();
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
    assert(fx_z63_toggle_locked(&g_fs, 1) && !fx_z63_gate_save_to_card(&g_port));
    resume_gate();
    assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_PHOTO_TOOLS, 1));
    resume_gate(); /* An unrelated dirty setting before discovery cannot revoke the stored grants. */
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && launch == 2);
    resume_gate();
    assert(!fx_z63_gate_restore_factory(&g_port) && !fx_z63_gate_save_to_card(&g_port));
    assert(g_mock_file_len == Z63_GATE_RECORD_BYTES);
    assert(!fx_z63_install_switches(&g_port, *rows, 2, &launch) && !launch);
}

static void test_switch_restart(void) {
    static const struct { const char *stem, *key, *id; uint32_t place, bit; } cases[] = {
        {"fn3", "fn3", "fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST, 44},
        {"vidrate", "vidrate", "vidrate.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, 52},
        {"desq", "desqueeze", "desq.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, 42},
    };
    FxPlatformOwner owner = {.owner = 1, .generation = 1};
    for (unsigned catalog = 0; catalog <= 1; ++catalog) for (unsigned i = 0; i < 3; ++i) {
        uint8_t row[384] = {0};
        strcpy((char *)row, cases[i].stem);
        snprintf((char *)row + 16, 32, "org.m6ga.%s", cases[i].key);
        strcpy((char *)row + 48, cases[i].key);
        memcpy(row + 80, &cases[i].place, 4);
        strcpy(g_port.boot_rows[0].id, cases[i].stem);
        uint64_t launch = 0;
        g_mock_file_len = 0;
        for (unsigned boot = 0; boot < 3; ++boot) {
            fx_z63_menu_svc_init(&g_fs);
            fx_z63_gate_init(&g_fs);
            fx_z63_gate_boot_from_card(&g_port);
            if (catalog) {
                assert(fx_z63_install_switches(&g_port, row, 1, &launch) == FX_OK);
                assert(launch == (boot == 1));
            }
            uint32_t slot = 0;
            if (launch || !catalog) {
                uint32_t h = register_switch(&owner, cases[i].id, cases[i].place);
                slot = h - 1;
                if (cases[i].bit == 42 && boot == 1) {
                    /* Desqueeze publishes its initial OFF before polling the switch. */
                    FxZ63Menu2Update upd = {.handle = h, .visible = 1, .enabled = 1};
                    FxServiceRequest q = {.bytes = sizeof(upd)};
                    FxServiceReply a = {0};
                    uint64_t cookie = 1;
                    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
                    memcpy(q.data, &upd, sizeof(upd));
                    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 99, &cookie, &q, &a) == FX_OK);
                }
                assert(g_fs.menu2.slots[slot].value == (boot == 1));
                assert(!fx_z63_gate_get_feature(&g_fs, g_fs.menu2.slots[slot].gate_code));
                if (boot == 1) assert(poll_switch(&owner, h) == 1);
                assert(poll_switch(&owner, h) == -1);
            }
            if (boot == 2) break;
            assert(fx_z63_toggle_locked(&g_fs, slot) && g_fs.gate.dirty);
            if (catalog && !boot) {
                assert(g_fs.switch_pending == 1);
                g_fs.switch_enable = 1;
                uint32_t h = register_switch(&owner, cases[i].id, cases[i].place);
                assert(!g_fs.switch_enable && poll_switch(&owner,h) == 1 && poll_switch(&owner,h) == -1);
            }
            assert(!fx_z63_gate_save_to_card(&g_port));
            int master; uint64_t mask;
            assert(!fx_z63_gate_record_decode(g_mock_file, g_mock_file_len, &master, &mask));
            assert(master && mask == (Z63_GATE_DEFAULT_MASK | ((uint64_t)!boot << cases[i].bit)));
        }
    }
}

static void test_switch_override(void) {
    FxPlatformOwner owner = {.owner = 1, .generation = 1};
    uint64_t cookie = 1;
    const uint64_t fn3 = UINT64_C(1) << 44;
    assert(!fx_z63_gate_record_encode(1, Z63_GATE_DEFAULT_MASK | fn3, g_mock_file));
    g_mock_file_len = Z63_GATE_RECORD_BYTES;
    for (unsigned reset = 0; reset < 2; ++reset) {
        fx_z63_menu_svc_init(&g_fs);
        fx_z63_gate_init(&g_fs);
        fx_z63_gate_boot_from_card(&g_port);
        strcpy(g_port.boot_rows[0].id, "fn3");
        uint32_t h = register_switch(&owner, "fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST);
        assert(g_fs.menu2.slots[h - 1].value);
        /* OFF before the WLM's first poll must supersede the saved ON. */
        if (reset) assert(!fx_z63_gate_restore_factory(&g_port));
        else assert(fx_z63_toggle_locked(&g_fs, h - 1));
        assert(poll_switch(&owner, h) == 0 && poll_switch(&owner, h) == -1);
        assert(!g_fs.menu2.slots[h - 1].value);
        assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &owner, 99, &cookie, 0, 0) == FX_OK);
        h = register_switch(&owner, "fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST);
        assert(poll_switch(&owner, h) == -1);
    }
}

static void test_menu2_gate_set_persistence(void) {
    static const struct { const char *stem, *key, *id; uint32_t place, bit; } cases[] = {
        {"fn3", "fn3", "fn3.gate", FX_Z63_MENU_PLACE_CAT_ASSIST, 44},
        {"vidrate", "vidrate", "vidrate.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, 52},
        {"desq", "desqueeze", "desq.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, 42},
    };
    for (unsigned c = 0; c < 3; ++c) {
        uint8_t row[384] = {0};
        strcpy((char *)row, cases[c].stem);
        snprintf((char *)row + 16, 32, "org.m6ga.%s", cases[c].key);
        strcpy((char *)row + 48, cases[c].key);
        memcpy(row + 80, &cases[c].place, 4);
        strcpy(g_port.boot_rows[0].id, cases[c].stem);
        g_mock_file_len = 0;
        uint64_t bit = UINT64_C(1) << cases[c].bit;
        /* Simulate the WLM's own fx_sdk_z63_gate_set path (no GUI toggle_locked). */
        for (unsigned iter = 0; iter < 2; ++iter) {
            int on = iter == 0;
            fx_z63_menu_svc_init(&g_fs);
            fx_z63_gate_init(&g_fs);
            fx_z63_gate_boot_from_card(&g_port);
            uint64_t launch = 0;
            assert(fx_z63_install_switches(&g_port, row, 1, &launch) == FX_OK);
            FxPlatformOwner owner = {.owner = 1, .generation = 1};
            uint32_t h = register_switch(&owner, cases[c].id, cases[c].place);
            uint32_t code = fx_z63_gate_lookup_code(&g_fs, cases[c].id);
            assert(h > 1 && code >= Z63_MENU2_GATE_BASE);
            while (poll_switch(&owner, h) != -1) {}
            g_fs.gate.dirty = 0;
            assert(fx_z63_gate_set_feature(&g_port, code, on) == Z63_GATE_OK);
            assert(fx_z63_gate_get_feature(&g_fs, code) == on);
            assert(g_fs.gate.dirty);
            assert(!!(g_fs.gate.next_mask & bit) == on);
            assert(g_fs.menu2.slots[h - 1].value == (uint32_t)on);
            /* No synthetic TOGGLE loop back to the caller. */
            assert(poll_switch(&owner, h) == -1);
            /* Shutdown save flushes dirty immediately. */
            assert(fx_z63_gate_save_to_card(&g_port) == Z63_GATE_OK);
            fx_z63_menu_svc_init(&g_fs);
            fx_z63_gate_init(&g_fs);
            fx_z63_gate_boot_from_card(&g_port);
            launch = 0;
            assert(fx_z63_install_switches(&g_port, row, 1, &launch) == FX_OK);
            assert(!!(g_fs.gate.enabled_mask & bit) == (on == 1));
        }
    }
    /* Unbound dynamic Menu2 rows still never dirty GATE.CFG. */
    fx_z63_menu_svc_init(&g_fs);
    fx_z63_gate_init(&g_fs);
    fx_z63_gate_boot_from_card(&g_port);
    FxPlatformOwner other = {.owner = 1, .generation = 1};
    uint32_t h = register_switch(&other, "custom.sub", FX_Z63_MENU_PLACE_CAT_SYSTEM);
    uint32_t code = g_fs.menu2.slots[h - 1].gate_code;
    g_fs.gate.dirty = 0;
    uint64_t next = g_fs.gate.next_mask;
    assert(fx_z63_gate_set_feature(&g_port, code, 1) == Z63_GATE_OK);
    assert(!g_fs.gate.dirty && g_fs.gate.next_mask == next);
}

static void test_menu2(void) {
    fx_z63_menu_svc_init(&g_fs);
    uint64_t cookie = 0u;
    FxPlatformOwner own = {.owner = 7u, .generation = 1u};
    FxServiceRequest q; FxServiceReply a;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_ATTACH, 0, &own, 99u, &cookie, 0, 0) == FX_OK);

    /* PLACE_INFO */
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_PLACE_INFO;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    assert((a.value[0] & (1u << FX_Z63_MENU_PLACE_CAT_SYSTEM)) != 0u);
    assert((a.value[0] & (1u << FX_Z63_MENU_PLACE_CAT_ASSIST)) != 0u);
    assert((a.value[0] & (1u << FX_Z63_MENU_PLACE_CAT_DEBUG)) != 0u);

    /* REGISTER 488 B */
    FxZ63Menu2Row row;
    memset(&row, 0, sizeof(row));
    row.size = sizeof(row); row.version = FX_Z63_MENU2_VERSION;
    strcpy(row.id, "lang_switch");
    row.place = FX_Z63_MENU_PLACE_NATIVE_SETUP;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row.order = 10; row.visible = 1u; row.enabled = 1u;
    row.title_zh[0] = 'L';
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    q.bytes = sizeof(row); memcpy(q.data, &row, sizeof(row));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    uint32_t handle = (uint32_t)a.value[0];
    assert(handle == 1u);
    assert(g_fs.menu2.slots[0].place == FX_Z63_MENU_PLACE_NATIVE_SETUP);
    uint32_t dyn = fx_z63_gate_lookup_code(&g_fs, row.id);
    uint64_t before = g_fs.gate.enabled_mask;
    assert(dyn >= Z63_MENU2_GATE_BASE && !fx_z63_gate_get_feature(&g_fs, dyn));
    assert(!fx_z63_gate_set_feature(&g_port, dyn, 1));
    assert(fx_z63_gate_get_feature(&g_fs, dyn) && g_fs.gate.enabled_mask == before);
    assert(!fx_z63_gate_restore_factory(&g_port));
    assert(!fx_z63_gate_get_feature(&g_fs, dyn));
    assert(!fx_z63_gate_set_feature(&g_port, dyn, 1));
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_SYSTEM,
                                    (FxZ63Menu2Slot *[4]){0}, 4u) == 0u);
    FxZ63Menu2Slot *setup_check[4];
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_NATIVE_SETUP,
                                    setup_check, 4u) == 1u);

    /* Ensure other NATIVE_* places stay at their declared slot and never leak into CAT_*. */
    static const uint32_t k_native_places[] = {
        FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,
        FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,
        FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,
        FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW,
        FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
        FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,
        FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,
        FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,
        FX_Z63_MENU_PLACE_NATIVE_AF_ROW,
    };
    for (uint32_t np = 0u; np < (uint32_t)(sizeof(k_native_places) / sizeof(k_native_places[0])); ++np) {
        FxZ63Menu2Row nr;
        memset(&nr, 0, sizeof(nr));
        nr.size = sizeof(nr); nr.version = FX_Z63_MENU2_VERSION;
        snprintf(nr.id, sizeof(nr.id), "native.%u", np);
        nr.place = k_native_places[np];
        nr.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        nr.order = (int32_t)(np + 1u);
        nr.visible = 1u; nr.enabled = 1u;
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
        q.bytes = sizeof(nr); memcpy(q.data, &nr, sizeof(nr));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
        uint32_t nh = (uint32_t)a.value[0];
        assert(g_fs.menu2.slots[nh - 1u].place == k_native_places[np]);
        uint32_t ureq[2] = {nh, 0u};
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UNREGISTER;
        q.bytes = sizeof(ureq); memcpy(q.data, ureq, sizeof(ureq));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    }
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_PHOTO, setup_check, 4u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_VIDEO, setup_check, 4u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_ASSIST, setup_check, 4u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_FOCUS, setup_check, 4u) == 0u);

    /* No capture window between a visible Off click and the async gate call. */
    FxZ63Menu2Slot sw = {.place = FX_Z63_MENU_PLACE_CAT_PHOTO,
        .control = FX_Z63_MENU2_CONTROL_TOGGLE, .id = "phototls.gate"};
    sdr_revocations = 0u;
    fx_z63_menu2_push_event_locked(&sw, 1u, 1u);
    assert(!sdr_revocations);
    fx_z63_menu2_push_event_locked(&sw, 1u, 0u);
    assert(sdr_revocations == 1u);
    assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_PHOTO_TOOLS, 0));
    assert(sdr_revocations == 2u);

    /* Only the photo SDR selector represents the latest absolute intent.
     * Other choices on the same page must keep their activation FIFO. */
    for (unsigned sdr = 0; sdr < 2; ++sdr) {
        FxZ63Menu2Row choice = row;
        strcpy(choice.id, sdr ? "phototls.sdr" : "other.tone");
        choice.place = FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE;
        choice.control = FX_Z63_MENU2_CONTROL_CHOICE;
        choice.option_count = 2;
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
        q.bytes = sizeof(choice); memcpy(q.data, &choice, sizeof(choice));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
        uint32_t h = (uint32_t)a.value[0];
        FxZ63Menu2Slot *sl = &g_fs.menu2.slots[h - 1u];
        assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,
                                         setup_check, 4u) == (sdr ? 0u : 1u));
        fx_z63_menu2_push_event(sl, 1u, 1u);
        fx_z63_menu2_push_event(sl, 1u, 0u);
        assert(sl->event_count == (sdr ? 1u : 2u));
        assert(sl->events[sl->event_head].value == (sdr ? 0u : 1u));
        FxZ63Menu2Update hide = {.handle = h, .enabled = 1u, .visible = 1u, .value = 1u};
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
        q.bytes = sizeof(hide); memcpy(q.data, &hide, sizeof(hide));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
        assert(sl->value == (sdr ? 0u : 1u)); /* do not overwrite the newer target */
        if (sdr) {
            uint32_t poll[2] = {h, 0u};
            q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_EVENT;
            q.bytes = sizeof(poll); memcpy(q.data, poll, sizeof(poll));
            assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
            FxZ63Menu2Event ev; memcpy(&ev, a.data, sizeof(ev));
            assert(ev.handle == h && ev.event == 1u && !ev.value && !sl->event_count);
            atomic_store(&g_fs.menu2.dirty, 0u);
            hide.value = 0u;
            q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
            q.bytes = sizeof(hide); memcpy(q.data, &hide, sizeof(hide));
            assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
            assert(atomic_load(&g_fs.menu2.dirty));
            fx_z63_menu2_push_event(sl, 1u, 1u);
        }
        hide.visible = 0u;
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
        q.bytes = sizeof(hide); memcpy(q.data, &hide, sizeof(hide));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
        if (sdr) fx_z63_menu2_push_event(sl, 1u, 1u); /* hidden input must be ignored */
        assert(sl->event_count == (sdr ? 0u : 2u));
        uint32_t drop[2] = {h, 0u};
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UNREGISTER;
        q.bytes = sizeof(drop); memcpy(q.data, drop, sizeof(drop));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    }

    /* UPDATE 148 B */
    FxZ63Menu2Update upd;
    memset(&upd, 0, sizeof(upd));
    upd.handle = handle; upd.value = 1u; upd.visible = 1u; upd.enabled = 1u;
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
    q.bytes = sizeof(upd); memcpy(q.data, &upd, sizeof(upd));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    assert(g_fs.menu2.slots[0].value == 1u);

    /* Push & pop EVENT 16 B */
    fx_z63_menu2_push_event(&g_fs.menu2.slots[0], 1u, 1u);
    uint32_t req2[2] = {handle, 0u};
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_EVENT;
    q.bytes = 8u; memcpy(q.data, req2, 8u);
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63Menu2Event));

    /* LIST_SET 600 B */
    FxZ63Menu2ListChunk chunk;
    memset(&chunk, 0, sizeof(chunk));
    chunk.handle = handle; chunk.total = 3u; chunk.offset = 0u; chunk.count = 3u; chunk.selected = 1u;
    chunk.labels[0][0] = 'A'; chunk.labels[1][0] = 'B'; chunk.labels[2][0] = 'C';
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_LIST_SET;
    q.bytes = sizeof(chunk); memcpy(q.data, &chunk, sizeof(chunk));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    assert(g_fs.menu2.slots[0].list_total == 3u && g_fs.menu2.slots[0].list_labels[1][0] == 'B');

    /* REGISTER in ASSIST and DEBUG places */
    FxZ63Menu2Row r_extra;
    memset(&r_extra, 0, sizeof(r_extra));
    r_extra.size = sizeof(r_extra); r_extra.version = FX_Z63_MENU2_VERSION;
    strcpy(r_extra.id, "assist_test");
    r_extra.place = FX_Z63_MENU_PLACE_CAT_ASSIST;
    r_extra.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    r_extra.visible = 1u; r_extra.enabled = 1u;
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    q.bytes = sizeof(r_extra);
    const uint32_t categories[] = {FX_Z63_MENU_PLACE_CAT_PHOTO, FX_Z63_MENU_PLACE_CAT_VIDEO,
        FX_Z63_MENU_PLACE_CAT_FOCUS, FX_Z63_MENU_PLACE_CAT_SYSTEM, FX_Z63_MENU_PLACE_CAT_ASSIST,
        FX_Z63_MENU_PLACE_CAT_DEBUG, FX_Z63_MENU_PLACE_CAT_OTHER};
    for (unsigned i = 0; i < sizeof categories / sizeof categories[0]; ++i) {
        FxZ63Menu2Row rejected = r_extra;
        rejected.place = categories[i];
        for (unsigned c = FX_Z63_MENU2_CONTROL_CHOICE; c <= FX_Z63_MENU2_CONTROL_LIST; ++c) {
            if (c == FX_Z63_MENU2_CONTROL_STATUS) continue;
            rejected.control = c;
            memcpy(q.data, &rejected, sizeof rejected);
            assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_ARGUMENT);
        }
    }
    memcpy(q.data, &r_extra, sizeof(r_extra));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);
    strcpy(r_extra.id, "debug_test");
    r_extra.place = FX_Z63_MENU_PLACE_CAT_DEBUG;
    r_extra.control = FX_Z63_MENU2_CONTROL_STATUS;
    r_extra.option_count = 1u;
    memcpy(q.data, &r_extra, sizeof(r_extra));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, 99u, &cookie, &q, &a) == FX_OK);

    /* DETACH cleans up slots & frees list buffer */
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &own, 99u, &cookie, 0, 0) == FX_OK);
    assert(!g_fs.menu2.slots[0].in_use && !g_fs.menu2.slots[0].list_labels);
    assert(!fx_z63_gate_get_feature(&g_fs, dyn));
    assert(fx_z63_gate_set_feature(&g_port, dyn, 1) == Z63_GATE_ERR_NOT_FOUND);
    assert(!fx_z63_gate_lookup_code(&g_fs, "lang_switch"));
}

static void test_power(void) {
    const char *media = "B:\\DCIM\\TEST.NEF", *cfg = "A:\\fenestra\\TEST.CFG";
    FxServiceRequest q = {0}; FxServiceReply a = {0};
    PortPowerFloor floor = {20u, 0u};
    q.bytes = sizeof(floor); memcpy(q.data, &floor, sizeof(floor));
    battery = (PowerReading){PORT_POWER_BATTERY, 19u, 0u};
    assert(!power_status_attach(91u));
    assert(!power_status_call(91u, PORT_POWER_FLOOR, &q, &a));
    ready = 0;
    assert(fx_z63_plugin_card_open(media, 0u, 0u) < 0);
    ready = 1;
    assert(fx_z63_plugin_card_open(media, 0u, 0u) == 43);
    assert(fx_z63_plugin_card_open(media, 0x101u, 0u) < 0);
    assert(fx_z63_plugin_card_open(media, 0x102u, 0u) < 0);
    assert(fx_z63_plugin_card_open("A:\\FENESTRAx\\TEST", 0x301u, 0u) < 0);
    assert(fx_z63_plugin_card_open(cfg, 0x301u, 0u) == 43);
    battery.percent = 20u;
    assert(fx_z63_plugin_card_open(media, 0x301u, 0u) == 43);
    battery.exhausted = 1u;
    assert(fx_z63_plugin_card_open(cfg, 0x301u, 0u) < 0);
    battery.source = PORT_POWER_EXTERNAL;
    assert(fx_z63_plugin_card_open(media, 0x101u, 0u) == 43);
    battery.source = PORT_POWER_UNKNOWN;
    assert(fx_z63_plugin_card_open(media, 0x101u, 0u) == 43);
    power_status_detach(91u);
    battery.source = PORT_POWER_BATTERY;
    assert(fx_z63_plugin_card_open(media, 0x101u, 0u) == 43);
}

static void test_file_and_callbacks(void) {
    fx_z63_core_svcs_init(&g_fs);
    assert(fx_z63_file_rel_allowed("LANG.CFG", 8u) == 1);
    assert(fx_z63_file_rel_allowed("FONTS\\ZH_CN.HIF", 15u) == 1);
    assert(fx_z63_file_rel_allowed("..\\SECRET", 9u) == 0);
    assert(fx_z63_file_rel_allowed("A:\\FENESTRA\\X", 13u) == 0);
    assert(fx_z63_file_rel_allowed("\\ROOT", 5u) == 0);
    assert(fx_z63_file_rel_allowed("BAD*.CFG", 8u) == 0);
    assert(fx_z63_file_rel_allowed("a/./b", 5u) == 0);

    uint64_t cookie = 0u;
    FxPlatformOwner own = {.owner = 5u, .generation = 2u};
    FxServiceRequest q; FxServiceReply a;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    assert(fx_z63_callback_resource(0, FX_RESOURCE_ATTACH, 0, &own, 1u, &cookie, 0, 0) == FX_OK);
    FxZ63CallbackFeature cf = {FX_Z63_CB_ZH_FONT, 0u};
    q.arg[2] = FX_Z63_CB_ATTACH; q.bytes = sizeof(cf); memcpy(q.data, &cf, sizeof(cf));
    assert(fx_z63_callback_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_OK);
    atomic_store(&g_fs.callbacks[0].req_kind, 1u);
    atomic_store(&g_fs.callbacks[0].req_seq, 7u);
    q.arg[2] = FX_Z63_CB_POLL;
    assert(fx_z63_callback_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_OK);
    assert(a.value[0] == 7u && a.value[1] == 1u);
    assert(fx_z63_callback_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_OK);
    assert(a.value[0] == 0u && a.value[1] == 0u);
    FxZ63CallbackAck ack = {FX_Z63_CB_ZH_FONT, 7u, 0u, 0u};
    q.arg[2] = FX_Z63_CB_ACK; q.bytes = sizeof(ack); memcpy(q.data, &ack, sizeof(ack));
    assert(fx_z63_callback_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_OK);
    assert(atomic_load(&g_fs.callbacks[0].ack_seq) == 7u);

    FxZ63CardConfigRecord rec = {.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN};
    q.arg[2] = FX_Z63_CARD_CONFIG_READ; q.bytes = sizeof(rec); memcpy(q.data, &rec, sizeof(rec));
    memcpy(g_port.boot_rows[4].id, "batguard", 9u);
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_EMPTY);
    assert(strstr(last_path, "\\FENESTRA\\P_BATGUARD.CFG"));
    own.owner = 1u;
    memcpy(g_port.boot_rows[0].id, "BATGUARD", 9u);
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_EMPTY);
    assert(strstr(last_path, "\\FENESTRA\\P_BATGUARD.CFG"));
    memcpy(g_port.boot_rows[0].id, "../BAD", 7u);
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cookie, &q, &a) == FX_ARGUMENT);
    uint64_t cfg_cookie = 0u, file_cookie = 0u;
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_ATTACH, 0, &own, 1u, &cfg_cookie, 0, 0) == FX_OK);
    assert(fx_z63_file_resource(0, FX_RESOURCE_ATTACH, 0, &own, 1u, &file_cookie, 0, 0) == FX_OK);
    fx_port_media_lost = 1u;
    rec.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN;
    q.arg[2] = FX_Z63_CARD_CONFIG_READ; q.bytes = sizeof(rec); memcpy(q.data, &rec, sizeof(rec));
    assert(fx_z63_card_config_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &cfg_cookie, &q, &a) == FX_INTERRUPTED);
    FxFileRequest file = {.handle = 1u, .bytes = 4u};
    g_open_fd = 41;
    g_fs.files[0] = (FxZ63FileSlot){.fd = g_open_fd, .owner_token = 1u, .used = 1u};
    q.arg[2] = FX_FILE_READ; q.bytes = sizeof(file); memcpy(q.data, &file, sizeof(file));
    assert(fx_z63_file_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &file_cookie, &q, &a) == FX_INTERRUPTED);
    q.arg[2] = FX_FILE_CLOSE;
    assert(fx_z63_file_resource(0, FX_RESOURCE_CALL, 0, &own, 1u, &file_cookie, &q, &a) == FX_INTERRUPTED);
    assert(!g_fs.files[0].used && g_fs.files[0].fd == -1 && g_open_fd == 41);
}

int main(void) {
#ifdef FX_Z63_TEST_CARD_MASK
    test_dev_default();
    return 0;
#endif
    test_gate();
    test_dev_profile();
    test_portable_switches();
    test_portable_resume();
    test_switch_restart();
    test_switch_override();
    test_menu2_gate_set_persistence();
    test_menu2();
    test_power();
    test_file_and_callbacks();
    printf("Z63 MILESTONE 2 HOST TESTS PASS\n");
    return 0;
}
'''


class Z63Milestone2HostTests(unittest.TestCase):
    def test_gate_menu2_file_and_callbacks(self) -> None:
        self._gate_with_flags([])

    def test_selected_developer_card(self) -> None:
        self._gate_with_flags(['-DFX_Z63_TEST_CARD_MASK=0x390ac081004092ULL'])

    def _gate_with_flags(self, flags) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            src = tdir / 'harness.c'
            src.write_text(HARNESS + MAIN_TEST, encoding='utf-8')
            exe = tdir / ('harness.exe' if os.name == 'nt' else 'harness')
            cmd = [
                cc, *flags, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src/platform/common"}',
                '-DFX_CARD_PORT_INPUTS', str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/platform/z63_c201/z63_ext_gate.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_svc.c'),
                str(ROOT / 'src/platform/z63_c201/z63_plugin_catalog.c'),
                str(ROOT / 'src/platform/z63_c201/z63_core_svcs.c'),
                str(ROOT / 'src/platform/z63_c201/module_services/core/power_status.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)

    def test_menu2_concurrency_and_status_diag(self) -> None:
        cc = shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        extra_harness = r'''
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE TestThread;
#define TEST_THREAD_RET DWORD WINAPI
#define TEST_THREAD_ARG LPVOID
#else
#include <pthread.h>
typedef pthread_t TestThread;
#define TEST_THREAD_RET void *
#define TEST_THREAD_ARG void *
#endif

static _Atomic uint32_t g_barrier_go;
static _Atomic uint32_t g_ready_count;

typedef struct {
    uint64_t token;
    uint32_t owner_id;
    uint32_t handles[10];
    int ok;
} WorkerArg;

static TEST_THREAD_RET reg_worker(TEST_THREAD_ARG arg) {
    WorkerArg *wa = (WorkerArg *)arg;
    FxPlatformOwner own = {.owner = wa->owner_id, .generation = 1u};
    uint64_t cookie = 0u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_ATTACH, 0, &own, wa->token, &cookie, 0, 0) == FX_OK);
    atomic_fetch_add(&g_ready_count, 1u);
    while (!atomic_load(&g_barrier_go)) {}
    wa->ok = 1;
    for (uint32_t i = 0u; i < 10u; ++i) {
        FxZ63Menu2Row row;
        memset(&row, 0, sizeof(row));
        row.size = sizeof(row);
        row.version = FX_Z63_MENU2_VERSION;
        snprintf(row.id, sizeof(row.id), "t%u.r%u", wa->owner_id, i);
        row.place = FX_Z63_MENU_PLACE_CAT_ASSIST;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.order = (int32_t)(wa->owner_id * 100u + i);
        row.visible = 1u;
        row.enabled = 1u;
        FxServiceRequest q; FxServiceReply a;
        memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
        q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
        q.bytes = sizeof(row);
        memcpy(q.data, &row, sizeof(row));
        FxResult r = fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, wa->token, &cookie, &q, &a);
        for (int retry = 0; r == FX_BUSY && retry < 100; ++retry)
            r = fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own, wa->token, &cookie, &q, &a);
        if (r != FX_OK || !a.value[0]) { wa->ok = 0; return 0; }
        wa->handles[i] = (uint32_t)a.value[0];
    }
    return 0;
}

static int u16_contains_ascii(const uint16_t *s, const char *needle) {
    size_t nlen = strlen(needle);
    for (size_t i = 0u; s[i]; ++i) {
        size_t j = 0u;
        while (j < nlen && s[i + j] == (uint16_t)(uint8_t)needle[j]) ++j;
        if (j == nlen) return 1;
    }
    return 0;
}

static FxStartupService g_startup;
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
uint32_t fx_core_loader_version(void) { return 0u; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0u; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { (void)w; return 0u; }
int32_t test_card_open(const char *p, uint32_t f, uint32_t a) { return mock_open(p, f, a); }
uint32_t test_card_unlink(const char *p) { return mock_unlink(p); }
uint32_t test_card_rename(const char *a, const char *b) { return mock_rename(a, b); }
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) { return mock_read(fd, buf, n, done); }
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x) { return mock_write(fd, buf, n, done, x); }
uint32_t test_card_close(int32_t fd) { return mock_close(fd); }

int main(void) {
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    g_port.feature_state = &g_fs;
    fx_z63_gate_init(&g_fs);
    fx_z63_menu_svc_init(&g_fs);

    WorkerArg wa1 = {.token = 1001u, .owner_id = 1u};
    WorkerArg wa2 = {.token = 2002u, .owner_id = 2u};
    TestThread t1, t2;
#ifdef _WIN32
    t1 = CreateThread(0, 0, reg_worker, &wa1, 0, 0);
    t2 = CreateThread(0, 0, reg_worker, &wa2, 0, 0);
    assert(t1 && t2);
    while (atomic_load(&g_ready_count) < 2u) {}
    atomic_store(&g_barrier_go, 1u);
    assert(WaitForSingleObject(t1, INFINITE) == WAIT_OBJECT_0);
    assert(WaitForSingleObject(t2, INFINITE) == WAIT_OBJECT_0);
    CloseHandle(t1);
    CloseHandle(t2);
#else
    assert(pthread_create(&t1, 0, reg_worker, &wa1) == 0);
    assert(pthread_create(&t2, 0, reg_worker, &wa2) == 0);
    while (atomic_load(&g_ready_count) < 2u) {}
    atomic_store(&g_barrier_go, 1u);
    assert(pthread_join(t1, 0) == 0);
    assert(pthread_join(t2, 0) == 0);
#endif
    assert(wa1.ok && wa2.ok);

    /* Verify 20 unique handles and all 20 visible via place_slots. */
    uint8_t seen[Z63_MENU2_SLOTS + 1u] = {0};
    for (uint32_t i = 0u; i < 10u; ++i) {
        assert(wa1.handles[i] >= 1u && wa1.handles[i] <= Z63_MENU2_SLOTS);
        assert(!seen[wa1.handles[i]]); seen[wa1.handles[i]] = 1u;
        assert(wa2.handles[i] >= 1u && wa2.handles[i] <= Z63_MENU2_SLOTS);
        assert(!seen[wa2.handles[i]]); seen[wa2.handles[i]] = 1u;
    }
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_ASSIST, slots, Z63_MENU2_SLOTS) == 20u);

    /* A value or visibility change queues one redraw. Identical updates do not. */
    atomic_store(&g_fs.menu2.dirty, 0u);
    FxPlatformOwner own1 = {.owner = 1u, .generation = 1u};
    uint64_t cookie1 = 1u;
    FxZ63Menu2Update upd;
    memset(&upd, 0, sizeof(upd));
    upd.handle = wa1.handles[0];
    upd.value = 1u; upd.visible = 1u; upd.enabled = 1u;
    FxServiceRequest q; FxServiceReply a;
    memset(&q, 0, sizeof(q)); memset(&a, 0, sizeof(a));
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
    q.bytes = sizeof(upd); memcpy(q.data, &upd, sizeof(upd));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own1, 1001u, &cookie1, &q, &a) == FX_OK);
    assert(atomic_exchange(&g_fs.menu2.dirty, 0u) == 1u);
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own1, 1001u, &cookie1, &q, &a) == FX_OK);
    assert(atomic_load(&g_fs.menu2.dirty) == 0u);
    upd.visible = 0u;
    memcpy(q.data, &upd, sizeof(upd));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &own1, 1001u, &cookie1, &q, &a) == FX_OK);
    assert(atomic_load(&g_fs.menu2.dirty) == 1u);

    /* Detach wa1 -> 10 slots remain, detach wa2 -> 0 slots remain. */
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &own1, 1001u, &cookie1, 0, 0) == FX_OK);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_ASSIST, slots, Z63_MENU2_SLOTS) == 10u);
    FxPlatformOwner own2 = {.owner = 2u, .generation = 1u};
    uint64_t cookie2 = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &own2, 2002u, &cookie2, 0, 0) == FX_OK);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_ASSIST, slots, Z63_MENU2_SLOTS) == 0u);

    /* format_status diagnostics: 2 healthy owners, 5 menu2 slots -> (A2 M5). */
    FxPlatformOwner o0, o1;
    memset(&o0, 0, sizeof(o0)); memset(&o1, 0, sizeof(o1));
    atomic_store(&o0.phase, FX_OWNER_RUNNING);
    atomic_store(&o1.phase, FX_OWNER_FINISHED);
    _Atomic(FxPlatformOwner *) owners[2] = {&o0, &o1};
    g_port.owners = owners;
    atomic_store(&g_port.modules, 2u);
    for (uint32_t i = 0u; i < 5u; ++i) g_fs.menu2.slots[i].in_use = 1u;
    const uint16_t *txt = 0; uint32_t bytes = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)Z63_TEXT_STATUS, &txt, &bytes) == 1);
    assert(u16_contains_ascii(txt, "(A2 M5)"));
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_PLUGIN_COUNT, &txt, &bytes));
    assert(u16_contains_ascii(txt, "2/2"));

    /* 1 faulted owner (FX_INTEGRITY=10) at slot 1, 2 menu2 slots -> (A1 F1-1 E10 M2). */
    atomic_store(&o1.phase, FX_OWNER_FAULT);
    atomic_store(&o1.first_error, (uint32_t)FX_INTEGRITY);
    for (uint32_t i = 2u; i < 5u; ++i) g_fs.menu2.slots[i].in_use = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)Z63_TEXT_STATUS, &txt, &bytes) == 1);
    assert(u16_contains_ascii(txt, "(A1 F1-1 E10 M2)"));
    assert(!u16_contains_ascii(txt, "@"));
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_PLUGIN_COUNT, &txt, &bytes));
    assert(u16_contains_ascii(txt, "1/2"));

    FxZ63Menu2Slot *radio = &g_fs.menu2.slots[0];
    radio->control = FX_Z63_MENU2_CONTROL_RADIO;
    radio->option_count = 3u;
    radio->title[0][0] = 'Q'; radio->title[0][1] = 0;
    for (unsigned i = 0u; i < 3u; ++i) {
        radio->options[i][0] = 'A' + i; radio->options[i][1] = 0;
        radio->value = i;
        assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
        assert(u16_contains_ascii(txt, i == 0u ? "Q: A" : i == 1u ? "Q: B" : "Q: C"));
    }

    radio->control = FX_Z63_MENU2_CONTROL_SUBPAGE;
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
    assert(txt[0] == 'Q' && !txt[1]);

    /* Slider rows omit ": 开启" / ": 关闭", while native projected rows keep it. */
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_DEV_MODE, &txt, &bytes));
    assert(!u16_contains_ascii(txt, ": "));
    radio->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    radio->place = FX_Z63_MENU_PLACE_CAT_VIDEO;
    radio->value = 1u;
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
    assert(txt[0] == 'Q' && !txt[1]);
    atomic_store(&g_fs.menu2.catalog_count, 1u);
    g_fs.menu2.boot_bits[0] = 7u;
    g_fs.menu2.boot_mask = 0u;
    atomic_store(&g_fs.gate.catalog_mask, UINT64_C(1) << 7);
    atomic_store(&g_fs.gate.next_mask, UINT64_C(1) << 7);
    atomic_store(&g_fs.gate.save_error, 0u);
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
    assert(!u16_contains_ascii(txt, ": ") && u16_contains_ascii(txt, " ("));
    atomic_store(&g_fs.menu2.catalog_count, 0u);
    radio->place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE;
    assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
    assert(u16_contains_ascii(txt, "Q: "));
    radio->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    radio->value = 1;
    g_fs.menu2.catalog_count = 1;
    g_fs.menu2.boot_bits[0] = 49;
    g_fs.gate.next_mask = g_fs.gate.catalog_mask = UINT64_C(1) << 49;
    for (unsigned stage = 0; stage < 4; ++stage) {
        g_fs.gate.dirty = stage == 0 || stage == 2;
        g_fs.gate.saving = stage == 1;
        g_fs.gate.save_error = stage == 2;
        assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
        const uint16_t *label = stage < 2 ? u"Q: 开启 (保存中)" :
                                stage == 2 ? u"Q: 开启 (未保存)" : u"Q: 开启 (重启生效)";
        for (unsigned j = 0; ; ++j) { assert(txt[j] == label[j]); if (!label[j]) break; }
    }
    radio->place = FX_Z63_MENU_PLACE_CAT_PHOTO;
    for (unsigned stage = 0; stage < 4; ++stage) {
        g_fs.gate.dirty = stage == 0 || stage == 2;
        g_fs.gate.saving = stage == 1;
        g_fs.gate.save_error = stage == 2;
        assert(fx_z63_lookup_text_lang(&g_port, 8, Z63_TEXT_M2_BASE, &txt, &bytes));
        const uint16_t *label = stage < 2 ? u"Q (保存中)" :
                                stage == 2 ? u"Q (未保存)" : u"Q (重启生效)";
        for (unsigned j = 0; ; ++j) { assert(txt[j] == label[j]); if (!label[j]) break; }
    }

    /* Without af_overlay linked, out-of-range text IDs still resolve to 0. */
    txt = 0; bytes = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 0, (int32_t)(Z63_TEXT_BASE + Z63_MENU_TEXT_SLOTS + 10u), &txt, &bytes) == 0);

    printf("Z63 MENU2 CONCURRENCY & STATUS DIAG PASS\n");
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            src = tdir / 'conc_harness.c'
            src.write_text(HARNESS + extra_harness, encoding='utf-8')
            exe = tdir / ('conc_harness.exe' if os.name == 'nt' else 'conc_harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function',
                *(['-pthread'] if os.name != 'nt' else []),
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src/platform/common"}',
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/platform/z63_c201/z63_ext_gate.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_svc.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_text.c'),
                str(ROOT / 'src/platform/z63_c201/z63_core_svcs.c'),
                str(ROOT / 'src/platform/z63_c201/module_services/core/power_status.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)

    def test_af_overlay_text_lookup_dispatch(self) -> None:
        cc = shutil.which('clang') or shutil.which('gcc') or shutil.which('cc')
        if not cc:
            self.skipTest('no C compiler')
        extra = r'''
static int g_af_text_calls;
static int g_af_last_lang;
static int g_af_last_id;
static const uint16_t k_af_stub[] = u"AF_STUB";
static const int32_t k_af_id = (int32_t)(Z63_TEXT_BASE + Z63_MENU_TEXT_SLOTS + 10u);
static const int32_t k_af_gap_id = (int32_t)(Z63_TEXT_BASE + 58u);
static FxStartupService g_startup;
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
uint32_t fx_core_loader_version(void) { return 0u; }
uint32_t fx_port_worker_phase(const FxPortModuleWorker *w) { (void)w; return 0u; }
uint32_t fx_port_worker_error(const FxPortModuleWorker *w) { (void)w; return 0u; }
int32_t test_card_open(const char *p, uint32_t f, uint32_t a) { return mock_open(p, f, a); }
uint32_t test_card_unlink(const char *p) { return mock_unlink(p); }
uint32_t test_card_rename(const char *a, const char *b) { return mock_rename(a, b); }
uint32_t test_card_read(int32_t fd, void *buf, uint32_t n, uint32_t *done) { return mock_read(fd, buf, n, done); }
uint32_t test_card_write(int32_t fd, const void *buf, uint32_t n, uint32_t *done, void *x) { return mock_write(fd, buf, n, done, x); }
uint32_t test_card_close(int32_t fd) { return mock_close(fd); }
int fx_z63_af_overlay_menu_text_project(int32_t language, int32_t id,
                                        const uint16_t **text, uint32_t *bytes) {
    ++g_af_text_calls;
    g_af_last_lang = language;
    g_af_last_id = id;
    if (id == k_af_id || id == k_af_gap_id) {
        *text = k_af_stub;
        *bytes = sizeof(k_af_stub) - sizeof(k_af_stub[0]);
        return 1;
    }
    return 0;
}
int main(void) {
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    g_port.feature_state = &g_fs;
    const uint16_t *txt = 0;
    uint32_t bytes = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 9, k_af_id, &txt, &bytes) == 1);
    assert(g_af_text_calls == 1 && g_af_last_lang == 9 && g_af_last_id == k_af_id);
    assert(txt == k_af_stub && bytes == 14u);
    txt = 0; bytes = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 0, k_af_gap_id, &txt, &bytes) == 1);
    assert(g_af_text_calls == 2 && g_af_last_lang == 0 && g_af_last_id == k_af_gap_id);
    assert(txt == k_af_stub && bytes == 14u);
    txt = 0; bytes = 0u;
    assert(fx_z63_lookup_text_lang(&g_port, 0, k_af_id + 5, &txt, &bytes) == 0);
    assert(g_af_text_calls == 3 && g_af_last_lang == 0 && g_af_last_id == k_af_id + 5);
    printf("AF OVERLAY TEXT LOOKUP DISPATCH PASS\n");
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            src = tdir / 'af_text_dispatch.c'
            src.write_text(HARNESS + extra, encoding='utf-8')
            exe = tdir / ('af_text_dispatch.exe' if os.name == 'nt' else 'af_text_dispatch')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function',
                *(['-pthread'] if os.name != 'nt' else []),
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{tdir}', f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src/platform/common"}',
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/platform/z63_c201/z63_ext_gate.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_svc.c'),
                str(ROOT / 'src/platform/z63_c201/z63_menu_text.c'),
                str(ROOT / 'src/platform/z63_c201/z63_core_svcs.c'),
                str(ROOT / 'src/platform/z63_c201/module_services/core/power_status.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)

    def test_shutter_native_menu_host(self) -> None:
        cc = shutil.which('clang') or shutil.which('gcc') or shutil.which('cc')
        if not cc:
            self.skipTest('no C compiler')
        src_code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/platform/z63_c201/module_services/port_abi/port_wav_shutter.h"
#include "src/platform/z63_c201/module_services/core/shutter_sound.h"

extern void fx_test_shutter_native_pick(uint32_t row);
extern uint32_t fx_test_shutter_preview_count(void);
extern void fx_test_shutter_reset_previews(void);

static uint32_t g_route_word = 0x94000001u; /* bl instruction -> FW_ROUTE_READY */
static uint8_t g_dma_buf[FX_SHUTTER_CAP];
static uint8_t g_mod_pcm[1920];
static int g_master = 1;

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    (void)at; (void)bytes;
    return (const volatile uint8_t *)&g_route_word;
}
uint64_t fx_test_ticks(void) { return 0u; }
int fx_z63_port_master_on(void) { return g_master; }
FxResult fx_platform_module_transfer(FxPlatformOwner *owner, uint64_t addr, void *dst, uint32_t bytes, uint32_t to_mod) {
    (void)owner; (void)to_mod;
    memcpy(dst, (const void *)(uintptr_t)addr, bytes);
    return FX_OK;
}
/* Override pool_alloc via direct call path? core/shutter_sound.c uses fx_shutter_sound_memory which returns 0 on host.
 * So test NATIVE_SET_LIST, NATIVE_POLL, validation, CLEAR-keeps-menu, stop-unhooks-menu, and PREVIEW safely. */
int main(void) {
    (void)g_dma_buf;
    (void)g_mod_pcm;
    FxPlatformOwner own;
    memset(&own, 0, sizeof(own));
    FxServiceRequest q;
    FxServiceReply a;
    memset(&q, 0, sizeof(q));
    memset(&a, 0, sizeof(a));

    /* Invalid count > WAVS_NATIVE_MAX rejected */
    WavsNativeList nl;
    memset(&nl, 0, sizeof(nl));
    nl.count = WAVS_NATIVE_MAX + 1u;
    q.bytes = (uint32_t)sizeof(nl);
    memcpy(q.data, &nl, sizeof(nl));
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_SET_LIST, &q, &a) == FX_ARGUMENT);

    /* selected > count rejected */
    memset(&nl, 0, sizeof(nl));
    nl.count = 2u;
    nl.selected = 3u;
    strcpy(nl.names[0], "CLICK2.WAV");
    strcpy(nl.names[1], "HAJIMI.WAV");
    memcpy(q.data, &nl, sizeof(nl));
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_SET_LIST, &q, &a) == FX_ARGUMENT);

    /* Non-NUL-terminated name rejected */
    nl.selected = 1u;
    memset(nl.names[0], 'A', WAVS_NAME_MAX);
    memcpy(q.data, &nl, sizeof(nl));
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_SET_LIST, &q, &a) == FX_ARGUMENT);

    /* Valid 2-file list installs native menu */
    memset(nl.names[0], 0, WAVS_NAME_MAX);
    strcpy(nl.names[0], "CLICK2.WAV");
    nl.selected = 0u;
    memcpy(q.data, &nl, sizeof(nl));
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_SET_LIST, &q, &a) == FX_OK);
    assert(a.value[0] == 1u);

    /* Poll shows installed=1, seq=0 */
    memset(&q, 0, sizeof(q));
    memset(&a, 0, sizeof(a));
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_POLL, &q, &a) == FX_OK);
    assert(a.bytes == sizeof(WavsNativeEvent));
    WavsNativeEvent ev;
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.installed == 1u && ev.seq == 0u && ev.selected == 0u);

    /* User picks row 6 (second custom WAV -> pick=2) */
    fx_test_shutter_native_pick(6u);
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_POLL, &q, &a) == FX_OK);
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.installed == 1u && ev.seq == 1u && ev.selected == 2u);

    /* CLEAR must NOT unhook native menu */
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_CLEAR, &q, &a) == FX_OK);
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_POLL, &q, &a) == FX_OK);
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.installed == 1u && ev.seq == 1u);

    /* PREVIEW when inactive is a no-op */
    fx_test_shutter_reset_previews();
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_PREVIEW, &q, &a) == FX_OK);
    assert(fx_test_shutter_preview_count() == 0u);

    /* User picks stock row 1 (Type B -> pick=0) */
    fx_test_shutter_native_pick(1u);
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_POLL, &q, &a) == FX_OK);
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.installed == 1u && ev.seq == 2u && ev.selected == 0u);

    /* stop() unhooks native menu */
    fx_shutter_sound_stop();
    assert(fx_shutter_sound_call(&own, FX_Z63_WAV_OP_NATIVE_POLL, &q, &a) == FX_OK);
    memcpy(&ev, a.data, sizeof(ev));
    assert(ev.installed == 0u);

    printf("SHUTTER NATIVE MENU HOST PASS\n");
    return 0;
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            src = tdir / 'shutter_native_harness.c'
            src.write_text(src_code, encoding='utf-8')
            exe = tdir / ('shutter_native_harness.exe' if os.name == 'nt' else 'shutter_native_harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra',
                f'-I{ROOT}', f'-I{ROOT / "include"}',
                f'-I{ROOT / "src/platform/common"}',
                f'-I{ROOT / "src/platform/z63_c201/module_services"}',
                f'-I{ROOT / "src/platform/z63_c201/module_services/core"}',
                f'-I{ROOT / "src/platform/z63_c201/module_services/port_abi"}',
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/platform/z63_c201/module_services/core/shutter_sound.c'),
                str(ROOT / 'src/platform/z63_c201/module_services/shutter_sound.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)


if __name__ == '__main__':
    unittest.main()
