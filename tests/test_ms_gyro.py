"""Host unit tests and AArch64 PIE compile checks for camera.motion.gyro v1."""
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
GYRO_C = MS / 'gyro.c'
GYRO_HOOKS_C = MS / 'gyro_hooks.c'
GYRO_OPS_C = MS / 'gyro_ops.c'
GYRO_INTERNAL_H = MS / 'gyro_internal.h'
GYRO_ADDRS_H = MS / 'gyro_addrs.h'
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
#include "core/power_status.h"
#include "port_gyro.h"

/* External symbols exported by gyro.c */
extern const FxZ63ModuleService fx_z63_gyro_service;
extern void fx_z63_gyro_tick(void);
extern void fx_z63_gyro_init(void);
extern void fx_z63_gyro_mark_app_ready(void);
extern void fx_z63_gyro_set_enabled(int on);
extern int fx_z63_gyro_route_set(int on);
extern int fx_z63_gyro_set_video_fps(uint32_t fps_num, uint32_t fps_den);
extern uint64_t fx_z63_gyro_evr_hook(uint64_t evr_obj);
extern void fx_z63_gyro_note_video_open(const char *path, int created);
extern void fx_z63_gyro_debug_snapshot(uint32_t out[16]);

/* Host test mocks */
static uint32_t g_movie_state = 0u;
static uint32_t g_rec_size = 0x1234u;
static uint32_t g_rec_file_type = 2u;
static uint32_t g_route_word = 0x14000010u; /* non-stock b instruction */
static uint64_t g_ticks = 24000000ULL;
static uint8_t g_evr_buf[12];
static uint64_t g_evr_base = 0x50000000ULL;
static int g_open_calls = 0, g_write_calls = 0, g_close_calls = 0;
_Atomic uint32_t fx_port_media_lost;
static int g_remove_calls = 0, g_rename_calls = 0;
static int32_t g_last_closed_fd = -1;
static char g_last_path[128], g_last_from[128], g_last_to[128];
static uint8_t g_last_written[760];
static uint32_t g_last_written_len = 0u;
static int g_master_on = 1;
static int low;
int power_status_refuses(uint32_t kind) { assert(kind == POWER_WRITE_FILE); return low; }

int fx_z63_port_master_on(void) { return g_master_on; }
uint64_t fx_test_ticks(void) { return g_ticks; }
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    if (at == Z63_GYRO_ROUTE_SITE && bytes == 4u)
        return (const volatile uint8_t *)&g_route_word;
    if (at == Z63_GYRO_MOVIE_STATE_ADDR && bytes == 4u)
        return (const volatile uint8_t *)&g_movie_state;
    if (at == Z63_GYRO_REC_SIZE_ADDR && bytes == 4u)
        return (const volatile uint8_t *)&g_rec_size;
    if (at == Z63_GYRO_REC_FILE_TYPE_ADDR && bytes == 4u)
        return (const volatile uint8_t *)&g_rec_file_type;
    if (at == g_evr_base + Z63_GYRO_EVR_SAMPLE_OFFSET && bytes == 12u)
        return g_evr_buf;
    return 0;
}

int32_t fx_test_gyro_open(const char *p, uint32_t f, uint32_t a) {
    (void)f; (void)a;
    ++g_open_calls;
    strncpy(g_last_path, p, sizeof(g_last_path) - 1u);
    return 7;
}
uint32_t fx_test_gyro_write(int32_t fd, const void *d, uint32_t n, uint32_t *done) {
    assert(fd == 7);
    ++g_write_calls;
    memcpy(g_last_written, d, n);
    g_last_written_len = n;
    *done = n;
    return 0u;
}
uint32_t fx_test_gyro_close(int32_t fd) {
    ++g_close_calls;
    g_last_closed_fd = fd;
    return 0u;
}
uint32_t fx_test_gyro_remove(const char *p) {
    ++g_remove_calls;
    strncpy(g_last_path, p, sizeof(g_last_path) - 1u);
    return 0u;
}
uint32_t fx_test_gyro_rename(const char *from, const char *to) {
    ++g_rename_calls;
    strncpy(g_last_from, from, sizeof(g_last_from) - 1u);
    strncpy(g_last_to, to, sizeof(g_last_to) - 1u);
    return 0u;
}

static void put_sample(int16_t gx, int16_t gy, int16_t gz) {
    int16_t v[6] = {gx, gy, gz, 1, 2, 3};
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

int main(void) {
    FxServiceReply a;
    FxPlatformOwner no_cap = {.owner = 1u, .generation = 1u, .capabilities = 0u};
    FxPlatformOwner own = {.owner = 2u, .generation = 1u, .capabilities = FX_SDK_BINDING};

    /* 1. ABI sizes */
    assert(sizeof(FxZ63GyroStatus) == 112u);
    assert(sizeof(FxZ63GyroSampleWire) == 16u);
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

    /* 2. Init + attach capability and single-lease checks */
    fx_z63_gyro_init();
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &no_cap, 10u, 0, 0) == FX_CAPABILITY);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_OK);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 12u, 0, 0) == FX_BUSY);
    assert(call_gyro(&own, 99u, FX_Z63_GYRO_STATUS, 0, 0u, &a) == FX_STALE);

    /* 3. Route fails closed when stock word is present or before APP_READY */
    assert(fx_z63_gyro_route_set(1) == -1);
    fx_z63_gyro_mark_app_ready();
    g_route_word = Z63_GYRO_ROUTE_STOCK;
    fx_z63_gyro_set_enabled(1);
    assert(fx_z63_gyro_route_set(1) == -1);
    g_route_word = 0x14000010u;
    assert(fx_z63_gyro_route_set(1) == 0);

    /* 4. Frame-rate config validation & uncalibrated baseline check */
    FxZ63GyroRateConfig bad_cfg = {24000u, 0u, 0u, 0u, 0u, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &bad_cfg, sizeof(bad_cfg), &a) == FX_ARGUMENT);
    FxZ63GyroRateConfig cfg_q;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, 0, 0u, &a) == FX_OK);
    assert(a.bytes == sizeof(cfg_q));
    memcpy(&cfg_q, a.data, sizeof(cfg_q));
    assert(cfg_q.base_gscale_ppb == 1000000u && cfg_q.fps_num == 0u && cfg_q.calibrated == 0u);

    /* 5. Record clip 1 with unknown fps -> base gscale kept honestly */
    g_movie_state = 1u;
    fx_z63_gyro_tick();
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0001.MOV", 1);
    g_movie_state = 2u;
    fx_z63_gyro_tick();
    g_ticks = 24000000ULL;
    put_sample(10, -20, 30);
    g_ticks = 24024000ULL; /* +1 ms -> 1000 Hz */
    put_sample(11, -21, 31);
    g_ticks = 24048000ULL;
    put_sample(12, -22, 32);
    g_movie_state = 0u;
    fx_z63_gyro_tick();

    /* Record clip 2 with 24000/1001 fps and 60000/1001 reference */
    FxZ63GyroRateConfig rate24 = {24000u, 1001u, 1000000u, 60000u, 1001u, 1u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &rate24, sizeof(rate24), &a) == FX_OK);
    g_movie_state = 1u;
    fx_z63_gyro_note_video_open("A:\\DCIM\\100NV\\DSC_0002.MOV", 1);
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
    assert(c1.reserved == 0u);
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
    assert(m1.version == FX_Z63_GYRO_META_VERSION);
    assert(m1.tscale_fs == 41666667ULL);
    assert(m1.duration_ticks == 48000ULL);
    assert(m1.sample_rate_hz == 1000u);
    assert(m1.rec_size == 0x1234u && m1.rec_file_type == 2u);
    assert(m1.gscale_ppb == 1000000u);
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

    /* 7. CLIP_GET + CLIP_META for clip 2 (24000/1001 vs 60000/1001 -> 400000 ppb) */
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
    assert(a.value[0] == 1u);
    FxZ63GyroClip c2;
    memcpy(&c2, a.data, sizeof(c2));
    assert(c2.samples == 3u && strcmp(c2.path, "A:\\DCIM\\100NV\\DSC_0002.MOV") == 0);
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
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr2, sizeof(mr2), &a) == FX_OK);

    /* 8. Scale check: 120/1 vs 60/1 -> 2000000 ppb */
    FxZ63GyroRateConfig rate120 = {120u, 1u, 1000000u, 60u, 1u, 1u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_RATE_CONFIG, &rate120, sizeof(rate120), &a) == FX_OK);
    g_movie_state = 2u;
    g_ticks = 60000000ULL;
    put_sample(1, 2, 3);
    g_ticks = 60024000ULL;
    put_sample(4, 5, 6);
    g_movie_state = 0u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_GET, 0, 0u, &a) == FX_OK);
    assert(a.value[0] == 1u && a.value[2] == 2000000u);
    FxZ63GyroClip c3;
    memcpy(&c3, a.data, sizeof(c3));
    FxZ63GyroClipRequest mr3 = {c3.id, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_RELEASE, &mr3, sizeof(mr3), &a) == FX_OK);

    /* 9. Ring saturation & drop counter (host cap = 4096, usable = 4095) */
    g_movie_state = 2u;
    for (uint32_t i = 0u; i < 4100u; ++i) {
        g_ticks = 70000000ULL + i * 24000ULL;
        put_sample((int16_t)i, 0, 0);
    }
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_STATUS_V2, 0, 0u, &a) == FX_OK);
    FxZ63GyroStatus st2;
    memcpy(&st2, a.data, sizeof(st2));
    assert(st2.ring_count == 4095u && st2.ring_dropped == 5u);

    /* Drain via legacy SAMPLE_READ (op 2) */
    FxZ63GyroReadRequest rr = {48u, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_SAMPLE_READ, &rr, sizeof(rr), &a) == FX_OK);
    assert(a.value[0] == 48u && a.bytes == 48u * sizeof(FxZ63GyroSampleWire));
    g_movie_state = 0u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_CLIP_DONE, 0, 0u, &a) == FX_OK);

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

    /* 11. File primitives (6..10) + path traversal rejection + HANDLE_ANY close */
    FxZ63GyroFileOpen fo;
    memset(&fo, 0, sizeof(fo));
    strcpy(fo.path, "A:\\DCIM\\..\\BAD.tmp");
    fo.flags = 0x302u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_ARGUMENT);
    strcpy(fo.path, "A:\\DCIM\\100NV\\DSC_0001.tmp");
    fo.flags = 0x101u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_ARGUMENT);
    fo.flags = 0x302u;
    low = 1;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_INTERRUPTED);
    assert(!g_open_calls);
    low = 0;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_OK);
    low = 1;
    assert(a.value[0] == 7u && g_open_calls == 1);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_BUSY);

    FxZ63GyroFileWrite fw;
    memset(&fw, 0, sizeof(fw));
    fw.handle = 7u; fw.bytes = 12u;
    memcpy(fw.data, "GYROFLOW IMU", 12u);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_WRITE, &fw, sizeof(fw), &a) == FX_OK);
    assert(a.value[0] == 0u && g_write_calls == 1 && g_last_written_len == 12u);

    FxZ63GyroFileHandle fh = {FX_Z63_GYRO_HANDLE_ANY, 0u};
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_CLOSE, &fh, sizeof(fh), &a) == FX_OK);
    assert(a.value[0] == 0u && g_close_calls == 1 && g_last_closed_fd == 7);

    FxZ63GyroFilePath fp;
    memset(&fp, 0, sizeof(fp));
    strcpy(fp.path, "A:\\DCIM\\100NV\\DSC_0001.gcsv");
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_REMOVE, &fp, sizeof(fp), &a) == FX_OK);
    assert(g_remove_calls == 1);

    FxZ63GyroFileRename fr;
    memset(&fr, 0, sizeof(fr));
    strcpy(fr.from, "A:\\DCIM\\100NV\\DSC_0001.tmp");
    strcpy(fr.to, "A:\\DCIM\\100NV\\DSC_0001.gcsv");
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_RENAME, &fr, sizeof(fr), &a) == FX_OK);
    assert(g_rename_calls == 1 && strcmp(g_last_to, "A:\\DCIM\\100NV\\DSC_0001.gcsv") == 0);

    /* 12. Open fd is auto-closed and hook disarmed on DETACH/PANIC */
    low = 0;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_OK);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_PANIC, &own, 11u, 0, 0) == FX_OK);
    assert(g_close_calls == 2 && g_last_closed_fd == 7);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_ATTACH, &own, 11u, 0, 0) == FX_OK);
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_OPEN, &fo, sizeof(fo), &a) == FX_OK);
    fx_port_media_lost = 1u;
    assert(call_gyro(&own, 11u, FX_Z63_GYRO_FILE_WRITE, &fw, sizeof(fw), &a) == FX_INTERRUPTED);
    assert(fx_z63_gyro_service.shared(FX_RESOURCE_PANIC, &own, 11u, 0, 0) == FX_OK);
    assert(g_close_calls == 2 && g_write_calls == 1);
    uint32_t snap[16];
    fx_z63_gyro_debug_snapshot(snap);
    assert(snap[0] == 0u && snap[2] == 0u && snap[3] == 0u);

    printf("MS GYRO HOST TESTS PASS\n");
    return 0;
}
'''


class GyroModuleServiceTests(unittest.TestCase):
    def test_r_arch_11_and_pie_gate_hygiene(self) -> None:
        for path in (GYRO_C, GYRO_HOOKS_C, GYRO_OPS_C, GYRO_INTERNAL_H):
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
        ]
        for name, val in expected_ops:
            self.assertRegex(plugin_h, rf'{name}\s*=\s*{val}')
            self.assertRegex(port_h, rf'{name}\s*=\s*{val}')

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
            if nm.exists():
                syms_c = subprocess.run([str(nm), str(obj_c), str(obj_h), str(obj_o)], capture_output=True, text=True)
                self.assertEqual(syms_c.returncode, 0)
                self.assertIn('fx_z63_gyro_service', syms_c.stdout)
                self.assertIn('fx_z63_gyro_tick', syms_c.stdout)
                self.assertNotIn('__udivti3', syms_c.stdout)
                syms_s = subprocess.run([str(nm), str(obj_s)], capture_output=True, text=True)
                self.assertEqual(syms_s.returncode, 0)
                self.assertIn('fx_z63_gyro_evr_gate', syms_s.stdout)
                self.assertIn('fx_z63_gyro_create_gate', syms_s.stdout)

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
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                f'-I{ROOT / "include"}', f'-I{MS}', f'-I{MS / "port_abi"}',
                str(src), str(GYRO_C), str(GYRO_HOOKS_C), str(GYRO_OPS_C), str(ROOT / 'src/memory.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS', run.stdout)


if __name__ == '__main__':
    unittest.main()
