"""Host unit tests and AArch64 PIE compile checks for camera.motion.gyro v1."""
from __future__ import annotations

import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
MS = ROOT / 'src/platform/z63_c201/module_services'
GYRO_C = MS / 'gyro.c'
GYRO_HOOKS_C = MS / 'gyro_hooks.c'
GYRO_OPS_C = MS / 'gyro_ops.c'
GYRO_INTERNAL_H = MS / 'gyro_internal.h'
GYRO_ADDRS_H = MS / 'gyro_addrs.h'
GYRO_MOTION_H = MS / 'gyro_motion.h'
GYRO_GATES_S = MS / 'gyro_gates.S'
PORT_GYRO_H = MS / 'port_abi/port_gyro.h'
PLUGIN_SDK_H = Path(os.path.join(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')), 'gyro_sidecar', 'include', 'fenestra_z63_sdk.h'))
AARCH64_CLANG = Path(os.environ.get('FENESTRA_LLVM_BIN', '')) / 'clang.exe'

HARNESS = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "services.h"
#include "gyro_addrs.h"
#include "port_gyro.h"
#include "recording_state.h"
#include "core/power_status.h"
#include "../../common/port_media.h"
extern int fxi_gyro_media_removed(void);
static int low;
int power_status_refuses(uint32_t kind) { assert(kind == POWER_WRITE_FILE); return low; }

/* External symbols exported by gyro.c */
extern const FxZ63ModuleService fx_z63_gyro_service;
extern int fxi_gyro_stream_try(void);
extern void fxi_gyro_stream_give(void);
extern void fxi_gyro_missed_sample(uint32_t word);
extern void fx_z63_gyro_tick(void);
extern uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj);
extern void fx_z63_gyro_note_video_open(const char *path, int created);
extern void fx_z63_gyro_debug_snapshot(uint32_t out[16]);
extern void fx_z63_movie_created(const char *, uint32_t, uint64_t, uint32_t);
extern uint32_t fxi_gyro_movie_state(void);
extern _Atomic uint32_t recorder_word __asm__("fx_z63_recording_word");
static char g_descriptor[32];
static unsigned g_events;
void fx_z63_events_publish(uint32_t kind, uint32_t session, uint32_t key, uint32_t value) {
    (void)kind; (void)session; (void)key; (void)value;
    ++g_events;
}

/* Host test mocks */
static uint32_t g_movie_state = 0u;
static uint32_t g_rec_size = 0x1234u;
static uint32_t g_rec_file_type = 2u, g_rate;
static uint64_t g_size_key = Z63_GYRO_REC_SIZE_ADDR, g_rate_key;
static uint32_t g_route_word = 0x14000010u; /* non-stock b instruction */
static uint64_t g_ticks = 24000000ULL;
static uint8_t g_evr_buf[12];
static struct {
    uint64_t times[8];
    int32_t data[3][8][5];
    uint8_t counts[8], next;
} history;
static int16_t snapshot[72];
static int have_history, change_snapshot;
static uint32_t published[3];
static void next_packet(unsigned seq) {
    published[0] = published[1] = seq + 1u;
    uint32_t i = history.next;
    history.times[i] = 8000ull * (seq + 1u);
    history.counts[i] = 1u;
    for (int a = 0; a < 3; ++a)
        for (int j = 0; j < 5; ++j) {
            int16_t end[] = {-32768, 2, 32767};
            int16_t v = j == 4 ? end[a] : (int16_t)(100 * a + 10 * j + seq);
            history.data[a][i][j] = snapshot[10 + 12 * a - j] = v;
        }
    history.next = (uint8_t)((i + 1u) % 8u);
}
static uint64_t g_evr_base = 0x50000000ULL;
static int g_open_calls = 0, g_write_calls = 0, g_close_calls = 0;
_Atomic uint32_t fx_port_media_lost, fx_port_media_epoch[2], fx_port_format_state;
char fx_port_media_drive = 'A';
static int g_remove_calls = 0, g_rename_calls = 0;
static int32_t g_last_closed_fd = -1;
static char g_last_path[128], g_last_from[128], g_last_to[128];
static uint8_t g_last_written[760];
static uint32_t g_last_written_len = 0u;
static int g_master_on = 1, g_ready, g_gate, g_alloc_ok;
static uint32_t g_create_word = 0x14000010u, g_movie_open_word = 0x94000010u;
static int g_alloc_calls, g_short_write, g_stop_during_write;
static int compact_motion, compact_results;
static uint32_t g_result_word;
extern _Atomic uint32_t fxi_gyro_clip;
extern void fx_z63_gyro_result_hook(uint32_t, uint64_t, const uint8_t *, uint64_t, uint32_t, uint64_t, uint32_t);
int fx_z63_app_ready(void) { return g_ready; }
int fx_test_video_gate(uint32_t id) { assert(id == 5u); return g_gate; }
void *fx_test_gyro_alloc(uint32_t bytes) {
    static _Alignas(8) uint8_t store[4096u * 24u];
    static FxZ63GyroMotionWire history_rows[4096];
    static FxZ63GyroResultWire results[1024], small_results[512];
    static FxZ63GyroMotionWire small_history[2048];
    assert(g_master_on && g_ready && g_gate);
    ++g_alloc_calls;
    if (bytes == sizeof(history_rows)) return g_alloc_ok > 1 && !compact_motion ? history_rows : NULL;
    if (bytes == sizeof(small_history)) return g_alloc_ok > 1 && compact_motion ? small_history : NULL;
    if (bytes == sizeof(results)) return g_alloc_ok > 2 && !compact_results ? results : NULL;
    if (bytes == sizeof(small_results)) return g_alloc_ok > 2 && compact_results ? small_results : NULL;
    assert(bytes == sizeof(store));
    return g_alloc_ok ? store : NULL;
}

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return g_ticks; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    if ((at == Z63_GYRO_MIX_SITE || at == Z63_GYRO_EIS0_SITE || at == Z63_GYRO_EIS1_SITE) &&
        bytes == 4u) return (const volatile uint8_t *)&g_result_word;
    if (at == Z63_GYRO_PUBLICATION_ADDR && bytes == 9u) return (const volatile uint8_t *)published;
    if (at == Z63_GYRO_HISTORY_ADDR && bytes == 0x229u && have_history) {
        if (change_snapshot) ++snapshot[10]; /* C4..6 unchanged */
        return (const volatile uint8_t *)&history;
    }
    if (at == Z63_GYRO_SNAPSHOT_ADDR && bytes == 144u && have_history)
        return (const volatile uint8_t *)snapshot;
    if (at == (uintptr_t)g_descriptor && bytes == sizeof(g_descriptor))
        return (const volatile uint8_t *)g_descriptor;
    if (at == Z63_GYRO_MOVIE_OPEN_SITE && bytes == 4u)
        return (const volatile uint8_t *)&g_movie_open_word;
    if (at == Z63_GYRO_CREATE_SITE && bytes == 4u)
        return (const volatile uint8_t *)&g_create_word;
    if (at == Z63_GYRO_ROUTE_SITE && bytes == 4u)
        return (const volatile uint8_t *)&g_route_word;
    if (at == Z63_GYRO_MOVIE_STATE_ADDR && bytes == 4u)
        return (const volatile uint8_t *)&g_movie_state;
    if (at == g_rate_key && bytes == 4u)
        return (const volatile uint8_t *)&g_rate;
    if (at == g_size_key && bytes == 4u)
        return (const volatile uint8_t *)&g_rec_size;
    if (at == Z63_GYRO_REC_FILE_TYPE_ADDR && bytes == 4u)
        return (const volatile uint8_t *)&g_rec_file_type;
    if (at == g_evr_base + Z63_GYRO_EVR_SAMPLE_OFFSET && bytes == 12u)
        return g_evr_buf;
    return 0;
}

int32_t fx_test_gyro_open(const char *p, uint32_t f, uint32_t a) {
    (void)f; (void)a;
    assert(g_ready);
    ++g_open_calls;
    strncpy(g_last_path, p, sizeof(g_last_path) - 1u);
    return strstr(p, ".grt") ? 8 : 7;
}
uint32_t fx_test_gyro_write(int32_t fd, const void *d, uint32_t n, uint32_t *done) {
    assert(fd == 7 || fd == 8);
    assert(g_ready);
    ++g_write_calls;
    if (g_stop_during_write) {
        int before = g_close_calls;
        fx_z63_gyro_service.stop();
        assert(g_close_calls == before);
    }
    memcpy(g_last_written, d, n);
    g_last_written_len = n;
    *done = g_short_write ? n - 1u : n;
    return 0u;
}
uint32_t fx_test_gyro_close(int32_t fd) {
    assert(g_ready);
    ++g_close_calls;
    g_last_closed_fd = fd;
    return 0u;
}
uint32_t fx_test_gyro_remove(const char *p) {
    assert(g_ready);
    ++g_remove_calls;
    strncpy(g_last_path, p, sizeof(g_last_path) - 1u);
    return 0u;
}
uint32_t fx_test_gyro_rename(const char *from, const char *to) {
    assert(g_ready);
    ++g_rename_calls;
    strncpy(g_last_from, from, sizeof(g_last_from) - 1u);
    strncpy(g_last_to, to, sizeof(g_last_to) - 1u);
    return 0u;
}

static void put_sample(int16_t gx, int16_t gy, int16_t gz) {
    int16_t v[6] = {gx, gy, gz, -32768, 2, 32767};
    memcpy(g_evr_buf, v, sizeof(v));
    uint64_t resume = fx_z63_gyro_evr_hook(g_evr_base);
    assert(resume == Z63_GYRO_ROUTE_RESUME);
}

static FxResult call_gyro(FxPlatformOwner *owner, uint64_t token, uint32_t cmd,
                          const void *data, uint32_t bytes, FxServiceReply *a) {
    FxServiceRequest q;
    memset(&q, 0, sizeof(q));
    memset(a, 0, sizeof(*a));
    q.arg[2] = cmd;
    q.bytes = bytes;
    if (bytes && data) memcpy(q.data, data, bytes);
    return fx_z63_gyro_service.shared(FX_RESOURCE_CALL, owner, token, &q, a);
}

static void start_recorder(void) {
    uint32_t id = fx_z63_recording_begin();
    fx_z63_recording_opened(id, 1u);
    fx_z63_recording_resolve(id, 1u, 1u, 1u);
    assert(fx_z63_recording_phase() == FX_Z63_RECORDING_ACTIVE);
}

int main(int argc, char **argv) {
    compact_motion = argc == 2 && !strcmp(argv[1], "compact");
    compact_results = argc == 2;
    /* Full raw allocation failed once. A later raw-only attach rejects both
     * optional sizes. Only the successful allocations survive reattach. */
    int history_allocs = 5 + compact_motion;
    FxServiceReply a;
    FxPlatformOwner no_cap = {.owner = 1u, .generation = 1u, .capabilities = 0u};
    FxPlatformOwner own = {.owner = 2u, .generation = 1u, .capabilities = FX_SDK_BINDING};

    /* 1. ABI sizes */
    assert(sizeof(FxZ63GyroStatus) == 112u);
    assert(sizeof(FxZ63GyroSampleWire) == 16u);
    assert(sizeof(FxZ63GyroRawWire) == 24u);
    assert(sizeof(FxZ63GyroClipTiming) == 48u);
    assert(sizeof(FxZ63GyroPublish) == 56u);
    assert(sizeof(FxZ63GyroFileOpen) == 104u);
    assert(sizeof(FxZ63GyroFileWrite) == 760u);
    assert(sizeof(FxZ63GyroFileHandle) == 8u);
    assert(sizeof(FxZ63GyroFilePath) == 96u);
    assert(sizeof(FxZ63GyroFileRename) == 192u);
    assert(sizeof(FxZ63GyroClip) == 288u);
    assert(sizeof(FxZ63GyroClipRequest) == 8u);
    assert(sizeof(FxZ63GyroClipMeta) == 88u);
    assert(sizeof(FxZ63GyroRateConfig) == 24u);

    /* Only ATTACH can start a capture, including the very first lease. */
    uint32_t snap[16];
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &no_cap, 10u, 0, 0) == FX_CAPABILITY);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_CAPABILITY);
    own.capabilities |= FX_SDK_FILES;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_INTERRUPTED);
    g_ready = 1;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_INTERRUPTED);
    g_gate = 1; g_master_on = 0;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_INTERRUPTED);
    g_master_on = 1;
    g_route_word = Z63_GYRO_ROUTE_STOCK;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_CAPABILITY);
    g_route_word = 0x14000010u;
    g_create_word = Z63_GYRO_CREATE_STOCK;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_CAPABILITY);
    assert(!g_alloc_calls && !g_open_calls);
    g_create_word = g_route_word;
    g_movie_open_word = Z63_GYRO_MOVIE_OPEN_STOCK;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_CAPABILITY);
    g_movie_open_word = 0x94000010u;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_BUDGET);
    fx_z63_gyro_debug_snapshot(snap);
    assert(!snap[0] && !snap[1] && !snap[2] && !snap[3]);
    g_alloc_ok = 1; /* the raw queue fits but the history queue does not */
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 10u, 0, 0) == FX_OK);
    start_recorder();
    put_sample(2, 3, 4);
    fx_z63_recording_stopped();
    assert(call_gyro(&own, 10u, FX_Z63_GYRO_CLIP_TIMING, 0, 0u, &a) == FX_OK);
    assert(a.value[0] && !a.value[1] && !a.value[2] && !a.value[3]);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_DETACH, &own, 10u, 0, 0) == FX_OK);
    g_alloc_ok = 2; /* history available and post-call routes absent */
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_OK);
    fx_z63_gyro_debug_snapshot(snap);
    assert(snap[0] && snap[1] && snap[2] && snap[3] && g_alloc_calls == history_allocs);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 12u, 0, 0) == FX_BUSY);
    assert(call_gyro(&own, 99u, FX_Z63_GYRO_STATUS, 0, 0u, &a) == FX_STALE);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_PANIC, &own, 12u, 0, 0) == FX_OK);
    ++own.generation;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_DETACH, &own, 11u, 0, 0) == FX_OK);
    --own.generation;

    /* The normal movie descriptor open must belong to the current recorder
     * session and lease even if its publication was deferred by an EVR read. */
    g_movie_state = 0u; /* The request word may stay idle for a camera button take. */
    strcpy(g_descriptor, "A:/DCIM/153_JXCZ/DSC_0001.~OV");
    fx_z63_recording_begin();
    uint32_t old_ticket = recorder_word;
    assert(fxi_gyro_stream_try());
    fx_z63_movie_created(g_descriptor, old_ticket, 11u, 1);
    fxi_gyro_stream_give();
    uint32_t current_take = fx_z63_recording_begin();
    uint32_t ticket = recorder_word;
    fx_z63_gyro_tick(); /* delayed notification from the superseded take */
    fx_z63_movie_created(g_descriptor, 0, 11u, 1);
    fx_z63_movie_created(g_descriptor, 0, 11u, 0); /* special create started before this take */
    fx_z63_movie_created(g_descriptor, old_ticket, 11u, 1);
    fx_z63_movie_created(g_descriptor, ticket, 10u, 1);
    fx_z63_movie_created((const char *)1, ticket, 11u, 1);
    memset(g_descriptor, 'X', sizeof(g_descriptor));
    memcpy(g_descriptor, "A:/DCIM/", 8u); /* valid prefix, no terminator */
    fx_z63_movie_created(g_descriptor, ticket, 11u, 1);
    strcpy(g_descriptor, "A:/FENESTRA/DSC_0001.MOV");
    fx_z63_movie_created(g_descriptor, ticket, 11u, 1);
    strcpy(g_descriptor, "A:/DCIM/../DSC_0001.MOV");
    fx_z63_movie_created(g_descriptor, ticket, 11u, 1);
    strcpy(g_descriptor, "A:/DCIM/153_JXCZ/DSC_0001.JPG");
    fx_z63_movie_created(g_descriptor, ticket, 11u, 1);
    fx_z63_gyro_debug_snapshot(snap);
    assert(!snap[8] && !g_open_calls);

    /* 4. Frame-rate config validation & uncalibrated baseline check */
    FxZ63GyroRateConfig bad_cfg = {24000u, 0u, 0u, 0u, 0u, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &bad_cfg, sizeof(bad_cfg), &a) == FX_ARGUMENT);
    FxZ63GyroRateConfig cfg_q;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, 0, 0u, &a) == FX_OK);
    assert(a.bytes == sizeof(cfg_q));
    memcpy(&cfg_q, a.data, sizeof(cfg_q));
    assert(cfg_q.base_gscale_ppb == 1000000u && cfg_q.fps_num == 0u && cfg_q.calibrated == 0u);

    /* 5. Camera button take, unknown fps, no PTP state changes. */
    assert(g_movie_state == 0u && fxi_gyro_movie_state() == 1u);
    g_ticks = 0u; /* valid zero-valued file-create anchor */
    fx_z63_gyro_tick();
    assert(fxi_gyro_stream_try()); /* create during an active EVR read */
    strcpy(g_descriptor, "A:\\DCIM\\100NV\\DSC_0001.MOV");
    fx_z63_recording_opened(current_take, 1u);
    fx_z63_recording_resolve(current_take, 1u, 1u, 1u);
    assert(fx_z63_recording_phase() == FX_Z63_RECORDING_ACTIVE);
    unsigned events = g_events;
    fx_z63_movie_created(g_descriptor, ticket, 11u, 1); /* PREPARE -> ACTIVE */
    fxi_gyro_stream_give();
    strcpy(g_descriptor, "A:\\DCIM\\100NV\\SECOND.MOV");
    fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1); /* dual writer */
    assert(g_events == events); /* no duplicate create event */
    assert(g_movie_state == 0u && fxi_gyro_movie_state() == 2u);
    fx_z63_gyro_tick();
    g_ticks = 24000000ULL;
    assert(fxi_gyro_stream_try());
    put_sample(0, 0, 0); /* lock collision before the first valid sample */
    /* With history alone a contended result callback must not advertise
     * a lost result on v1. The portable writer rejects that combination. */
    fx_z63_gyro_result_hook(1, g_evr_base, NULL, 0, fxi_gyro_clip, 11u, recorder_word);
    fxi_gyro_stream_give();
    put_sample(10, -20, 30);
    put_sample(90, 90, 90); /* duplicate timestamp */
    --g_ticks;
    put_sample(91, 91, 91); /* backwards timestamp */
    FxZ63GyroPublish early = {0};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_PUBLISH, &early, sizeof(early), &a) == FX_OK);
    fx_z63_gyro_debug_snapshot(snap);
    assert(snap[10] && snap[6] == 1u && snap[8] == 1u && snap[4] == 1u);
    g_ticks = 24024000ULL; /* +1 ms -> 1000 Hz */
    put_sample(11, -21, 31);
    g_ticks = 24048000ULL;
    put_sample(12, -22, 32);
    g_ticks = 24072000ULL;
    assert(fx_z63_recording_stopping() == current_take);
    assert(g_movie_state == 0u && fxi_gyro_movie_state() == 0u);
    fx_z63_gyro_tick();

    g_movie_state = 2u; /* A stale request word cannot revive a draining take. */
    assert(fxi_gyro_movie_state() == 0u);
    fx_z63_movie_created(g_descriptor, ticket, 11u, 1);
    fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1);
    fx_z63_gyro_debug_snapshot(snap);
    assert(snap[8] == 1u);
    fx_z63_recording_finish(current_take);
    assert(fxi_gyro_movie_state() == 0u); /* IDLE cannot revive the stale 2 */
    put_sample(55, 55, 55);
    g_movie_state = 0u;

    /* Record clip 2 with 24000/1001 fps and 60000/1001 reference */
    FxZ63GyroRateConfig rate24 = {24000u, 1001u, 1000000u, 60000u, 1001u, 1u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &rate24, sizeof(rate24), &a) == FX_OK);
    g_movie_state = 1u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0002.MP3", 1);
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0002.Mp4", 1);
    g_movie_state = 2u;
    g_ticks = 48000000ULL;
    put_sample(100, -200, 300);
    g_ticks = 48048000ULL; /* +2 ms -> 500 Hz */
    put_sample(101, -201, 301);
    g_ticks = 48096000ULL;
    put_sample(102, -202, 302);
    g_movie_state = 0u;

    /* 6. CLIP_GET + CLIP_META + CLIP_SAMPLES + CLIP_RELEASE for clip 1 */
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
    assert(a.value[0] == 1u && a.bytes == sizeof(FxZ63GyroClip));
    FxZ63GyroClip c1;
    memcpy(&c1, a.data, sizeof(c1));
    assert(c1.reserved == 0u && c1.dropped == 3u);
    assert(c1.samples == 3u && c1.tick_hz == 24000000u);
    assert(strcmp(c1.path, "A:\\DCIM\\100NV\\DSC_0001.MOV") == 0);
    assert(a.value[1] == 0u);          /* fps unknown on clip 1 */
    assert(a.value[2] == 1000000u);    /* base gscale 0.001 */
    assert(a.value[3] == 1000u);       /* measured 1000 Hz */

    FxZ63GyroClipRequest mr1 = {c1.id, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_META, &mr1, sizeof(mr1), &a) == FX_OK);
    assert(a.bytes == sizeof(FxZ63GyroClipMeta));
    FxZ63GyroClipMeta m1;
    memcpy(&m1, a.data, sizeof(m1));
    assert(m1.version == FX_Z63_GYRO_META_VERSION && m1.dropped == 3u);
    FxZ63GyroClipTiming timing;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, &mr1, sizeof(mr1), &a) == FX_OK);
    assert(a.value[0] == 1u && a.bytes == sizeof(timing));
    memcpy(&timing, a.data, sizeof(timing));
    assert(a.value[1] == 1u && a.value[2] == 3u && !a.value[3]);
    FxZ63GyroClipRequest motion_req = {c1.id, 9u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_MOTION, &motion_req, sizeof(motion_req), &a) == FX_ARGUMENT);
    motion_req.max_samples = 1u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_MOTION, &motion_req, sizeof(motion_req), &a) == FX_OK);
    FxZ63GyroMotionWire row;
    assert(a.bytes == sizeof(row) && a.value[0] == 1u);
    memcpy(&row, a.data, sizeof(row));
    assert(row.flags == (GYRO_M_PRIMARY | GYRO_M_GAP) && !row.stamp && !row.count);
    assert(!row.index && row.v[0] == 10 && row.v[3] == INT16_MIN);
    assert(timing.version == 1u && timing.id == c1.id && timing.flags == 7u);
    assert(timing.tick_hz == c1.tick_hz && !timing.open_ticks);
    assert(timing.first_ticks == 24000000ULL && timing.last_ticks == 24048000ULL);
    assert(timing.stop_ticks == 24072000ULL);
    assert(m1.tscale_fs == 41666667ULL);
    assert(m1.duration_ticks == 48000ULL);
    assert(m1.sample_rate_hz == 1000u);
    assert(m1.rec_size == 0x1234u && m1.rec_file_type == 2u);
    assert(m1.gscale_ppb == 1000000u && !m1.ref_fps_num);
    assert(!(m1.scale_flags & FX_Z63_GYRO_SCALE_CALIBRATED));
    assert((m1.scale_flags & FX_Z63_GYRO_SCALE_FPS_SCALED) == 0u);
    assert((m1.scale_flags & FX_Z63_GYRO_SCALE_MEASURED_RATE) != 0u);

    FxZ63GyroClipRequest sr1 = {c1.id, 10u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_SAMPLES, &sr1, sizeof(sr1), &a) == FX_OK);
    assert(a.value[0] == 3u && a.bytes == 3u * sizeof(FxZ63GyroSampleWire));
    FxZ63GyroSampleWire sw[3];
    memcpy(sw, a.data, sizeof(sw));
    assert(sw[0].v[0] == 10 && sw[0].v[1] == -20 && sw[0].v[2] == 30);
    assert(sw[2].v[0] == 12 && sw[2].ticks == 24048000ULL);
    /* No more samples for clip 1 (clip 2 stays untouched) */
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_SAMPLES, &sr1, sizeof(sr1), &a) == FX_OK);
    assert(a.value[0] == 0u && a.bytes == 0u);
    /* Release clip 1 */
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr1, sizeof(mr1), &a) == FX_OK);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_SAMPLES, &sr1, sizeof(sr1), &a) == FX_STALE);

    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_MOTION, &motion_req, sizeof(motion_req), &a) == FX_STALE);
    /* 7. CLIP_GET + CLIP_META for clip 2 (24000/1001 vs 60000/1001 -> 400000 ppb) */
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
    assert(a.value[0] == 1u);
    FxZ63GyroClip c2;
    memcpy(&c2, a.data, sizeof(c2));
    assert(!c2.dropped && c2.samples == 3u && strcmp(c2.path, "A:\\DCIM\\100NV\\DSC_0002.Mp4") == 0);
    assert(a.value[1] == (((uint64_t)24000u << 32) | 1001u));
    assert(a.value[2] == 400000u);
    assert(a.value[3] == 500u);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_META, 0, 0u, &a) == FX_OK);
    FxZ63GyroClipMeta m2;
    memcpy(&m2, a.data, sizeof(m2));
    assert(m2.fps_num == 24000u && m2.fps_den == 1001u && m2.fps_source == FX_Z63_GYRO_FPS_SRC_EXTERNAL);
    assert(m2.gscale_ppb == 400000u);
    assert((m2.scale_flags & FX_Z63_GYRO_SCALE_FPS_SCALED) != 0u);
    assert((m2.scale_flags & FX_Z63_GYRO_SCALE_CALIBRATED) != 0u);
    assert(m2.sample_rate_hz == 500u);
    FxZ63GyroClipRequest mr2 = {c2.id, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, &mr1, sizeof(mr1), &a) == FX_STALE);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RAW_SAMPLES, &sr1, sizeof(sr1), &a) == FX_STALE);
    FxZ63GyroClipRequest raw_req = {c2.id, 33u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RAW_SAMPLES, &raw_req, sizeof(raw_req), &a) == FX_ARGUMENT);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RAW_SAMPLES, &mr2, sizeof(mr2), &a) == FX_ARGUMENT);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, &raw_req, sizeof(raw_req), &a) == FX_ARGUMENT);
    raw_req.max_samples = 2u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RAW_SAMPLES, &raw_req, sizeof(raw_req), &a) == FX_OK);
    FxZ63GyroRawWire raw[2];
    assert(a.value[0] == 2u && a.bytes == sizeof(raw));
    memcpy(raw, a.data, sizeof(raw));
    assert(raw[0].ticks == c2.start_ticks && !raw[0].reserved && !raw[1].reserved);
    assert(raw[1].v[0] == 101 && raw[1].v[1] == -201 && raw[1].v[2] == 301);
    assert(raw[1].v[3] == -32768 && raw[1].v[4] == 2 && raw[1].v[5] == 32767);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_SAMPLES, &raw_req, sizeof(raw_req), &a) == FX_OK);
    assert(a.value[0] == 1u && a.bytes == sizeof(sw[0]));
    memcpy(sw, a.data, sizeof(sw[0]));
    assert(sw[0].v[0] == 102);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr2, sizeof(mr2), &a) == FX_OK);

    /* 8. Scale check: 120/1 vs 60/1 -> 2000000 ppb */
    FxZ63GyroRateConfig rate120 = {120u, 1u, 1000000u, 60u, 1u, 1u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &rate120, sizeof(rate120), &a) == FX_OK);
    start_recorder();
    g_ticks = 60000000ULL;
    put_sample(1, 2, 3);
    g_ticks = 60024000ULL;
    put_sample(4, 5, 6);
    fx_z63_recording_stopped();
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
    assert(a.value[0] == 1u && a.value[2] == 2000000u);
    FxZ63GyroClip c3;
    memcpy(&c3, a.data, sizeof(c3));
    FxZ63GyroClipRequest mr3 = {c3.id, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, 0, 0u, &a) == FX_OK);
    memcpy(&timing, a.data, sizeof(timing));
    assert(timing.id == c3.id && !timing.open_ticks && timing.flags == 6u);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr3, sizeof(mr3), &a) == FX_OK);

    /* No frame rate for this clip: report the base, never a reference calibration. */
    FxZ63GyroRateConfig no_rate = {0u, 0u, 1000000u, 60u, 1u, 1u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &no_rate, sizeof(no_rate), &a) == FX_OK);
    start_recorder();
    put_sample(1, 2, 3);
    fx_z63_recording_stopped();
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_META, 0, 0u, &a) == FX_OK);
    memcpy(&m2, a.data, sizeof(m2));
    assert(a.bytes == sizeof(m2) && m2.gscale_ppb == 1000000u);
    assert(!(m2.scale_flags & (FX_Z63_GYRO_SCALE_CALIBRATED | FX_Z63_GYRO_SCALE_FPS_SCALED)));
    FxZ63GyroClipRequest mr4 = {m2.id, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr4, sizeof(mr4), &a) == FX_OK);

    /* A create in state 1 can be the first observation of the previous
     * clip ending. Stall that callback while the EVR lock is held. */
    for (unsigned named = 0; named < 2; ++named) {
        g_movie_state = 1u;
        if (named) fx_z63_gyro_note_video_open("A:/DCIM/FIRST.MOV", 1);
        else start_recorder();
        g_movie_state = 2u;
        ++g_ticks;
        put_sample(3, 4, 5);
        if (!named) fx_z63_recording_stopped();
        g_movie_state = 1u;
        ++g_ticks;
        uint64_t switch_ticks = g_ticks;
        assert(fxi_gyro_stream_try());
        fx_z63_gyro_note_video_open("A:/DCIM/SECOND.NEV", 1);
        fxi_gyro_stream_give();
        g_movie_state = 2u;
        ++g_ticks;
        put_sample(6, 7, 8);
        g_movie_state = 0u;
        ++g_ticks;
        for (unsigned second = 0; second < 2; ++second) {
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
            memcpy(&c3, a.data, sizeof(c3));
            assert(a.value[0] && c3.samples == 1u && !c3.dropped);
            assert(!strcmp(c3.path, second ? "A:/DCIM/SECOND.NEV" : named ? "A:/DCIM/FIRST.MOV" : ""));
            mr4.id = c3.id;
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, &mr4, sizeof(mr4), &a) == FX_OK);
            memcpy(&timing, a.data, sizeof(timing));
            assert((second ? timing.open_ticks : timing.stop_ticks) == switch_ticks);
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr4, sizeof(mr4), &a) == FX_OK);
        }
    }

    /* A rejected take can own a name before its first sample. A new take
     * may begin without an intervening tick, even while EVR owns the lock. */
    for (unsigned named = 0; named < 2; ++named) {
        uint32_t canceled = fx_z63_recording_begin();
        strcpy(g_descriptor, "A:/DCIM/153_JXCZ/OLD_0001.~OV");
        fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1);
        assert(fx_z63_recording_aborting() == canceled);
        fx_z63_recording_finish(canceled);
        uint32_t next = fx_z63_recording_begin();
        if (named) {
            strcpy(g_descriptor, "A:/DCIM/153_JXCZ/DSC_3830.~OV");
            assert(fxi_gyro_stream_try());
            fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1);
            fxi_gyro_stream_give();
        }
        fx_z63_recording_opened(next, 1u);
        fx_z63_recording_resolve(next, 1u, 1u, 1u);
        ++g_ticks;
        put_sample(6, 7, 8);
        fx_z63_recording_stopped();
        for (unsigned second = 0; second < 2; ++second) {
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
            memcpy(&c3, a.data, sizeof(c3));
            assert(a.value[0] && c3.samples == second);
            assert(!strcmp(c3.path, second ? (named ? g_descriptor : "") : "A:/DCIM/153_JXCZ/OLD_0001.~OV"));
            mr4.id = c3.id;
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr4, sizeof(mr4), &a) == FX_OK);
        }
    }

    /* No tick between two active takes. Check a missing first path, a
     * missing second path, and a sample arriving before the second path. */
    for (unsigned mode = 0; mode < 3; ++mode) {
        start_recorder();
        strcpy(g_descriptor, "A:/DCIM/153_JXCZ/DSC_3829.MOV");
        if (mode != 0u) fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1);
        uint64_t first = ++g_ticks;
        put_sample(1, 2, 3);
        fx_z63_recording_stopped();
        start_recorder();
        uint64_t second = ++g_ticks;
        if (mode == 2u) put_sample(4, 5, 6);
        strcpy(g_descriptor, "A:/DCIM/153_JXCZ/DSC_3830.MOV");
        if (mode != 1u) fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1);
        if (mode == 2u) ++g_ticks;
        put_sample(7, 8, 9);
        fx_z63_recording_stopped();
        g_movie_state = 2u;
        ++g_ticks;
        put_sample(10, 11, 12); /* stale PTP state after a stop without a tick */
        assert(fxi_gyro_movie_state() == 0u);
        g_movie_state = 0u;
        for (unsigned i = 0; i < 2; ++i) {
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
            memcpy(&c3, a.data, sizeof(c3));
            assert(a.value[0] && c3.samples == 1u + (i && mode == 2u));
            assert(c3.start_ticks == (i ? second : first));
            const char *name = i ? g_descriptor : "A:/DCIM/153_JXCZ/DSC_3829.MOV";
            assert(!strcmp(c3.path, mode == i ? "" : name));
            mr4.id = c3.id;
            assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr4, sizeof(mr4), &a) == FX_OK);
        }
    }

    /* A verified name queued under EVR contention can still be consumed
     * before closing the same slot during drain or immediately after IDLE. */
    for (unsigned idle = 0; idle < 2; ++idle) {
        start_recorder();
        ++g_ticks;
        put_sample(4, 5, 6);
        ++g_ticks;
        assert(fxi_gyro_stream_try());
        fx_z63_movie_created(g_descriptor, recorder_word, 11u, 1);
        fxi_gyro_stream_give();
        uint32_t draining = fx_z63_recording_stopping();
        if (idle) fx_z63_recording_finish(draining);
        fx_z63_gyro_tick();
        if (!idle) fx_z63_recording_finish(draining);
        assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
        memcpy(&c3, a.data, sizeof(c3));
        assert(a.value[0] && c3.samples == 1u && !strcmp(c3.path, g_descriptor));
        mr4.id = c3.id;
        assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr4, sizeof(mr4), &a) == FX_OK);
    }

    /* Saturate the motion cursor first, with two packets per EVR sample.
     * Exercise wrap, multi-packet overflow, legacy reads and release without drain. */
    have_history = 1;
    start_recorder();
    for (unsigned i = 0; i < 2050; ++i) {
        if (i) next_packet(i * 2u - 1u);
        next_packet(i * 2u);
        g_ticks += 384000;
        put_sample(0, 0, 0);
    }
    fx_z63_recording_stopped();
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, 0, 0u, &a) == FX_OK);
    assert(a.value[2] == (compact_motion ? 2047u : 4095u));
    assert(a.value[2] + a.value[3] == 4099u);
    memcpy(&timing, a.data, sizeof(timing));
    FxZ63GyroClipRequest req5 = {timing.id, 8u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_MOTION, &req5, sizeof(req5), &a) == FX_OK);
    assert(a.value[0] == 8u && a.bytes == 768u);
    for (unsigned i = 0; i < 8; ++i) {
        memcpy(&row, a.data + i * sizeof(row), sizeof(row));
        assert(row.stamp == 8000u * (i+1) && row.count == 1u && row.index == (i+1)/2);
        assert(row.flags == (i%2 ? GYRO_M_HISTORY : GYRO_M_HISTORY | GYRO_M_PRIMARY | GYRO_M_MATCH));
        assert(row.history[0][2] == (int)(200 + i) && row.history[4][0] == INT16_MIN);
    }
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RAW_SAMPLES, &req5, sizeof(req5), &a) == FX_OK);
    assert(a.value[0] == 8u && a.bytes == 192u);
    req5.max_samples = 0;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &req5, sizeof(req5), &a) == FX_OK);
    start_recorder();
    ++g_ticks;
    history.next = 8; /* invalid publication index: retain only the matching unclocked snapshot */
    put_sample(0, 0, 0);
    ++g_ticks;
    put_sample(3, 0, 0); /* decoded fields disagree with this snapshot */
    ++g_ticks;
    history.next = 4100u & 7u;
    next_packet(4100);
    published[0]--; /* history cursor already advanced, snapshot not published */
    put_sample(0, 0, 0);
    ++g_ticks;
    /* Cursor already advanced but neither copy counter incremented yet.
     * Identical values must not assign the new clock, even at clip start. */
    published[1]--;
    put_sample(0, 0, 0);
    ++g_ticks;
    published[0]++;
    published[1]++;
    change_snapshot = 1;
    put_sample(0, 0, 0);
    change_snapshot = 0;
    fx_z63_recording_stopped();
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_TIMING, 0, 0u, &a) == FX_OK);
    assert(a.value[2] == 5u && !a.value[3]);
    memcpy(&timing, a.data, sizeof(timing));
    req5.id = timing.id;
    req5.max_samples = 8u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_MOTION, &req5, sizeof(req5), &a) == FX_OK);
    assert(a.value[0] == 5u);
    memcpy(&row, a.data + 3 * sizeof(row), sizeof(row));
    assert(row.flags == (GYRO_M_PRIMARY | GYRO_M_GAP | GYRO_M_SNAPSHOT) && !row.stamp);
    memcpy(&row, a.data + 4 * sizeof(row), sizeof(row));
    assert(row.flags == (GYRO_M_PRIMARY | GYRO_M_GAP) && !row.stamp && !row.history[0][0]);
    memcpy(&row, a.data + 2 * sizeof(row), sizeof(row));
    assert(row.flags == (GYRO_M_PRIMARY|GYRO_M_GAP|GYRO_M_SNAPSHOT) && !row.stamp);
    memcpy(&row, a.data, sizeof(row));
    assert(row.flags == (GYRO_M_PRIMARY|GYRO_M_GAP|GYRO_M_SNAPSHOT) && !row.stamp && !row.count);
    memcpy(&row, a.data + sizeof(row), sizeof(row));
    assert(row.flags == (GYRO_M_PRIMARY|GYRO_M_GAP) && !row.history[4][2]);
    req5.max_samples = 0;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &req5, sizeof(req5), &a) == FX_OK);
    have_history = 0;

    /* 9. Ring saturation & drop counter (host cap = 4096, usable = 4095) */
    start_recorder();
    for (uint32_t i = 0u; i < 4100u; ++i) {
        g_ticks = 70000000ULL + i * 24000ULL;
        put_sample((int16_t)i, 0, 0);
    }
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_STATUS_V2, 0, 0u, &a) == FX_OK);
    FxZ63GyroStatus st2;
    memcpy(&st2, a.data, sizeof(st2));
    assert(st2.ring_count == 4095u && st2.ring_dropped == 8u);

    /* Drain via legacy SAMPLE_READ (op 2) */
    FxZ63GyroReadRequest rr = {48u, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_SAMPLE_READ, &rr, sizeof(rr), &a) == FX_OK);
    assert(a.value[0] == 48u && a.bytes == 48u * sizeof(FxZ63GyroSampleWire));
    fx_z63_recording_stopped();
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_DONE, 0, 0u, &a) == FX_OK);

    /* Each format uses its own setting pair. No injected fps or scale. */
    const uint64_t size_keys[] = { Z63_GYRO_SIZE_0F02, Z63_GYRO_SIZE_0F3F, Z63_GYRO_SIZE_0F41,
        Z63_GYRO_SIZE_0F43, Z63_GYRO_SIZE_0F4F, Z63_GYRO_SIZE_0F4E };
    const uint64_t rate_keys[] = { Z63_GYRO_RATE_0F03, Z63_GYRO_RATE_0F40, Z63_GYRO_RATE_0F42,
        Z63_GYRO_RATE_0F44, Z63_GYRO_RATE_0F51, Z63_GYRO_RATE_0F50 };
    const uint32_t nums[] = {240000, 200, 120000, 100, 60000, 50, 30000, 25, 24000, 0};
    const uint32_t dens[] = {1001, 1, 1001, 1, 1001, 1, 1001, 1, 1001, 0};
    FxZ63GyroRateConfig clear = {0};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &clear, sizeof(clear), &a) == FX_OK);
    for (unsigned i = 0; i < 10u; ++i) {
        g_rec_file_type = i % 6u + 1u;
        g_rate_key = rate_keys[i % 6u]; g_size_key = size_keys[i % 6u];
        g_rate = i;
        start_recorder();
        put_sample(1, 2, 3);
        if (i == 0u) fxi_gyro_missed_sample((c1.id << 3) | 3u); /* stale producer */
        g_rate = 99u;
        fx_z63_recording_stopped();
        assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_META, 0, 0u, &a) == FX_OK);
        memcpy(&m2, a.data, sizeof(m2));
        assert(!m2.dropped && m2.rec_file_type == g_rec_file_type && m2.rec_size == g_rec_size);
        assert(m2.fps_num == nums[i] && m2.fps_den == dens[i]);
        assert(m2.fps_source == (i == 9u ? FX_Z63_GYRO_FPS_SRC_UNKNOWN : FX_Z63_GYRO_FPS_SRC_SETTING));
        assert(!(m2.scale_flags & FX_Z63_GYRO_SCALE_CALIBRATED));
        mr4.id = m2.id;
        assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr4, sizeof(mr4), &a) == FX_OK);
    }

    /* 10. Legacy VIDEO_PATH, PUBLISH, STATUS */
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_VIDEO_PATH, 0, 0u, &a) == FX_OK);
    assert(a.bytes == FX_Z63_GYRO_VIDEO_PATH_BYTES);
    FxZ63GyroPublish pub;
    memset(&pub, 0, sizeof(pub));
    pub.clips_done = 2u; pub.rows = 123u; pub.recording = 0u; pub.last_error = 0u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_PUBLISH, &pub, sizeof(pub), &a) == FX_OK);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_STATUS, 0, 0u, &a) == FX_OK);
    assert(a.bytes == 16u);
    uint32_t legacy_st[4];
    memcpy(legacy_st, a.data, sizeof(legacy_st));
    assert(legacy_st[0] == 2u && legacy_st[1] == 123u && legacy_st[2] == 0u && legacy_st[3] == 0u);

    /* File operations belong to one completed, nonempty recording. */
    FxZ63GyroFileOpen fo = {"A:\\DCIM\\100NV\\DSC_0001.tmp", FX_Z63_GYRO_OPEN_FLAGS, 0u};
    FxZ63GyroFilePath fp = {"A:\\DCIM\\100NV\\DSC_0001.gcsv"};
    FxZ63GyroFileRename fr = {"A:\\DCIM\\100NV\\DSC_0001.tmp", "A:\\DCIM\\100NV\\DSC_0001.gcsv"};
    FxZ63GyroFileWrite fw = {.handle = 7u, .bytes = 12u, .data = "GYROFLOW IMU"};
    FxZ63GyroFileHandle fh = {FX_Z63_GYRO_HANDLE_ANY, 0u};
#define FILE_CALL(op, req) call_gyro(&own, 11u, FX_Z63_GYRO_FILE_##op, &(req), sizeof(req), &a)
    assert(FILE_CALL(OPEN, fo) != FX_OK && !g_open_calls);
    g_movie_state = 1u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0001.MOV", 1);
    g_movie_state = 2u;
    put_sample(1, 2, 3);
    assert(FILE_CALL(OPEN, fo) != FX_OK && !g_open_calls);
    g_movie_state = 0u;
    fx_z63_gyro_tick();
    FxZ63GyroFileOpen bad = fo;
    strcpy(bad.path, "A:\\DCIM\\..\\BAD.tmp");
    assert(FILE_CALL(OPEN, bad) != FX_OK);
    strcpy(bad.path, "A:\\DCIM\\100NV\\DSC_0002.tmp");
    assert(FILE_CALL(OPEN, bad) != FX_OK);
    bad = fo; bad.flags = 0x101u;
    assert(FILE_CALL(OPEN, bad) != FX_OK && !g_open_calls);
    assert(FILE_CALL(REMOVE, fp) != FX_OK && !g_remove_calls);
    strcpy(fp.path, fo.path);
    assert(FILE_CALL(REMOVE, fp) != FX_OK && !g_remove_calls);
    assert(FILE_CALL(RENAME, fr) != FX_OK && !g_rename_calls);
    low = 1;
    assert(FILE_CALL(OPEN, fo) == FX_INTERRUPTED && !g_open_calls);
    low = 0;
    assert(FILE_CALL(OPEN, fo) == FX_OK && a.value[0] == 7u && g_open_calls == 1);
    assert(FILE_CALL(OPEN, fo) == FX_BUSY);
    uint32_t event[11] = {0};
    event[10] = 1;
    assert(!fx_port_loss_event(event, 24) && !fxi_gyro_media_removed());
    assert(!fx_port_loss_event(event, 25));
    assert(FILE_CALL(WRITE, fw) == FX_OK && !a.value[0] && g_last_written_len == 12u);
    assert(FILE_CALL(RENAME, fr) != FX_OK && !g_rename_calls);
    assert(FILE_CALL(CLOSE, fh) == FX_OK && !a.value[0] && g_close_calls == 1);
    fw.handle = FX_Z63_GYRO_HANDLE_ANY;
    assert(FILE_CALL(WRITE, fw) == FX_STALE && g_write_calls == 1);
    fw.handle = 7u;
    FxZ63GyroFileRename other = fr;
    strcpy(other.to, "A:\\DCIM\\100NV\\DSC_0002.gcsv");
    assert(FILE_CALL(RENAME, other) != FX_OK && !g_rename_calls);
    assert(FILE_CALL(RENAME, fr) == FX_OK && g_rename_calls == 1);
    assert(!strcmp(g_last_to, fr.to) && !strcmp(g_last_from, fo.path));
    assert(FILE_CALL(RENAME, fr) != FX_OK && g_rename_calls == 1);
    assert(FILE_CALL(REMOVE, fp) != FX_OK && !g_remove_calls);

    /* A short write cannot be committed. Release only our own temporary. */
    assert(FILE_CALL(OPEN, fo) == FX_OK);
    g_short_write = 1;
    assert(FILE_CALL(WRITE, fw) == FX_OK && a.value[0] == FX_IO);
    assert(FILE_CALL(CLOSE, fh) == FX_OK);
    assert(FILE_CALL(RENAME, fr) != FX_OK && g_rename_calls == 1);
    assert(FILE_CALL(REMOVE, fp) == FX_OK && g_remove_calls == 1);
    g_short_write = 0;
    assert(FILE_CALL(OPEN, fo) == FX_OK);
    fx_port_media_lost = 1u;
    assert(FILE_CALL(WRITE, fw) == FX_INTERRUPTED && g_write_calls == 2);
    fx_port_media_lost = 0u;
    g_gate = 0;
    assert(FILE_CALL(WRITE, fw) != FX_OK && g_write_calls == 2);
    fx_z63_gyro_tick();
    assert(g_close_calls == 3 && g_last_closed_fd == 7);
    fx_z63_gyro_debug_snapshot(snap);
    assert(!snap[0] && !snap[2] && !snap[3] && !snap[10]);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_DETACH, &own, 11u, 0, 0) == FX_OK);
    g_gate = 1;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 12u, 0, 0) == FX_OK);
    assert(call_gyro(&own, 12u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK && !a.bytes);
    g_ready = 0;
    assert(call_gyro(&own, 12u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) != FX_OK);
    assert(g_open_calls == 3 && g_alloc_calls == history_allocs);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_PANIC, &own, 12u, 0, 0) == FX_OK);
    g_ready = 1;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 13u, 0, 0) == FX_OK);
    g_movie_state = 2u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0001.MOV", 1);
    put_sample(4, 5, 6);
    g_movie_state = 0u;
    assert(call_gyro(&own, 13u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_OK);
    FxZ63GyroFileOpen gro = {"A:\\DCIM\\100NV\\DSC_0001.grt", FX_Z63_GYRO_OPEN_FLAGS, 0u};
    FxZ63GyroFileHandle grh = {8u, 0u};
    FxZ63GyroFileRename grr = {"A:\\DCIM\\100NV\\DSC_0001.grt", "A:\\DCIM\\100NV\\DSC_0001.graw"};
#define BOTH(op, req) call_gyro(&own, 13u, FX_Z63_GYRO_FILE_##op, &(req), sizeof(req), &a)
    assert(BOTH(OPEN, gro) == FX_OK && a.value[0] == 8u);
    assert(BOTH(OPEN, gro) == FX_BUSY && BOTH(CLOSE, fh) == FX_STALE);
    fw.handle = 8u;
    assert(BOTH(WRITE, fw) == FX_OK && !a.value[0]);
    assert(BOTH(CLOSE, grh) == FX_OK);
    other = grr;
    strcpy(other.to, fr.to);
    assert(BOTH(RENAME, other) == FX_ARGUMENT);
    assert(BOTH(RENAME, grr) == FX_OK && !a.value[0]);
    assert(!strcmp(g_last_to, grr.to) && !strcmp(g_last_from, gro.path));
    assert(BOTH(OPEN, gro) == FX_OK);
    fw.handle = 7u;
    g_stop_during_write = 1;
    assert(call_gyro(&own, 13u, FX_Z63_GYRO_FILE_WRITE, &fw, sizeof(fw), &a) == FX_OK);
    assert(g_close_calls == 6 && g_remove_calls == 4 && g_rename_calls == 2);
    g_master_on = 0;
    fx_z63_gyro_service.stop();
    fx_z63_gyro_debug_snapshot(snap);
    assert(!snap[0] && !snap[1] && !snap[2] && !snap[3]);
    g_master_on = 1;
    /* A secondary eject revokes a queued path and open handles, never the boot volume. */
    g_stop_during_write = 0;
    strcpy(fo.path, "B:/DCIM/100NV/DSC_0001.tmp");
    for (unsigned pass = 0; pass < 3; ++pass) {
        uint64_t token = 20u + pass;
        assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, token, 0, 0) == FX_OK);
        g_movie_state = 2u;
        if (!pass) assert(fxi_gyro_stream_try());
        fx_z63_gyro_note_video_open("B:/DCIM/100NV/DSC_0001.MOV", 1);
        if (!pass) {
            assert(!fx_port_loss_event(event, 24));
            assert(!fx_port_loss_event(event, 25));
            fxi_gyro_stream_give();
        }
        put_sample(1, 2, 3);
        g_movie_state = 0u;
        fx_z63_gyro_tick();
        assert(fxi_gyro_media_removed() == !pass);
        int opens = g_open_calls, writes = g_write_calls, closes = g_close_calls, removes = g_remove_calls;
        FxResult open_rc = call_gyro(&own, token, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a);
        assert(g_open_calls == opens + (pass != 0));
        if (!pass) assert(open_rc == FX_INTERRUPTED);
        if (pass) {
            assert(open_rc == FX_OK && a.value[0] == 7u);
            if (pass == 1) {
                assert(!fx_port_loss_event(event, 24) && !fx_port_media_removed());
                assert(!fx_port_loss_event(event, 25) && fxi_gyro_media_removed());
            }
            FxResult wr = call_gyro(&own, token, FX_Z63_GYRO_FILE_WRITE, &fw, sizeof(fw), &a);
            assert(wr == (pass == 1 ? FX_INTERRUPTED : FX_OK));
            assert(g_write_calls == writes + (pass == 2));
        }
        assert(fx_z63_gyro_service.shared(FX_RESOURCE_DETACH, &own, token, 0, 0) == FX_OK);
        assert(g_close_calls == closes + (pass == 2) && g_remove_calls == removes + (pass == 2));
    }
    g_alloc_ok = 3;
    g_result_word = 0x94000010u;
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 14u, 0, 0) == FX_OK);
    assert(g_alloc_calls == 6 + compact_results);
    for (unsigned pass = 0; pass < 2; ++pass) {
        start_recorder();
        ++g_ticks;
        put_sample(2, 3, 4);
        uint32_t word = fxi_gyro_clip;
        uint8_t output[132] = {0};
        fx_z63_gyro_result_hook(1, g_evr_base, output, 0, word, 13u, recorder_word); /* expired lease */
        fx_z63_gyro_result_hook(1, g_evr_base, output, 0, word - 8u, 14u, recorder_word); /* expired clip */
        assert(fxi_gyro_stream_try());
        fx_z63_gyro_result_hook(1, g_evr_base, output, 0, word, 14u, recorder_word);
        fxi_gyro_stream_give();
        for (unsigned i = 0; i < (pass ? 2u : 1025u); ++i) {
            output[0] = (uint8_t)(pass * 100u + i);
            fx_z63_gyro_result_hook(1, g_evr_base, output, 0, word, 14u, recorder_word);
        }
        fx_z63_recording_stopped();
        ++g_ticks;
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_TIMING, 0, 0u, &a) == FX_OK);
        uint32_t kept = pass ? 2u : (compact_results ? 511u : 1023u);
        assert(a.value[1] == 2u && (a.value[2] >> 32) == kept);
        assert((uint32_t)a.value[2] == 1u && (a.value[3] >> 32) + kept == (pass ? 3u : 1026u));
        memcpy(&timing, a.data, sizeof(timing));
        FxZ63GyroClipRequest events = {timing.id, 5u};
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_RESULTS, &events, sizeof(events), &a) == FX_ARGUMENT);
        events.max_samples = 4u;
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_RESULTS, &events, sizeof(events), &a) == FX_OK);
        assert(a.value[0] == (pass ? 2u : 4u) && a.bytes == a.value[0] * sizeof(FxZ63GyroResultWire));
        for (unsigned j = 0; j < a.value[0]; ++j) {
            FxZ63GyroResultWire event;
            memcpy(&event, a.data + j * sizeof(event), sizeof(event));
            assert(event.kind == 1u && event.observed == 1u && event.data[0] == pass * 100u + j);
            assert(event.flags == 1u && !event.reserved && event.v[0] == 2 && event.v[5] == 32767);
            for (unsigned k = 8; k < sizeof(event.data); ++k) assert(!event.data[k]);
        }
        events.max_samples = 0;
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_RELEASE, &events, sizeof(events), &a) == FX_OK);
    }
    /* Results can precede both the first EVR sample and the movie path.
     * Canceled and superseded recordings must not lend their rows to the next one. */
    for (unsigned step = 0; step < 4; ++step) {
        uint8_t out[132] = {0x7f};
        start_recorder();
        uint32_t entry = fxi_gyro_clip;
        uint32_t obsolete = recorder_word;
        fx_z63_gyro_result_hook(1, g_evr_base, out, 0, entry, 14u, recorder_word);
        assert(fxi_gyro_stream_try());
        fx_z63_gyro_result_hook(2, 0, out, 0, entry, 14u, recorder_word);
        fxi_gyro_stream_give();
        if (step & 1u) {
            fx_z63_recording_stopped();
            fx_z63_gyro_tick();
            assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_GET, 0, 0, &a) == FX_OK);
            assert(!a.value[0]);
        }
        start_recorder(); /* No idle observation on even steps. */
        assert(recorder_word != obsolete);
        assert(fxi_gyro_clip == entry);
        fx_z63_gyro_result_hook(2, 0, out, 0, entry, 14u, obsolete);
        fx_z63_gyro_result_hook(2, 0, out, 0, entry, 14u, 0);
        if (step == 2u) fx_z63_movie_created(g_descriptor, recorder_word, 14u, 1u);
        uint64_t begin = ++g_ticks;
        for (unsigned kind = 1u; kind <= 3u; ++kind) {
            out[0] = (uint8_t)(step * 10u + kind);
            fx_z63_gyro_result_hook(kind, 0, out, 0, fxi_gyro_clip, 14u, recorder_word);
            ++g_ticks;
        }
        /* Count invalid output and a lock collision. Ignore stale owners. */
        fx_z63_gyro_result_hook(2, 0, NULL, 0, fxi_gyro_clip, 14u, recorder_word);
        assert(fxi_gyro_stream_try());
        fx_z63_gyro_result_hook(2, 0, out, 0, fxi_gyro_clip, 13u, recorder_word);
        fx_z63_gyro_result_hook(2, 0, out, 0, fxi_gyro_clip, 14u, recorder_word);
        if (step == 3u) fx_z63_movie_created(g_descriptor, recorder_word, 14u, 1u);
        fxi_gyro_stream_give();
        if (!step) fx_z63_movie_created(g_descriptor, recorder_word, 14u, 1u);
        put_sample(4, 1, 3);
        if (step == 1u) fx_z63_movie_created(g_descriptor, recorder_word, 14u, 1u);
        ++g_ticks;
        out[0] = 90u;
        fx_z63_gyro_result_hook(1, 0, out, 0, fxi_gyro_clip, 14u, recorder_word);
        fx_z63_recording_stopped();
        ++g_ticks;
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_TIMING, 0, 0, &a) == FX_OK);
        assert(a.value[1] == 2u && (a.value[2] >> 32) == 4u);
        assert((a.value[3] >> 32) == 2u);
        memcpy(&timing, a.data, sizeof(timing));
        assert(timing.flags == 7u && timing.first_ticks == begin + 3u);
        FxZ63GyroClipRequest read = {timing.id, 4u};
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_RESULTS, &read, sizeof(read), &a) == FX_OK);
        assert(a.value[0] == 4u && a.bytes == 4u * sizeof(FxZ63GyroResultWire));
        for (unsigned i = 0; i < 4; ++i) {
            FxZ63GyroResultWire event;
            memcpy(&event, a.data + i * sizeof(event), sizeof(event));
            assert(event.kind == (i == 3 ? 1u : i + 1u));
            assert(event.observed == (i == 3) && event.ticks == begin + i + (i == 3));
            assert(event.data[0] == (i == 3 ? 90u : 10u * step + i + 1u));
        }
        read.max_samples = 0;
        assert(call_gyro(&own, 14u, FX_Z63_GYRO_CLIP_RELEASE, &read, sizeof(read), &a) == FX_OK);
    }
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_PANIC, &own, 13u, 0, 0) == FX_OK);
    assert(call_gyro(&own, 14u, FX_Z63_GYRO_STATUS, 0, 0u, &a) == FX_OK);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_PANIC, &own, 14u, 0, 0) == FX_OK);
    fx_z63_gyro_debug_snapshot(snap);
    assert(!snap[0] && !snap[2] && !snap[3]);

    printf("MS GYRO HOST TESTS PASS\n");
    return 0;
}
'''


class GyroModuleServiceTests(unittest.TestCase):
    def test_r_arch_11_and_pie_gate_hygiene(self) -> None:
        for path in (GYRO_C, GYRO_HOOKS_C, GYRO_OPS_C, GYRO_INTERNAL_H, GYRO_MOTION_H,
                     MS / 'gyro_results.h', MS / 'gyro_ratio.h', MS / 'gyro_ingress.h', MS / 'gyro_capture.h'):
            c_text = path.read_text(encoding='utf-8')
            # Zero raw firmware hex addresses inside gyro*.{c,h} (R-ARCH-11)
            raw_addrs = re.findall(r'0x[0-9a-fA-F]{6,}', c_text)
            self.assertEqual(raw_addrs, [], f'raw hex addresses found in {path.name}: {raw_addrs}')

        s_text = GYRO_GATES_S.read_text(encoding='utf-8')
        self.assertIn('.macro PIE_JUMP target', s_text)
        self.assertIn('PIE_JUMP Z63_GYRO_ROUTE_RESUME', s_text)
        self.assertIn('PIE_JUMP Z63_GYRO_OPEN_CORE_RESUME', s_text)
        # No FP/SIMD registers in IRQ/task gate assembly
        code_lines = [
            ln.split('//')[0].split('/*')[0]
            for ln in s_text.splitlines()
            if not ln.strip().startswith('/*') and not ln.strip().startswith('*')
        ]
        fp_hits = re.findall(r'\b([vqdsbh]\d+|fpcr|fpsr|fmul|fadd|fsub|fmov|fcvt)\b', '\n'.join(code_lines))
        self.assertEqual(fp_hits, [], f'FP/SIMD found in gyro_gates.S: {fp_hits}')

    def test_sdk_enum_alignment(self) -> None:
        port_h = PORT_GYRO_H.read_text(encoding='utf-8')
        if not PLUGIN_SDK_H.exists():
            self.skipTest('plugin SDK header not present')
        plugin_h = PLUGIN_SDK_H.read_text(encoding='utf-8')
        expected_ops = [
            ('FX_Z63_GYRO_STATUS', '0u'),
            ('FX_Z63_GYRO_STATUS_V2', '1u'),
            ('FX_Z63_GYRO_SAMPLE_READ', '2u'),
            ('FX_Z63_GYRO_VIDEO_PATH', '3u'),
            ('FX_Z63_GYRO_CLIP_DONE', '4u'),
            ('FX_Z63_GYRO_PUBLISH', '5u'),
            ('FX_Z63_GYRO_FILE_OPEN', '6u'),
            ('FX_Z63_GYRO_FILE_WRITE', '7u'),
            ('FX_Z63_GYRO_FILE_CLOSE', '8u'),
            ('FX_Z63_GYRO_FILE_REMOVE', '9u'),
            ('FX_Z63_GYRO_FILE_RENAME', '10u'),
            ('FX_Z63_GYRO_CLIP_GET', '11u'),
            ('FX_Z63_GYRO_CLIP_SAMPLES', '12u'),
            ('FX_Z63_GYRO_CLIP_RELEASE', '13u'),
            ('FX_Z63_GYRO_CLIP_META', '14u'),
            ('FX_Z63_GYRO_RATE_CONFIG', '15u'),
            ('FX_Z63_GYRO_CLIP_RAW_SAMPLES', '16u'),
            ('FX_Z63_GYRO_CLIP_TIMING', '17u'),
            ('FX_Z63_GYRO_CLIP_MOTION', '18u'),
            ('FX_Z63_GYRO_CLIP_RESULTS', '19u'),
            ('FX_Z63_GYRO_CLIP_PACKETS', '20u'),
            ('FX_Z63_GYRO_WRITE_PACKETS', '21u'),
        ]
        for name, val in expected_ops:
            self.assertRegex(plugin_h, rf'{name}\s*=\s*{val}')
            self.assertRegex(port_h, rf'{name}\s*=\s*{val}')

    @unittest.skipUnless(os.getenv("FENESTRA_Z63_ORIGINAL"), "requires local C2.01 image")
    def test_c201_gyro_request_predicate_frame(self) -> None:
        """Guard the stack and result-byte assumptions of the H9 scheduling path."""
        data = Path(os.environ["FENESTRA_Z63_ORIGINAL"]).read_bytes()
        # Caller clears the full local result, passes it in x3, reports
        # the original status, then reloads byte zero and checks inhibit.
        expected = {
            0x40f591cc: 0x910003e3, 0x40f591d0: 0xf90003ff,
            0x40f591e4: 0x394003e0, 0x40f591e8: 0xb94007e1,
            0x40f591f0: 0x394003e8, 0x40f591f4: 0x34000308,
            0x40f591f8: 0x39404a68, 0x40f591fc: 0x350002c8,
            # 64-byte frame, saved LR, result pointer and table index.
            0x40f674d0: 0xd10103ff, 0x40f674d4: 0xa9015ffe,
            0x40f674ec: 0xaa0303f3, 0x40f674f4: 0x2a0103f7,
            0x40f67524: 0x71000e9f, 0x40f675f0: 0xb9000674,
            0x40f675f4: 0x39000268,
        }
        for pc, opcode in expected.items():
            with self.subTest(pc=hex(pc)):
                self.assertEqual(struct.unpack_from("<I", data, pc - 0x40160000)[0], opcode)
        for index in (20, 21):
            self.assertEqual(struct.unpack_from("<II", data, 0x44b13740 - 0x40160000 + 8*index), (2, 0))
            self.assertEqual(struct.unpack_from("<II", data, 0x44b139e0 - 0x40160000 + 8*index), (8, 0))

    @unittest.skipUnless(os.getenv("FENESTRA_Z63_ORIGINAL"), "requires local C2.01 image")
    def test_c201_result_calls_and_eis_conditions(self) -> None:
        """Verify ordinary open, the result BLs and unsigned EIS field loads."""
        data = Path(os.environ["FENESTRA_Z63_ORIGINAL"]).read_bytes()
        routes = json.loads((ROOT / "targets/z63-c201-module-services.json").read_text())["routes"]
        header = GYRO_ADDRS_H.read_text(encoding="utf-8")

        def word(address):
            return struct.unpack_from("<I", data, address - 0x40160000)[0]

        probes = {
            "fx_z63_gyro_command_gate": (0x410821a4, 0x41084340),
            "fx_z63_gyro_request_gate": (0x40f59238, 0x41061338),
            "fx_z63_gyro_evaluate_gate": (0x40f591e0, 0x40f674d0),
            "fx_z63_gyro_pair_gate": (0x40f67570, 0x4118731c),
            "fx_z63_gyro_reject_gate": (0x40f591ec, 0x4102eb54),
            "fx_z63_gyro_elapsed_gate": (0x40f675d8, 0x40c7a60c),
            "fx_z63_gyro_standard_gate": (0x40f67560, 0x411870fc),
            "fx_z63_gyro_alternate_gate": (0x40f67550, 0x4118711c),
        }
        for symbol, (pc, callee) in probes.items():
            route, = [r for r in routes if r.get("symbol") == symbol]
            self.assertEqual(int(route["site"], 0), pc)
            self.assertTrue(route["link"])
            self.assertEqual(word(pc), int(route["before"], 0))
            self.assertEqual(word(pc), 0x94000000 | (((callee-pc)//4) & 0x3ffffff))
        packet, = [r for r in routes if r.get("symbol") == "fx_z63_gyro_packet_gate"]
        site = int(packet["site"], 0)
        self.assertFalse(packet["link"])
        self.assertEqual(word(site), int(packet["before"], 0))
        self.assertEqual(word(site), 0x14000042)
        self.assertEqual(site + 4 * (word(site) & 0x3ffffff), 0x40ea20f4)
        self.assertEqual(word(site - 4), 0x94000000 | (((0x40e9ce0c - site + 4)//4) & 0x3ffffff))

        for name, target in (("movie_open", 0x402E3674), ("mix", 0x41053B88),
                             ("eis0", 0x41143B8C), ("eis1", 0x41143B8C)):
            route, = [r for r in routes if r.get("symbol") == f"fx_z63_gyro_{name}_gate"]
            self.assertIs(route["link"], True)
            site = int(route["site"], 0)
            instruction = word(site)
            self.assertEqual(instruction, int(route["before"], 0))
            self.assertEqual(instruction >> 26, 0x25)
            relative = (instruction & 0x1ffffff) - (instruction & 0x2000000)
            self.assertEqual(site + 4 * relative, target)
            prefix = "Z63_GYRO_" + name.upper()
            self.assertRegex(header, rf"{prefix}_SITE\s+GYRO_U64\({site:#x}\)")
            self.assertRegex(header, rf"{prefix}_STOCK\s+GYRO_U32\({instruction:#x}\)")
        self.assertEqual(word(0x41143BD4), 0x3940B788)  # ldrb [x28, #45]
        self.assertEqual(word(0x41143BDC), 0xB9403388)  # ldr  [x28, #48], unsigned 32-bit
        self.assertEqual(word(0x41145EF0), 0x394003AC)  # mode A
        self.assertEqual(word(0x411462FC), 0x39400FA8)  # mode B

    @unittest.skipUnless(os.getenv("FENESTRA_Z63_ORIGINAL"), "requires local C2.01 image")
    def test_c201_rate_selection_and_timebases(self) -> None:
        """Verify the format-specific setting keys, typed RAM slots, and rate ratios."""
        data = Path(os.environ["FENESTRA_Z63_ORIGINAL"]).read_bytes()
        header = GYRO_ADDRS_H.read_text(encoding="utf-8")
        base = 0x40160000
        start, count = struct.unpack_from("<HH", data, 0x440D9F28 + 15 * 48 + 24 - base)
        fields = [("REC_FILE_TYPE_ADDR", 0x0F06)]
        for name, table in (("SIZE", 0x441E6924), ("RATE", 0x441E690C)):
            for key in struct.unpack_from("<6I", data, table - base):
                key &= 0xffff
                label = "REC_SIZE_ADDR" if key == 0x0F3F else f"{name}_{key:04X}"
                fields.append((label, key))
        for name, key in fields:
            self.assertEqual(key >> 8, 15)
            self.assertLess(key & 255, count)
            offset = 0x440BF1F8 + (start + (key & 255)) * 24 - base
            kind, width, addr = struct.unpack_from("<IIQ", data, offset)
            self.assertEqual((kind, width), (9, 4))
            self.assertRegex(header, rf"Z63_GYRO_{name}\s+GYRO_U64\({addr:#x}\)")
        for table in (0x441C2D50, 0x455C1C24):
            for i, rate in enumerate((240, 200, 120, 100, 60, 50, 30, 25, 24)):
                pair = struct.unpack_from("<II", data, table + 8 * i - base)
                self.assertEqual(pair, (rate * 1000, 1000 if i % 2 else 1001))

    def test_aarch64_pie_freestanding_compile(self) -> None:
        cc = str(AARCH64_CLANG) if AARCH64_CLANG.exists() else shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            obj_c = Path(tmp) / 'gyro.o'
            obj_h = Path(tmp) / 'gyro_hooks.o'
            obj_o = Path(tmp) / 'gyro_ops.o'
            obj_s = Path(tmp) / 'gyro_gates.o'
            common = [
                cc, '-target', 'aarch64-none-elf', '-fPIE', '-ffreestanding',
                '-DFX_FREESTANDING', '-O2', '-Wall', '-Wextra', '-Werror',
                f'-I{ROOT / "include"}', f'-I{MS}', f'-I{MS / "port_abi"}',
            ]
            r_c = subprocess.run([*common, '-c', str(GYRO_C), '-o', str(obj_c)], capture_output=True, text=True)
            self.assertEqual(r_c.returncode, 0, f'gyro.c compile failed:\n{r_c.stderr}')
            r_h = subprocess.run([*common, '-c', str(GYRO_HOOKS_C), '-o', str(obj_h)], capture_output=True, text=True)
            self.assertEqual(r_h.returncode, 0, f'gyro_hooks.c compile failed:\n{r_h.stderr}')
            r_o = subprocess.run([*common, '-c', str(GYRO_OPS_C), '-o', str(obj_o)], capture_output=True, text=True)
            self.assertEqual(r_o.returncode, 0, f'gyro_ops.c compile failed:\n{r_o.stderr}')
            r_s = subprocess.run([*common, '-c', str(GYRO_GATES_S), '-o', str(obj_s)], capture_output=True, text=True)
            self.assertEqual(r_s.returncode, 0, f'gyro_gates.S compile failed:\n{r_s.stderr}')
            nm = AARCH64_CLANG.parent / 'llvm-nm.exe'
            if not nm.exists() and shutil.which('llvm-nm'):
                nm = Path(shutil.which('llvm-nm'))
            if nm.exists():
                syms_c = subprocess.run([str(nm), str(obj_c), str(obj_h), str(obj_o)], capture_output=True, text=True)
                self.assertEqual(syms_c.returncode, 0)
                self.assertIn('fx_z63_gyro_service', syms_c.stdout)
                self.assertIn('fx_z63_gyro_tick', syms_c.stdout)
                # Host buffers bypass the firmware allocator. Verify the target
                # object uses the Port wrapper that supplies the pool selector.
                hooks = subprocess.check_output([str(nm), '-u', str(obj_h)], text=True)
                self.assertRegex(hooks, r'\bU\s+fx_port_allocate\b')
                self.assertNotIn('__udivti3', syms_c.stdout)
                syms_s = subprocess.run([str(nm), str(obj_s)], capture_output=True, text=True)
                self.assertEqual(syms_s.returncode, 0)
                for name in ('evr', 'create', 'movie_open', 'mix', 'eis0', 'eis1'):
                    self.assertIn(f'fx_z63_gyro_{name}_gate', syms_s.stdout)

    def test_host_behavior_ring_clips_scale_fps(self) -> None:
        cc = str(AARCH64_CLANG) if AARCH64_CLANG.exists() else shutil.which('clang')
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', '-DFX_Z63_SHUTDOWN_CLEANUP=1',
                '-DFX_Z63_SERVICE_COUNT=1', str(MS / 'recording_state.c'),
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{ROOT / "include"}', f'-I{MS}', f'-I{MS / "port_abi"}',
                str(src), str(GYRO_C), str(GYRO_HOOKS_C), str(GYRO_OPS_C), str(ROOT / 'src/memory.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            for profile in ([], ['small-results'], ['compact']):
                with self.subTest(profile=profile):
                    run = subprocess.run([str(exe), *profile], capture_output=True, text=True)
                    self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
                    self.assertIn('PASS', run.stdout)


if __name__ == '__main__':
    unittest.main()
