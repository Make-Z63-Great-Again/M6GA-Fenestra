"""Host and AArch64 PIE verification for camera.photo.enhance v2,
camera.photo.tools v2 (incl. NEF writer), and camera.af.subject_overlay v1."""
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
PLUGINS_ROOT = Path(os.environ.get('M6GA_PLUGINS_DIR', str(Path(__file__).resolve().parents[2] / 'M6GA-Plugins' / 'plugins')))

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
#include <stdlib.h>
#include <string.h>

#include "services.h"
#include "platform/common/port_state.h"
#include "z63_ext_abi.h"
#include "recording_state.h"
#include "photo_enhance_addrs.h"
#include "port_photo_enhance.h"
#include "photo_tools_addrs.h"
#include "port_photo_tools.h"
#include "photo_tools_internal.h"
#include "photo_sdr_frame.h"
#include "af_overlay_addrs.h"
#include "native_menus/ai_native_pages.h"
#include "native_menus/native_page_override.h"
#include "core/display_scene.h"
#include "ms_addrs.h"
#include "port_af_overlay.h"

extern const FxZ63ModuleService fx_z63_photo_enhance_service;
extern const FxZ63ModuleService fx_z63_photo_tools_service;
extern const FxZ63ModuleService fx_z63_af_overlay_service;

/* --- Shared mocks --- */
static int g_master_on = 1;
int fx_z63_port_master_on(void) { return g_master_on; }
static uint64_t af_ticks = 24000000u;
uint64_t fx_test_ticks(void) { return af_ticks; }
static const volatile uint8_t *af_view(uint64_t at, uint64_t bytes);

static uint32_t g_mock_set_word = Z63_PT_MENU_SET_WORD;
static uint32_t g_mock_nam_word = Z63_PT_SDR_NAMING_RANGE_WORD;
static uint8_t g_mock_cave[Z63_PT_R3D_CAVE_BYTES];

const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes) {
    if (bytes == 1u && at >= 0x844000000ull && at < 0x84c000000ull)
        return (const volatile uint8_t *)&g_mock_set_word;
    if (at == Z63_PT_STOCK_SETTING_SET && bytes == 4u)
        return (const volatile uint8_t *)&g_mock_set_word;
    if (at == Z63_PT_SDR_NAMING_RANGE_SITE && bytes == 4u)
        return (const volatile uint8_t *)&g_mock_nam_word;
    if (at == Z63_PT_R3D_CAVE_BASE && bytes == Z63_PT_R3D_CAVE_BYTES)
        return (const volatile uint8_t *)g_mock_cave;
    return af_view(at, bytes);
}

/* --- photo_enhance mocks --- */
static int g_pe_preimage = 1;
static uint32_t g_pe_smooth, g_pe_lenr, g_pe_release, g_pe_set_calls;
static uint8_t g_pe_cfg[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES + 1u];
static uint32_t g_pe_cfg_len, g_pe_pub_key, g_pe_pub_val, g_pe_pub_calls;
static int g_ready = 1, g_gate = 1, short_write, corrupt_read, bad_close, bad_open, opens;
static FxPortState port;
static struct FxZ63FeatureState { int unused; } fs;
FxPortState *fx_port_state(void) { port.feature_state = &fs; return &port; }
int fx_z63_app_ready(void) { return g_ready; }
uint32_t fx_z63_gate_lookup_code(struct FxZ63FeatureState *state, const char *id) {
    (void)state; (void)id; return 0u;
}
int fx_card_port_boot_aborted(void) { return 0; }
int fx_z63_gate_get_feature(struct FxZ63FeatureState *state, uint32_t id) {
    assert(state == &fs && (id == Z63_FEATURE_PHOTO_ENHANCE || id == Z63_FEATURE_PHOTO_TOOLS ||
                            id == Z63_FEATURE_AF_SUBJECT_OVERLAY));
    return g_gate;
}

int fx_test_z63_photo_enhance_preimage_ok(void) { return g_pe_preimage; }
uint32_t fx_test_z63_photo_enhance_read(uint32_t key) {
    if (key == Z63_PE_KEY_EXPOSURE_SMOOTHING) return g_pe_smooth;
    if (key == Z63_PE_KEY_LONG_EXPOSURE_NR) return g_pe_lenr;
    return g_pe_release;
}
FxResult fx_test_z63_photo_enhance_write(uint32_t key, uint32_t value) {
    if (key == Z63_PE_KEY_EXPOSURE_SMOOTHING) g_pe_smooth = value;
    else if (key == Z63_PE_KEY_LONG_EXPOSURE_NR) g_pe_lenr = value;
    else g_pe_release = value;
    ++g_pe_set_calls;
    return FX_OK;
}
void z63_svc_gate_publish_setting(uint32_t key, uint32_t value) {
    g_pe_pub_key = key;
    g_pe_pub_val = value;
    ++g_pe_pub_calls;
}
int32_t test_card_open(const char *path, uint32_t flags, uint32_t attr) {
    assert(g_ready && g_gate && g_master_on && !attr);
    assert(!strcmp(path, "B:\\FENESTRA\\PHOTOENH.CFG"));
    ++opens;
    assert(!flags || flags == 0x301u);
    if (bad_open) return -1;
    return flags || g_pe_cfg_len ? 4 : (int32_t)0x80000010u;
}
uint32_t test_card_read(int32_t fd, void *out, uint32_t cap, uint32_t *done) {
    assert(fd == 4);
    uint32_t n = g_pe_cfg_len < cap ? g_pe_cfg_len : cap;
    memcpy(out, g_pe_cfg, n);
    if (corrupt_read) ((uint8_t *)out)[1] ^= 1u;
    *done = n;
    return 0;
}
uint32_t test_card_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *ctx) {
    assert(fd == 4 && bytes == FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES && !ctx);
    memcpy(g_pe_cfg, data, bytes);
    *done = g_pe_cfg_len = bytes - (uint32_t)short_write;
    return 0;
}
uint32_t test_card_close(int32_t fd) { assert(fd == 4); return (uint32_t)bad_close; }

/* --- photo_tools mocks --- */
static uint32_t g_pt_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
static uint32_t g_pt_tone = 0u;
static int tone_writes, refuse_tone;
static uint32_t g_pt_drive = 0u;
static uint32_t g_pt_release = 0u;
static int g_pt_menu_ok = 1;
static int g_pt_sdr_wired = 1;
static uint32_t g_effective_area, g_quality = 3u;
static uint8_t g_pt_alloc_buf[4096];

uint32_t fx_test_z63_pt_setting_get(uint32_t key) {
    if (key == Z63_PT_KEY_IMAGE_AREA) return g_pt_area;
    if (key == 0x201au) return g_effective_area;
    if (key == 0x06000502u) return g_quality;
    if (key == Z63_PT_KEY_TONE_MODE) return g_pt_tone;
    if (key == Z63_PT_KEY_DRIVE) return g_pt_drive;
    if (key == Z63_PT_KEY_RELEASE) return g_pt_release;
    return 0u;
}
uint32_t fx_test_z63_pt_setting_set(uint32_t key, uint32_t value) {
    if (key == Z63_PT_KEY_IMAGE_AREA) g_pt_area = value;
    else if (key == Z63_PT_KEY_TONE_MODE) {
        ++tone_writes;
        if (refuse_tone == 2 && !value) g_pt_tone = value; /* partial setter failure */
        if (refuse_tone) return 0u;
        g_pt_tone = value;
    }
    else if (key == Z63_PT_KEY_DRIVE) g_pt_drive = value;
    else if (key == Z63_PT_KEY_RELEASE) g_pt_release = value;
    return 1u;
}
int fx_test_z63_pt_menu_preimage_ok(void) { return g_pt_menu_ok; }
int fx_test_z63_pt_sdr_wired(void) { return g_pt_sdr_wired; }
void *fx_test_z63_pt_alloc(uint32_t bytes, uint32_t align) {
    (void)align;
    return bytes <= sizeof(g_pt_alloc_buf) ? g_pt_alloc_buf : 0;
}
void fx_test_z63_pt_release(void *ptr) { (void)ptr; }

/* Mock NEF writer original stubs + route_site gate target */
static uint32_t g_nef_orig_calls;
void fx_z63_photo_nef45_original(uint64_t a0, uint64_t a1, uint64_t a2) { (void)a0; (void)a1; (void)a2; ++g_nef_orig_calls; }
void fx_z63_photo_nef0b_original(uint64_t a0, uint64_t a1, uint64_t a2) { (void)a0; (void)a1; (void)a2; ++g_nef_orig_calls; }
void fx_z63_photo_nefxmp_original(uint64_t a0, uint64_t a1, uint64_t a2) { (void)a0; (void)a1; (void)a2; ++g_nef_orig_calls; }
void fx_z63_photo_exposure_gate(void) {}

/* Optional dynamic override controls for fx_z63_route_site_ok testing */
static int g_use_mock_route_cb;
static int g_mock_route_cb_ret = 1;
static int g_mock_route_cb_calls;
int fx_z63_route_site_ok(const volatile uint32_t *site, uint32_t stock, uintptr_t gate) {
    (void)gate;
    if (g_use_mock_route_cb) {
        ++g_mock_route_cb_calls;
        return g_mock_route_cb_ret;
    }
    return *site == stock;
}

/* --- af_overlay mocks --- */
extern FxResult fx_z63_af_overlay_display(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                         const FxServiceRequest *, FxServiceReply *);
extern void fx_z63_af_overlay_tick(void);
static uint64_t af_hidden;
static int disable_in_submit;
int ds_cam_live(DsArea *p) { *p = (DsArea){0, 0, 1024, 682}; return 1; }
void fx_z63_display_scene_off(const uint64_t *cookie) { af_hidden = *cookie; }
FxResult fx_z63_display_scene_resource(uint32_t op, FxPlatformOwner *o, uint64_t t, uint64_t *c,
                                        const FxServiceRequest *q, FxServiceReply *a) {
    assert(op == FX_RESOURCE_CALL && o && t == *c && q && a);
    if (q->arg[2] == FX_SCENE_VIEW) {
        FxSceneView v = {.flags = FX_SCENE_VIEW_LIVE, .w = 1024, .h = 682};
        memcpy(a->data, &v, sizeof v); a->bytes = sizeof v;
        return FX_OK;
    }
    if (disable_in_submit) {
        fx_z63_af_overlay_set_enabled(0);
        af_hidden = 0;  /* Display submitted after the disable. */
    }
    return FX_OK;
}
static int af_scene(FxPlatformOwner *owner, uint64_t token, int submit) {
    FxServiceRequest q = {0}; FxServiceReply a = {0};
    if (submit) {
        q.arg[2] = FX_SCENE_VIEW;
        assert(fx_z63_af_overlay_display(FX_RESOURCE_CALL, owner, token, &token, &q, &a) == FX_OK);
    }
    q.arg[2] = submit ? FX_SCENE_SUBMIT : FX_SCENE_HIDE;
    return fx_z63_af_overlay_display(FX_RESOURCE_CALL, owner, token, &token, &q, &a) == FX_OK;
}
static uint32_t af_drive, af_release, af_route = 0x14000000u, af_get = Z63_AF_OVL_SETTING_WORD;
static uint8_t af_movie, af_enabled = 1u, missing_mode;
static uint16_t digital[12], adc[18];
static uint64_t levels[8];
static const volatile uint8_t *af_view(uint64_t at, uint64_t bytes) {
    static const uint32_t digital_step = Z63_AF_TEMP_DIGITAL_WORD, adc_step = Z63_AF_TEMP_ADC_WORD;
    static const uint32_t level_get = Z63_AF_TEMP_LEVEL_WORD;
    if (bytes == 4u) {
        if (at == Z63_AF_OVL_STOCK_SETTING_GET) return (const uint8_t *)&af_get;
        if (at == Z63_REC_START_SITE || at == Z63_REC_STOP_SITE ||
            at == Z63_REC_RESOLVE_SITE || at == Z63_REC_DRAIN_SITE ||
            at == Z63_REC_CANCEL_SITE || at == Z63_REC_ERROR_SITE ||
            at == Z63_REC_H26X_WAIT_SITE || at == Z63_REC_PRORES_WAIT_SITE)
            return (const uint8_t *)&af_route;
        if (at == Z63_AF_TEMP_DIGITAL_STEP) return (const uint8_t *)&digital_step;
        if (at == Z63_AF_TEMP_ADC_STEP) return (const uint8_t *)&adc_step;
        if (at == Z63_AF_TEMP_LEVEL_GET) return (const uint8_t *)&level_get;
    }
    if (at == Z63_GRID_MODE_ADDR && bytes == 1) return missing_mode ? 0 : &af_movie;
    if (at == Z63_AF_TEMP_ENABLED && bytes == 1) return &af_enabled;
    if (at == Z63_AF_TEMP_DIGITAL && bytes == sizeof digital) return (const uint8_t *)digital;
    if (at == Z63_AF_TEMP_ADC && bytes == sizeof adc) return (const uint8_t *)adc;
    if (at == Z63_AF_TEMP_LEVELS && bytes == sizeof levels) return (const uint8_t *)levels;
    return 0;
}
static uint32_t g_af_stock_calls, g_af_stock_mode;
static FxNativePage g_af_page;
static FxNativeDescriptor g_af_desc;
static FxNativeRow g_af_rows[Z63_AF_OVL_STOCK_ROWS];
static uintptr_t g_af_events[Z63_AF_OVL_STOCK_ROWS];
static FxNativeEvent g_af_template[FX_NATIVE_EVENTS];
static uint8_t g_af_header[272];
static uintptr_t g_af_callbacks[5] = {1u, 1u, 1u, 1u, 1u};

uint32_t fx_test_z63_af_overlay_stock_context(uint32_t mode, void *out) {
    ++g_af_stock_calls;
    g_af_stock_mode = mode;
    if (out) *(uint8_t *)out = 0x5au;
    return 77u;
}
static uint32_t af_focus = 2, af_area = 2, af_reads;
#include "core/power_status.h"
static int exhausted;
int power_status_refuses(uint32_t kind) { assert(kind == POWER_WRITE_SETTINGS); return exhausted; }
uint32_t test_card_dir_open(const char *p, int32_t *fd) { (void)p; (void)fd; assert(0); return 1; }
uint32_t test_card_dir_close(int32_t fd) { (void)fd; assert(0); return 1; }
uint32_t fx_test_z63_af_overlay_stock_setting_get(uint32_t key) {
    ++af_reads;
    if (key == Z63_PHOTO_KEY_DRIVE) return af_drive;
    if (key == Z63_PHOTO_KEY_RELEASE) return af_release;
    if (key == UINT32_C(0x0600056c)) return af_focus;
    if (key == UINT32_C(0x0600056d)) return af_area;
    assert(key == UINT32_C(0x0600058d));
    return 5u;
}
FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    return group == 2u && (id & 0xffffu) == 0x92u ? &g_af_page : 0;
}

/* --- Helper --- */
static FxResult svc_call(const FxZ63ModuleService *svc, FxPlatformOwner *own,
                         uint32_t op, const void *data, uint32_t bytes, FxServiceReply *rep) {
    FxServiceRequest q;
    memset(&q, 0, sizeof(q));
    memset(rep, 0, sizeof(*rep));
    q.bytes = bytes;
    if (data && bytes) memcpy(q.data, data, bytes);
    return svc->call(own, op, &q, rep);
}

static void test_photo_enhance(void) {
    FxPlatformOwner own = {.owner = 1u, .generation = 1u};
    FxServiceReply rep;
    FxZ63PhotoEnhanceStatus st;
    g_master_on = 1;
    g_pe_preimage = 1;
    g_pe_smooth = g_pe_lenr = g_pe_release = g_pe_set_calls = 0u;

    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_STATUS, 0, 0u, &rep) == FX_OK);
    assert(rep.bytes == sizeof(st));
    memcpy(&st, rep.data, sizeof(st));
    assert(st.flags == (FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED |
                        FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE |
                        FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY |
                        FX_Z63_PHOTO_ENHANCE_FLAG_READY));

    FxZ63PhotoEnhanceRequest wr = {1u, 0u};
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING, &wr, sizeof(wr), &rep) == FX_OK);
    assert(g_pe_smooth == 1u && g_pe_set_calls == 1u);
    wr.level = 2u;
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING, &wr, sizeof(wr), &rep) == FX_ARGUMENT);
    fx_z63_recording_begin();
    wr.level = 0u;
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING, &wr, sizeof(wr), &rep) == FX_BUSY);
    fx_z63_recording_stopped();

    FxZ63PhotoEnhanceReport rpt = {1u, 2u, 1u, 43u, 352u, 0u};
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(fx_z63_photo_exposure_filter(Z63_PE_KEY_SHUTTER_SPEED, 120u) == 120u);
    assert(g_pe_pub_calls == 1u && g_pe_pub_key == Z63_PE_KEY_SHUTTER_SPEED && g_pe_pub_val == 120u);
    assert(fx_z63_photo_exposure_filter(Z63_PE_KEY_SHUTTER_SPEED, 140u) == 121u);
    assert(fx_z63_photo_exposure_filter(Z63_PE_KEY_SHUTTER_SPEED, 140u) == 122u);
    assert(fx_z63_photo_lenr_should_run(0u, 351u) == 0u);
    assert(fx_z63_photo_lenr_should_run(0u, 352u) == 1u);

    uint8_t cfg[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES];
    for (uint32_t i = 0u; i < sizeof(cfg); ++i) cfg[i] = (uint8_t)(i + 1u);
    const FxZ63ModuleService *pe = &fx_z63_photo_enhance_service;
    g_ready = 0;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!(st.flags & (FX_Z63_PHOTO_ENHANCE_FLAG_READY | FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED)));
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_READ, 0, 0u, &rep) != FX_OK);
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) != FX_OK);
    g_ready = 1; g_gate = 0;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) != FX_OK);
    g_gate = 1;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, 15u, &rep) == FX_ARGUMENT);
    exhausted = 1;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) == FX_INTERRUPTED);
    exhausted = 0;
    assert(!opens);
    bad_open = 1;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_READ, 0, 0u, &rep) == FX_IO);
    bad_open = 0;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_READ, 0, 0u, &rep) == FX_EMPTY);
    short_write = 1;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) == FX_IO);
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_READ, 0, 0u, &rep) == FX_EMPTY);
    short_write = 0; g_pe_cfg_len = sizeof(g_pe_cfg);
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_READ, 0, 0u, &rep) == FX_EMPTY);
    bad_close = 1;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) == FX_IO);
    bad_close = 0; corrupt_read = 1;
    assert(svc_call(pe, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) == FX_INTEGRITY);
    corrupt_read = 0;
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE, cfg, sizeof(cfg), &rep) == FX_OK);
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_CONFIG_READ, 0, 0u, &rep) == FX_OK);
    assert(rep.bytes == sizeof(cfg) && memcmp(rep.data, cfg, sizeof(cfg)) == 0);

    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_CLEAR, 0, 0u, &rep) == FX_OK);
    assert(g_pe_smooth == 0u); /* restored camera's original value */
    assert(fx_z63_photo_exposure_filter(Z63_PE_KEY_SHUTTER_SPEED, 140u) == 140u);
    assert(fx_z63_photo_lenr_should_run(0u, 400u) == 0u);

    /* User change after our write must NOT be overwritten on clear/stop. */
    wr.level = 1u;
    assert(svc_call(&fx_z63_photo_enhance_service, &own, FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING, &wr, sizeof(wr), &rep) == FX_OK);
    g_pe_smooth = 2u;
    fx_z63_photo_enhance_service.stop();
    assert(g_pe_smooth == 2u);
    puts("PASS photo_enhance");
}

static int rb_ok, rb_queue_calls;
static uint64_t rb_desc_ptr;
static uint8_t observed[40];
int fx_test_z63_pt_routeb_preimage_ok(void) { return rb_ok; }
static uint64_t observe_desc(uint64_t ptr) {
    memcpy(&rb_desc_ptr, (const void *)(uintptr_t)ptr, 8u);
    memcpy(observed, (const void *)(uintptr_t)rb_desc_ptr, sizeof(observed));
    ++rb_queue_calls;
    return 1u;
}
uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t ch, uint64_t req) {
    assert(ch == 1u);
    return observe_desc(req + 8u);
}
uint64_t fx_z63_photo_routeb_stock_heif(uint64_t req, uint64_t cb) {
    assert(cb == 2u);
    return observe_desc(req);
}
uint32_t fx_z63_photo_routeb_stock_lv(uint64_t session, uint64_t out) {
    (void)session; (void)out; return 1u;
}
uint64_t fx_z63_photo_routeb_stock_af(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; return 7u;
}
static void test_photo_queues(void) {
    FxPlatformOwner own = {.owner = 2u, .generation = 2u};
    const FxZ63ModuleService *pt = &fx_z63_photo_tools_service;
    FxServiceReply rep;
    FxZ63PhotoToolsRouteB cfg = {3u,0u,752u,6048u,2528u,239u,100u,0u,752u,6048u,2528u};
    FxZ63PhotoToolsReport r = {FX_Z63_PT_R_ROUTEB_ACTIVE|FX_Z63_PT_R_WIDE_DIRTY,0u,3u,0u,0u,0u};
    uint64_t primary[12] = {0}, job[228] = {1u}, file[10] = {0};
    uint32_t ctx[2400] = {0};
    uint64_t d = (uintptr_t)&primary[6], k = (uintptr_t)job;
    uint64_t req[] = {d,d,(uintptr_t)file+0x38u};
    job[0x600/8] = (uintptr_t)primary; job[0x620/8] = (uintptr_t)file;
    job[0x710/8] = (uintptr_t)ctx;
    /* This flag is a byte. A neighboring field must not disqualify the shot. */
    ((uint8_t *)ctx)[0x72] = 1u;
    struct Picture { uint32_t type, format; uint16_t ys, cs, w, h, iw, ih, x, y; uint64_t luma, chroma; };
    struct Picture src = {1,0,6048,6048,6048,4032,6048,4032,0,0,0x848000000ull,0x844000000ull};
    _Static_assert(sizeof(src) == sizeof(observed), "stock descriptor");
    memcpy(&primary[6], &src, sizeof(src));
    g_pt_area = 0u; rb_ok = 1; ctx[0x294/4] = 3u;
    FxZ63PhotoToolsStatus status;
    g_effective_area = 1u; /* auto-DX despite the FX preference */
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_STATUS,0,0,&rep)==FX_OK);
    memcpy(&status,rep.data,sizeof(status));
    assert(!(status.flags & (FX_Z63_PT_F_ROUTEB_PREIMAGE|FX_Z63_PT_F_RAW_WIRED)));
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_CAPABILITY);
    g_effective_area = 0u;
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_STATUS,0,0,&rep)==FX_OK);
    memcpy(&status,rep.data,sizeof(status));
    assert((status.flags & FX_Z63_PT_F_ROUTEB_PREIMAGE) && (status.flags & FX_Z63_PT_F_RAW_WIRED));
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_OK);
#define JPEG() fx_z63_photo_tools_routeb_jpeg(1u,(uintptr_t)req,k,job[0x600/8],job[0x620/8])
    assert(JPEG()==1u && rb_desc_ptr == d); /* staging alone cannot affect a shot */
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_REPORT,&r,sizeof(r),&rep)==FX_OK);
    for (int fmt = 0; fmt < 2; ++fmt) {
        ctx[0x2fc/4] = (uint32_t)fmt;
        src.format = fmt ? 3u : 0u;
        src.ys = src.cs = fmt ? 9088u : 6048u;
        memcpy(&primary[6], &src, sizeof(src));
        struct Picture expect = src;
        expect.h = expect.ih = (uint16_t)cfg.roi_h;
        expect.luma += cfg.roi_y * src.ys;
        expect.chroma += cfg.roi_y * src.cs;
        for (int i = 0; i < 2; ++i) {
            int before = rb_queue_calls;
            assert((fmt ? fx_z63_photo_tools_routeb_heif((uintptr_t)req,2u,k) : JPEG()) == 1u);
            assert(rb_queue_calls == before + 1 && rb_desc_ptr != d);
            assert(!memcmp(observed, &expect, sizeof(expect)));
            assert(req[0]==d && req[1]==d && !memcmp(&primary[6], &src, sizeof(src)));
        }
        if (!fmt) {
            cfg = (FxZ63PhotoToolsRouteB){6u,0u,900u,6048u,2232u,65u,24u,0u,900u,6048u,2232u};
            assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_OK);
            assert(JPEG()==1u && rb_desc_ptr == d);
            r.selected_custom = cfg.selector;
            assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_REPORT,&r,sizeof(r),&rep)==FX_OK);
        }
    }
    ctx[0x2fc/4] = 0u; src.format=0; src.cs=src.ys=6048;
    memcpy(&primary[6], &src, sizeof(src));
    g_pt_area=1u; assert(JPEG()==1u && rb_desc_ptr==d); g_pt_area=0u;
    g_gate=0; assert(JPEG()==1u && rb_desc_ptr==d); g_gate=1;
    g_pt_drive=1u; g_pt_release=3u; assert(JPEG()==1u && rb_desc_ptr==d);
    g_pt_drive=UINT32_MAX; assert(JPEG()==1u && rb_desc_ptr==d);
    g_pt_drive=1u; g_pt_release=0u;
    af_movie=1; assert(JPEG()==1u && rb_desc_ptr==d); af_movie=0;
    missing_mode=1; assert(JPEG()==1u && rb_desc_ptr==d); missing_mode=0;
    fx_z63_recording_begin(); assert(JPEG()==1u && rb_desc_ptr==d); fx_z63_recording_stopped();
    assert(JPEG()==1u && rb_desc_ptr!=d);
    g_quality = ctx[0x294/4] = 0u; /* RAW + compressed */
    assert(JPEG()==1u && rb_desc_ptr==d);
    r.flags |= FX_Z63_PT_R_RAW_UNCROPPED;
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_REPORT,&r,sizeof(r),&rep)==FX_OK);
    assert(JPEG()==1u && rb_desc_ptr!=d && !memcmp(&primary[6],&src,sizeof(src)));
    ctx[0x26c/4]=1u; assert(JPEG()==1u && rb_desc_ptr==d); ctx[0x26c/4]=0u;
    g_effective_area=1u; assert(JPEG()==1u && rb_desc_ptr==d);
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_REPORT,&r,sizeof(r),&rep)==FX_CAPABILITY);
    g_effective_area=0u;
    g_quality=ctx[0x294/4]=1u; assert(JPEG()==1u && rb_desc_ptr==d);
    g_quality=ctx[0x294/4]=3u;
    assert(JPEG()==1u && rb_desc_ptr!=d);
    uint8_t session[0x398]={0}; uint16_t lv[12]={0};
    session[0x380]=session[0x388]=1; lv[8]=1600u; lv[9]=1066u; lv[10]=0u; lv[11]=0u;
    assert(fx_z63_photo_tools_routeb_lv_route((uintptr_t)session,(uintptr_t)lv)==1u);
    assert(lv[8]==1600u && lv[9]==590u && lv[10]==0u && lv[11]==238u);
    int32_t box[4]={256,900*256,6048*256,3200*256};
    assert(fx_z63_photo_tools_routeb_af_route(0,0,(uintptr_t)box,0,0)==7u);
    assert(box[0]==256 && box[1]==0 && box[2]==6048*256 && box[3]==2232*256);
    rb_ok=0; assert(JPEG()==1u && rb_desc_ptr==d); rb_ok=1;
    ((uint8_t *)ctx)[0x71]=1; assert(JPEG()==1u && rb_desc_ptr==d); ((uint8_t *)ctx)[0x71]=0;
    ctx[0x2578/4]=0x11; assert(JPEG()==1u && rb_desc_ptr==d); ctx[0x2578/4]=0;
    for (unsigned i = 0; i < 12; ++i) {
        struct Picture bad = src;
        switch(i) {
        case 0: bad.type=2u; break;
        case 1: bad.format=3u; break;
        case 2: bad.ys=bad.cs=6064u; break;
        case 3: bad.cs=6080u; break;
        case 4: bad.w=6047u; break;
        case 5: bad.h=0u; break;
        case 6: bad.iw=6047u; break;
        case 7: bad.ih=4030u; break;
        case 8: bad.x=7u; break;
        case 9: bad.y=5u; break;
        case 10: bad.luma=0; break;
        case 11: bad.chroma++; break;
        }
        memcpy(&primary[6],&bad,sizeof(bad));
        assert(JPEG()==1u && rb_desc_ptr==d);
    }
    memcpy(&primary[6],&src,sizeof(src));
    primary[10] = primary[9]; /* overlapping planes */
    assert(JPEG()==1u && rb_desc_ptr==d);
    primary[10] = UINT64_MAX-15u; assert(JPEG()==1u && rb_desc_ptr==d);
    memcpy(&primary[6], &src, sizeof(src));
    /* A simultaneous hook may own the lock as the worker is detached. */
    fx_z63_pt_state.lock = 1u;
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_RESTORE,0,0,&rep)==FX_BUSY);
    pt->stop();
    fx_z63_pt_state.lock = 0u;
    assert(JPEG()==1u && rb_desc_ptr==d);
    fx_z63_photo_tools_tick();
    assert(!fx_z63_photo_tools_report() && !fx_z63_photo_tools_routeb());
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_OK);
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_REPORT,&r,sizeof(r),&rep)==FX_OK);
    assert(JPEG()==1u && rb_desc_ptr!=d);
    cfg.selector = 3u; /* the requested selector must describe this exact frame */
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_ARGUMENT);
    cfg.selector = 6u;
    cfg.roi_y = cfg.af_y = 0;
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_ARGUMENT);
    memset(&cfg,0,sizeof(cfg));
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_ROUTEB_CONFIG,&cfg,sizeof(cfg),&rep)==FX_OK);
    assert(JPEG()==1u && rb_desc_ptr==d);
    assert(svc_call(pt,&own,FX_Z63_PHOTO_TOOLS_REPORT,&r,sizeof(r),&rep)==FX_CAPABILITY);
    pt->stop(); rb_ok=0;
#undef JPEG
}

static void test_photo_tools_and_nef(void) {
    FxPlatformOwner own = {.owner = 2u, .generation = 1u};
    FxServiceReply rep;
    FxZ63PhotoToolsStatus st;
    g_master_on = 1;
    g_pt_area = FX_Z63_PHOTO_TOOLS_AREA_FX;
    g_pt_tone = 0u;
    g_pt_drive = 0u;
    g_pt_release = 0u;
    g_pt_menu_ok = 1;
    g_pt_sdr_wired = 1;
    g_mock_set_word = Z63_PT_MENU_SET_WORD;
    g_mock_nam_word = Z63_PT_SDR_NAMING_RANGE_WORD;
    memset(g_mock_cave, 0, sizeof(g_mock_cave));

    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0u, &rep) == FX_OK);
    assert(rep.bytes == sizeof(st));
    memcpy(&st, rep.data, sizeof(st));
    assert(!(st.flags & (FX_Z63_PT_F_RAW_WIRED | FX_Z63_PT_F_ROUTEB_PREIMAGE)));
    assert((st.flags & (FX_Z63_PT_F_ADMITTED | FX_Z63_PT_F_PREIMAGE |
                        FX_Z63_PT_F_SDR_PREIMAGE | FX_Z63_PT_F_ORDINARY |
                        FX_Z63_PT_F_BOOTED | FX_Z63_PT_F_SDR_WIRED)) != 0u);

    /* Area validation: rejects retired 4:3 and private wide selectors */
    FxZ63PhotoToolsRequest rq = {FX_Z63_PHOTO_TOOLS_AREA_DX, 0u};
    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_WRITE_AREA, &rq, sizeof(rq), &rep) == FX_OK);
    assert(g_pt_area == FX_Z63_PHOTO_TOOLS_AREA_DX);
    rq.value = FX_Z63_PHOTO_TOOLS_AREA_4_3;
    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_WRITE_AREA, &rq, sizeof(rq), &rep) == FX_CAPABILITY);
    rq.value = FX_Z63_PHOTO_TOOLS_AREA_239;
    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_WRITE_AREA, &rq, sizeof(rq), &rep) == FX_CAPABILITY);

    const FxZ63ModuleService *pt = &fx_z63_photo_tools_service;
    rq.value = 0u;
    g_pt_tone = 1u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    assert(g_pt_tone == 0u && tone_writes == 1);
    g_gate = 0;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_RESTORE, 0, 0, &rep) == FX_OK);
    assert(g_pt_tone == 1u && tone_writes == 2);
    g_gate = 1;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    g_pt_tone = 1u;
    pt->stop();
    assert(g_pt_tone == 1u && tone_writes == 3);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    pt->stop();
    assert(g_pt_tone == 1u && tone_writes == 5);
    g_pt_tone = 9u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_INTEGRITY);
    assert(g_pt_tone == 9u && tone_writes == 5);
    g_pt_tone = 1u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    fx_z63_recording_begin();
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_RESTORE, 0, 0, &rep) == FX_BUSY);
    assert(g_pt_tone == 0u);
    fx_z63_recording_stopped();
    refuse_tone = 1;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_RESTORE, 0, 0, &rep) == FX_INTEGRITY);
    refuse_tone = 0;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_RESTORE, 0, 0, &rep) == FX_OK);
    assert(g_pt_tone == 1u);
    /* Forced detach while recording must leave the original tone recoverable. */
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    fx_z63_recording_begin();
    pt->stop();
    g_master_on = 0;
    fx_z63_photo_tools_tick();
    assert(g_pt_tone == 0u);
    fx_z63_recording_stopped();
    fx_z63_photo_tools_tick();
    assert(g_pt_tone == 1u);
    g_master_on = 1;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    fx_z63_recording_begin(); pt->stop(); fx_z63_recording_stopped();
    g_pt_tone = 1u;
    int writes = tone_writes;
    fx_z63_photo_tools_tick();
    assert(g_pt_tone == 1u && tone_writes == writes);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    fx_z63_recording_begin(); pt->stop(); fx_z63_recording_stopped();
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    fx_z63_photo_tools_tick();
    assert(g_pt_tone == 0u);
    pt->stop(); assert(g_pt_tone == 1u);
    /* A failed write can change SDR before reporting failure. If its immediate
     * rollback also fails, retain the original for the explicit RESTORE. */
    refuse_tone = 2;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_INTEGRITY);
    assert(g_pt_tone == 0u);
    refuse_tone = 0;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_RESTORE, 0, 0, &rep) == FX_OK);
    assert(g_pt_tone == 1u);
    g_pt_tone = 0u;

    /* SDR HEIF ctx mapping */
    uint32_t ctx_words[0x340u / 4u];
    memset(ctx_words, 0, sizeof(ctx_words));
    uint32_t *combo = &ctx_words[FX_Z63_PHOTO_CTX_COMBO_OFFSET / 4u];
    uint32_t *mode = &ctx_words[FX_Z63_PHOTO_CTX_MODE_OFFSET / 4u];
    assert(fx_z63_photo_tools_sdr_apply_ctx(0) == FX_Z63_PHOTO_SDR_MODE_JPEG);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u); /* no report */

    FxZ63PhotoToolsReport rpt = {FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_READY, FX_Z63_PHOTO_TOOLS_AREA_DX, 0u, 0u, 0u, 0u};
    /* An old WLM must neither see its compressed bit nor arm with a v2 legacy report. */
    assert(!(st.flags & (1024u | 4096u)));
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_ARGUMENT);
    rpt.sdr_ack = 4096u; /* The earlier Alpha 5 WLM still used an appended row. */
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_ARGUMENT);
    rpt.sdr_ack = FX_Z63_PT_F_SDR_CONFIRMED;
    g_pt_sdr_wired = 0;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!(st.flags & (FX_Z63_PT_F_SDR_WIRED | FX_Z63_PT_F_SDR_PREIMAGE | FX_Z63_PT_F_SDR_CONFIRMED)));
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_CAPABILITY);
    g_pt_sdr_wired = 1;
    rpt.flags = FX_Z63_PT_R_SDR_HEIF;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u);
    rpt.flags |= FX_Z63_PT_R_SDR_READY;
    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    g_quality = *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
    g_quality = *combo = 3u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
    *combo = 1u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && *mode == 0u); /* combo 1 untouched */
    *combo = 0u; *mode = 2u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 2u && *mode == 2u); /* mode 2 untouched */

    /* Ultra requires HEIF. A paused choice cannot authorize a shot. */
    assert(st.flags & FX_Z63_PT_F_SDR_ULTRA);
    FxZ63PhotoToolsReport ultra = rpt;
    ultra.flags = FX_Z63_PT_R_SDR_ULTRA;
    ultra.sdr_ack = 0u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_ARGUMENT);
    assert(!pt_i_sdr_ultra());
    ultra.sdr_ack = FX_Z63_PT_F_SDR_CONFIRMED;
    ultra.flags |= FX_Z63_PT_R_SDR_HEIF;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_OK);
    assert(!pt_i_sdr_ultra() && fx_z63_photo_tools_sdr_shown() == FX_Z63_PT_SDR_PAUSED);
    ultra.flags |= FX_Z63_PT_R_SDR_READY;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_OK);
    assert(pt_i_sdr_ultra());
    for (uint32_t quality = 0; quality <= 3; quality += 3) {
        g_quality = *combo = quality;
        *mode = 0u;
        assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
        assert(pt_i_sdr_ultra() && g_quality == quality && *combo == quality);
    }
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(!pt_i_sdr_ultra() && fx_z63_photo_tools_sdr_shown() == 1);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_OK);
    fx_z63_photo_tools_sdr_input(1);
    assert(!pt_i_sdr_ultra());
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_INTERRUPTED);
    fx_z63_photo_tools_sdr_input(0);
    assert(!pt_i_sdr_ultra());
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);

    /* A rejected replacement report must not leave the previous HEIF arm live. */
    *combo = 3u; *mode = 0u;
    rpt.flags |= FX_Z63_PT_R_RAW_UNCROPPED;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) != FX_OK);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && !*mode);
    rpt.flags &= ~FX_Z63_PT_R_RAW_UNCROPPED;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    /* A JPEG request disarms the hook even before the next REPORT. */
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && !*mode);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);

    /* A native re-selection wins even after the old EVENT was delivered. */
    fx_z63_photo_tools_sdr_input(1);
    assert(!fx_z63_photo_tools_sdr_shown());
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_INTERRUPTED);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_INTERRUPTED);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && !*mode);
    fx_z63_photo_tools_sdr_input(0);
    assert(!fx_z63_photo_tools_sdr_shown());
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(fx_z63_photo_tools_sdr_shown());
    fx_z63_photo_tools_set_enabled(0);
    fx_z63_photo_tools_set_enabled(1);
    assert(!fx_z63_photo_tools_sdr_shown());
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_INTERRUPTED);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!(st.flags & FX_Z63_PT_F_SDR_CONFIRMED));
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert((st.flags & FX_Z63_PT_F_SDR_CONFIRMED) && !(st.flags & (1024u | 4096u)));
    assert(!fx_z63_photo_tools_sdr_shown());
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);

    /* The second stock builder must finish on this job before planning files. */
    uint64_t job[228] = {7u};
    uint32_t shot[0x2580 / 4] = {0};
    shot[0x26c/4] = FX_Z63_PHOTO_TOOLS_AREA_DX;
    shot[0x294/4] = 3u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!shot[0x2fc/4]);
    job[0x710/8] = (uintptr_t)shot;
    /* A single RAW-only snapshot or stock HLG shot between STATUS polls
     * cancels even a queued or in-flight click with no active override. */
    fx_z63_photo_tools_sdr_input(1);
    g_quality = *combo = 1u;
    assert(!fx_z63_photo_tools_sdr_apply_ctx(ctx_words));
    g_quality = *combo = 3u;
    fx_z63_photo_tools_sdr_input(0);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_INTERRUPTED);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    g_pt_tone = shot[0x2fc/4] = 1u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(shot[0x2fc/4] == 1u);
    g_pt_tone = shot[0x2fc/4] = 0u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_INTERRUPTED);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    job[0x600/8] = 1u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!shot[0x2fc/4]);
    job[0x600/8] = 0u; job[0x620/8] = 1u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!shot[0x2fc/4]);
    job[0x620/8] = 0u;
    job[0] = 0u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!shot[0x2fc/4]);
    job[0] = 7u;
    shot[0x2578/4] = 0x11u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!shot[0x2fc/4]);
    shot[0x2578/4] = 0u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_OK);
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(pt_i_sdr_ultra());
    uint64_t ultra_token = pt_sdr_request((uintptr_t)job);
    assert(ultra_token && pt_sdr_is_ultra(ultra_token));
    /* A completed capture owns its quality even after the next menu choice. */
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(!pt_i_sdr_ultra() && pt_sdr_is_ultra(ultra_token));
    uint64_t second_job[228] = {8u};
    uint32_t second[0x2580 / 4] = {0};
    second_job[0x710/8] = (uintptr_t)second;
    second[0x26c/4] = FX_Z63_PHOTO_TOOLS_AREA_DX;
    second[0x294/4] = 3u;
    fx_z63_photo_tools_sdr_apply_shot(second, second_job);
    uint64_t ordinary_token = pt_sdr_request((uintptr_t)second_job);
    assert(ordinary_token && !pt_sdr_is_ultra(ordinary_token) && pt_sdr_is_ultra(ultra_token));
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &ultra, sizeof(ultra), &rep) == FX_OK);
    assert(!pt_sdr_is_ultra(ordinary_token));
    shot[0x2fc/4] = 0u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!pt_sdr_is_ultra(ultra_token)); /* recycled context */
    assert(shot[0x2fc/4] == 1u && shot[0x294/4] == 3u);
    fx_z63_photo_tools_sdr_failed(6u); /* late failure from another shot */
    *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u);
    fx_z63_photo_tools_sdr_failed(7u);
    assert(!pt_i_sdr_ultra());
    *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(st.flags & FX_Z63_PT_F_SDR_FAILED);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_CAPABILITY);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    fx_z63_photo_tools_sdr_failed(7u); /* old selection, same job */
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u);
    shot[0x2fc/4] = 0u;
    g_quality = 1u;
    g_pt_tone = 1u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_WRITE_TONE, &rq, sizeof(rq), &rep) == FX_CAPABILITY);
    assert(g_pt_tone == 1u);
    g_pt_tone = 0u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!(st.flags & FX_Z63_PT_F_SDR_CONFIRMED));
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_CAPABILITY);
    g_quality = 0u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(st.flags & FX_Z63_PT_F_SDR_CONFIRMED);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(!shot[0x2fc/4]); /* stale combo */
    shot[0x294/4] = 0u;
    fx_z63_photo_tools_sdr_apply_shot(shot, job);
    assert(shot[0x2fc/4] == 1u && !shot[0x294/4]);

    /* R3D NE compatibility for 0x408bc518: legal stub + non-zero cave stays HEIF! */
    g_mock_nam_word = Z63_PT_R3D_NE_NAMING_WORD;
    g_mock_cave[0] = 0u; /* empty cave -> fail closed */
    *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_preimage_ok() == 0);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && *mode == 0u);
    g_mock_cave[0] = 0x10u; /* populated R3D NE cave -> legal patch, keep HEIF! */
    assert(fx_z63_photo_tools_sdr_preimage_ok() == 1);
    assert(!fx_z63_photo_tools_sdr_apply_ctx(ctx_words)); /* route recovery alone cannot rearm */
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
    g_mock_nam_word = UINT32_C(0xdeadbeef); /* foreign patch -> fail closed */
    *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_preimage_ok() == 0);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && *mode == 0u);
    g_mock_nam_word = Z63_PT_SDR_NAMING_RANGE_WORD;

    /* Route-site compatibility callback for 0x403ffcd4 */
    g_mock_set_word = UINT32_C(0x14000010);
    g_use_mock_route_cb = 1;
    g_mock_route_cb_ret = 1; /* legal route to photo_enhance gate */
    g_mock_route_cb_calls = 0;
    *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_preimage_ok() == 1 && g_mock_route_cb_calls == 1);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
    g_mock_route_cb_ret = 0; /* foreign route -> fail closed */
    *combo = 0u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_preimage_ok() == 0);
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && *mode == 0u);
    g_use_mock_route_cb = 0;
    g_mock_set_word = Z63_PT_MENU_SET_WORD;

    /* HLG, C30, and recording fall back to JPEG */
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    g_pt_tone = 1u; g_quality = *combo = 3u; *mode = 0u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u);
    g_pt_tone = 0u;
    assert(!fx_z63_photo_tools_sdr_shown() && !fx_z63_photo_tools_sdr_apply_ctx(ctx_words));
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0, &rep) == FX_OK);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    g_pt_tone = 0u; g_pt_drive = 1u; g_pt_release = 3u;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u);
    assert(st.flags & FX_Z63_PT_F_SDR_BURST);
    FxZ63PhotoToolsReport burst = rpt;
    burst.flags = FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_SDR_BURST;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &burst, sizeof(burst), &rep) == FX_ARGUMENT);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_BUSY);
    for (uint32_t rel = 3; rel <= 6; ++rel) {
        for (uint32_t pair = 0; pair <= 1; ++pair) {
            for (uint32_t high = 0; high <= 1; ++high) {
                uint32_t c[0x2580 / 4] = {3u};
                uint64_t j[228] = {1234u + 4u * rel + pair * 2u + high};
                j[0x710/8] = (uintptr_t)c;
                c[0x294/4] = g_quality = pair ? 0u : 3u;
                c[0x24a4/4] = g_pt_release = rel;
                burst.flags = (high ? ultra.flags : rpt.flags) | FX_Z63_PT_R_SDR_BURST;
                assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &burst, sizeof(burst), &rep) == FX_OK);
                assert(fx_z63_photo_tools_sdr_shown() == 1 && !!pt_i_sdr_ultra() == high);
                assert(!fx_z63_photo_tools_sdr_apply_ctx(c));
                g_pt_release = rel == 6u ? 3u : rel + 1u;
                assert(!pt_sdr_burst_shot((uintptr_t)c, (uintptr_t)j, rel));
                g_pt_release = rel;
                c[0x2498/4] = 1u;
                assert(!pt_sdr_burst_shot((uintptr_t)c, (uintptr_t)j, rel));
                c[0x2498/4] = 0u;
                assert(pt_sdr_burst_shot((uintptr_t)c, (uintptr_t)j, rel));
                uint64_t t = pt_sdr_request((uintptr_t)j);
                assert(c[0x2fc/4] == 1u && t && !!pt_sdr_is_ultra(t) == high);
                assert(!pt_sdr_burst_shot((uintptr_t)c, (uintptr_t)j, rel));
                g_pt_release = 0u;
                assert(!fx_z63_photo_tools_sdr_shown() && pt_sdr_request((uintptr_t)j) == t);
                assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &burst, sizeof(burst), &rep) == FX_BUSY);
                pt_sdr_retire(t);
            }
        }
    }
    g_quality = 3u;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_OK);
    g_pt_drive = UINT32_MAX;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u);
    g_pt_drive = 1u; g_pt_release = 0u; af_movie = 1;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && !*mode);
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!(st.flags & FX_Z63_PT_F_ORDINARY) && st.release_mode == UINT32_MAX);
    af_movie = 0; missing_mode = 1;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u && !*mode);
    missing_mode = 0;
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 1u && *mode == 1u);
    *mode = 0u;
    fx_z63_recording_begin();
    assert(fx_z63_photo_tools_sdr_apply_ctx(ctx_words) == 0u);
    fx_z63_recording_stopped();

    /* NEF writer unit checks */
    assert(fx_z63_nef_crc16((const uint8_t *)"123456789", 9u) == 0x29b1u);
    uint8_t rec45[8] = {0}, rec0b[16] = {'0', '2', '1', '0'};
    const FxZ63PhotoCropRect full = {0u, 0u, 6048u, 4032u};
    assert(fx_z63_nef_write_crop45(rec45, &full) == FX_OK);
    assert(rec45[4] == (6048u & 0xffu) && rec45[5] == (6048u >> 8));
    assert(fx_z63_nef_write_info0b(rec0b, &full) == FX_OK);
    uint16_t crc = fx_z63_nef_crc16(rec0b, 12u);
    assert(rec0b[12] == (crc & 0xffu) && rec0b[13] == (crc >> 8));

    /* Metadata helpers alone do not establish a full-frame sensor route. */
    rpt.flags = FX_Z63_PT_R_ROUTEB_ACTIVE;
    rpt.sdr_ack = 0u;
    rpt.selected_custom = FX_Z63_PHOTO_TOOLS_AREA_239;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_CAPABILITY);
    rpt.selected_custom = 0u;
    rpt.flags = FX_Z63_PT_R_RAW_UNCROPPED;
    rpt.image_area = FX_Z63_PHOTO_TOOLS_AREA_DX;
    assert(svc_call(pt, &own, FX_Z63_PHOTO_TOOLS_REPORT, &rpt, sizeof(rpt), &rep) == FX_CAPABILITY);
    uint8_t tag_buf[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t a2_obj[0x30] = {0};
    uint64_t p_tag = (uint64_t)(uintptr_t)tag_buf;
    memcpy(a2_obj + 0x20u, &p_tag, 8u);
    fx_z63_photo_nef45_hook(0u, 0u, (uint64_t)(uintptr_t)a2_obj);
    assert(g_nef_orig_calls == 1u);
    assert(tag_buf[4] == 5u && tag_buf[5] == 6u);

    /* XMP chunk + commit */
    const char *xml = "<?xpacket begin=''?><x/>";
    const uint32_t xlen = (uint32_t)strlen(xml) + 1u;
    FxZ63PhotoToolsXmpChunk xc;
    memset(&xc, 0, sizeof(xc));
    xc.offset = 0u; xc.total = xlen; xc.aspect = FX_Z63_PHOTO_TOOLS_AREA_239;
    memcpy(xc.data, xml, xlen);
    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_XMP_CHUNK_OP,
                    &xc, (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data) + xlen, &rep) == FX_OK);
    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_XMP_COMMIT,
                    &xc, (uint32_t)offsetof(FxZ63PhotoToolsXmpChunk, data), &rep) == FX_OK);
    uint32_t got_bytes = 0u, got_aspect = 0u;
    const uint8_t *pkt = fx_z63_photo_tools_xmp_packet(&got_bytes, &got_aspect);
    assert(pkt && got_bytes == xlen && got_aspect == FX_Z63_PHOTO_TOOLS_AREA_239);

    assert(svc_call(&fx_z63_photo_tools_service, &own, FX_Z63_PHOTO_TOOLS_RESTORE, 0, 0u, &rep) == FX_OK);
    assert(fx_z63_photo_tools_xmp_packet(&got_bytes, &got_aspect) == 0);
    puts("PASS photo_tools_and_nef");
}

static int ai_bridge_allowed(void *owner) { (void)owner; return 1; }

static void test_af_overlay(void) {
    FxPlatformOwner own = {.owner = 7u, .generation = 3u};
    FxServiceReply rep;
    g_master_on = 1;
    memset(&g_af_page, 0, sizeof(g_af_page));
    memset(&g_af_desc, 0, sizeof(g_af_desc));
    memset(g_af_rows, 0, sizeof(g_af_rows));
    memset(g_af_events, 0, sizeof(g_af_events));
    memset(g_af_template, 0, sizeof(g_af_template));
    static const uint32_t ids[Z63_AF_OVL_STOCK_ROWS] = {
        Z63_AF_OVL_ROW0_ID, Z63_AF_OVL_ROW1_ID, Z63_AF_OVL_ROW2_ID,
        Z63_AF_OVL_ROW3_ID, Z63_AF_OVL_ROW4_ID, Z63_AF_OVL_ROW5_ID,
        Z63_AF_OVL_ROW6_ID,
    };
    for (uint32_t i = 0u; i < Z63_AF_OVL_STOCK_ROWS; ++i) g_af_rows[i].word[6] = ids[i];
    g_af_page.identity = (0x92u << 16) | 2u;
    g_af_page.descriptor = (uintptr_t)&g_af_desc;
    g_af_page.callbacks = (uintptr_t)g_af_callbacks;
    g_af_desc.count = Z63_AF_OVL_STOCK_ROWS;
    g_af_desc.header = (uintptr_t)g_af_header;
    g_af_desc.rows = (uintptr_t)g_af_rows;
    g_af_desc.events = (uintptr_t)g_af_events;
    g_af_events[0] = (uintptr_t)g_af_template;
    g_af_template[0].event = 0x2b3u; g_af_template[1].event = 0x2b8u;
    g_af_template[2].event = 0x2ccu; g_af_template[3].event = 0x2dbu;
    g_af_template[4].event = 0x2abu; g_af_template[5].event = 0x3f2u;

    FxZ63AfConfig cfg = {0x0600056du, 0x0600058du, 0x92u, 0x7031u, 3369u, 0x7f88u};
    FxZ63AfConfig partial = cfg;
    partial.option_page_id = 0u;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_CONFIGURE,
                    &partial, sizeof(partial), &rep) == FX_ARGUMENT);
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_CONFIGURE, &cfg, sizeof(cfg), &rep) == FX_OK);

    uint8_t out = 0u;
    assert(fx_z63_af_overlay_hooks.gate_context(1u, &out) == 77u);
    assert(out == 0x5au && g_af_stock_calls == 1u && g_af_stock_mode == 1u);

    FxZ63AfStatus st;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(st.configured && st.allowed && !st.selected && st.focus_mode == 1u && st.af_area == 2u && st.subject == 5u);

    FxZ63AfRequest rq = {1u, 0u};
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof(rq), &rep) == FX_OK);
    assert(rep.value[0] == 1u && fx_z63_af_overlay_selected() == 1u);

    g_gate = 0; af_reads = 0;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!st.allowed && !st.selected && !af_reads);
    g_gate = 1;
    assert(!fx_z63_af_overlay_selected());
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof(rq), &rep) == FX_OK);

    /* Poll current settings even when no AF context callback runs. */
    g_ready = 0; af_reads = 0;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!af_reads && !st.focus_mode && !st.af_area && !st.subject);
    g_ready = 1; af_area = 1;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof(rq), &rep) == FX_OK);
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(st.focus_mode == 2 && st.af_area == 1 && st.subject == 5 && st.observation_generation);
    const uint32_t observed = st.observation_generation;
    /* Exercise the production adapter against stock-shaped memory, including
     * the difference between ADC samples and the signed digital ring. */
    const FxZ63ModuleService *af = &fx_z63_af_overlay_service;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    levels[4] = 0x01010101u; levels[7] = Z63_AF_TEMP_PROFILE;
    digital[10] = 0x0104u;
    for (unsigned j = 0; j < 4; ++j) digital[5 + j] = 420;
    for (unsigned i = 0; i < 3; ++i) {
        adc[6*i] = (uint16_t)((i << 8) | 4);
        for (unsigned j = 1; j <= 4; ++j) adc[6*i + j] = 512;
    }
    af_movie = 1;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    af_movie = 0;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_OK);
    af_drive = 1; /* Continuous L is submode zero, not single frame. */
    for (af_release = 0; af_release <= 6; ++af_release)
        assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    af_release = 3; af_drive = 4; /* Self-timer */
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    af_drive = UINT32_MAX;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    af_drive = 0; /* The previous burst submode is still set. */
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_OK);
    fx_z63_recording_begin();
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    fx_z63_recording_stopped(); af_route = Z63_REC_START_STOCK;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    af_route = 0x14000000u; levels[0] = 1;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    levels[0] = 0; levels[2] = 1;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    levels[2] = 0; adc[1] = 1007;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    adc[1] = 512; digital[6] = (uint16_t)-880;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_EMPTY);
    digital[6] = 420;
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_OK);
    FxZ63AfObservation obs;
    assert(rep.bytes == sizeof obs); memcpy(&obs, rep.data, sizeof obs);
    assert(obs.observation_generation == observed && obs.cursor[0] == 1 && obs.cursor[3] == 2);
    FxPlatformOwner other = {.owner = 9u, .generation = 3u};
    assert(af_scene(&other, 33, 1));
    assert(af_scene(&own, 44, 1));
    assert(af_scene(&other, 33, 0));
    af_ticks += 12000000u;
    fx_z63_af_overlay_tick();
    assert(af_hidden == 44 && !fx_z63_af_overlay_selected());
    /* The expired worker may still have a submit, rollback or OFF in flight.
     * Only the subsequent explicit ON may survive, with no reusable evidence. */
    assert(fx_z63_af_overlay_request(1));
    assert(!af_scene(&own, 44, 1));
    assert(svc_call(af, &own, FX_Z63_AF_OP_ROLLBACK, 0, 0, &rep) == FX_OK);
    FxZ63AfRequest off = {0u, 0u};
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &off, sizeof off, &rep) == FX_OK);
    assert(!fx_z63_af_overlay_selected());
    assert(svc_call(af, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0, &rep) == FX_OK);
    FxZ63FeatureEvent pending;
    memcpy(&pending, rep.data, sizeof pending);
    assert(pending.kind == FX_Z63_AF_EVENT_SELECT && pending.value == 1u);
    assert(svc_call(af, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0, &rep) == FX_EMPTY);
    /* A newer OFF wins if the older ON has been read but not applied yet. */
    assert(fx_z63_af_overlay_request(0));
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof rq, &rep) == FX_STATE);
    assert(!fx_z63_af_overlay_selected());
    assert(svc_call(af, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0, &rep) == FX_OK);
    assert(fx_z63_af_overlay_request(1));
    fx_z63_af_overlay_reset();
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof rq, &rep) == FX_STATE);
    assert(!fx_z63_af_overlay_selected());
    assert(svc_call(af, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0, &rep) == FX_OK);
    memcpy(&pending, rep.data, sizeof pending);
    assert(pending.kind == FX_Z63_AF_EVENT_RESET);
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof rq, &rep) == FX_OK);
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_OK);
    af_ticks += 6000000u;
    assert(!af_scene(&own, 45, 1));
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof rq, &rep) == FX_OK);
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_OK);
    disable_in_submit = 1;
    assert(!af_scene(&own, 46, 1) && af_hidden == 46 && !fx_z63_af_overlay_selected());
    disable_in_submit = 0; fx_z63_af_overlay_set_enabled(1);
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof rq, &rep) == FX_OK);
    assert(svc_call(af, &own, FX_Z63_AF_OP_OBSERVE, 0, 0, &rep) == FX_OK);
    af_focus = 0;
    assert(!af_scene(&own, 47, 1));
    af_focus = 2;
    assert(fx_z63_af_overlay_request(1));
    g_gate = 0;
    fx_z63_af_overlay_tick();
    g_gate = 1;
    assert(svc_call(af, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0, &rep) == FX_EMPTY);
    assert(svc_call(af, &own, FX_Z63_AF_OP_SELECT, &rq, sizeof rq, &rep) == FX_OK);
    af_focus = 0;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!st.focus_mode && st.observation_generation != observed);

    FxZ63FeatureTextBatch batch;
    memset(&batch, 0, sizeof(batch));
    batch.slot_count = 10u;
    batch.units = 20u;
    for (uint32_t i = 0u; i < 10u; ++i) {
        batch.text[i * 2u] = (uint16_t)('A' + i);
        batch.text[i * 2u + 1u] = 0u;
    }
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_TEXT, &batch, sizeof(batch), &rep) == FX_OK);

    FxNativePage *stock_proj = fx_z63_menu_lookup_page_override(0, 2u, cfg.stock_page_id);
    FxNativePage *opt_proj = fx_z63_menu_lookup_page_override(0, 2u, cfg.option_page_id);
    assert(stock_proj && !opt_proj);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)stock_proj->descriptor;
    assert(d->count == Z63_AF_OVL_ALL_ROWS);
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    assert(!memcmp(rows, g_af_rows, sizeof g_af_rows));
    assert(rows[7].word[0] == cfg.row_text_base && rows[7].word[6] == cfg.menu_row_id);
    const uintptr_t *events = (const uintptr_t *)d->events;
    const FxNativeEvent *toggle = (const FxNativeEvent *)events[7];
    for (unsigned i = 0; i < 4; ++i) {
        assert(toggle[i].event == g_af_template[i].event && toggle[i].next == 0x712u);
        assert(toggle[i].callback && !toggle[i].condition);
    }
    /* A read-only AI bridge must leave the AF worker's original callbacks in place. */
    FxZ63AiNativeCallbacks bridge = {.is_allowed = ai_bridge_allowed};
    fx_z63_ai_native_set_callbacks(&bridge);
    assert(fx_z63_ai_native_init());
    assert(fx_z63_menu_lookup_page_override(0, 2u, cfg.stock_page_id) == stock_proj);
    fx_z63_ai_native_stop();
    fx_z63_ai_native_set_callbacks(0);
    assert(fx_z63_menu_lookup_page_override(0, 2u, cfg.stock_page_id) == stock_proj);

    const uint16_t *txt = 0;
    uint32_t tbytes = 0u;
    assert(fx_z63_af_overlay_menu_text_project(0, cfg.row_text_base, &txt, &tbytes) == 1);
    assert(tbytes == 2u && txt[0] == (uint16_t)'B'); /* ROW_ON */

    assert(((uint32_t (*)(void *))toggle[0].callback)(0) == 1u);
    assert(!fx_z63_af_overlay_selected());
    FxZ63FeatureEvent ev;
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_AF_EVENT_SELECT && ev.value == 0u);
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0u, &rep) == FX_EMPTY);

    assert(((uint32_t (*)(void *))toggle[2].callback)(0) == 1u);
    assert(svc_call(&fx_z63_af_overlay_service, &own, FX_Z63_AF_OP_NEXT_EVENT, 0, 0u, &rep) == FX_OK);
    memcpy(&ev, rep.data, sizeof(ev));
    assert(ev.kind == FX_Z63_AF_EVENT_SELECT && ev.value == 1u);
    assert(!fx_z63_af_overlay_selected()); /* SELECT still requires the module acknowledgement. */

    /* Owner change clears config & selection */
    FxPlatformOwner own2 = {.owner = 8u, .generation = 1u};
    assert(svc_call(&fx_z63_af_overlay_service, &own2, FX_Z63_AF_OP_STATUS, 0, 0u, &rep) == FX_OK);
    memcpy(&st, rep.data, sizeof(st));
    assert(!st.configured && !st.selected);
    assert(!fx_z63_menu_lookup_page_override(0, 2u, cfg.option_page_id));
    assert(fx_z63_ai_native_init());
    assert(svc_call(&fx_z63_af_overlay_service, &own2, FX_Z63_AF_OP_CONFIGURE, &cfg, sizeof(cfg), &rep) == FX_OK);
    assert(fx_z63_menu_lookup_page_override(0, 2u, cfg.stock_page_id) == stock_proj);
    fx_z63_af_overlay_service.stop();
    assert(!fx_z63_menu_lookup_page_override(0, 2u, cfg.stock_page_id));
    fx_z63_ai_native_stop();
    puts("PASS af_overlay");
}

int main(void) {
    test_photo_enhance();
    test_photo_tools_and_nef();
    test_photo_queues();
    test_af_overlay();
    return 0;
}
'''


def _tool(name: str, fallback: Path) -> str | None:
    found = shutil.which(name)
    if found:
        return found
    return str(fallback) if fallback.exists() else None


class PhotoAndAfOverlayTests(unittest.TestCase):
    def test_r_arch_11_and_pie_jump_rules(self) -> None:
        raw_addr = re.compile(r'\b0x(?:4[0-9a-fA-F]{7}|a0[0-9a-fA-F]{7})\b')
        for rel in (
            'photo_enhance.c',
            'photo_enhance_gates.S',
            'photo_tools_svc.c',
            'photo_tools_ops.c',
            'photo_tools_hooks.c',
            'photo_sdr_frame.c',
            'photo_sdr_frame_gates.S',
            'photo_sdr_codec.c',
            'photo_sdr_codec_gates.S',
            'photo_tools_gates.S',
            'photo_nef_writer.c',
            'af_overlay.c',
        ):
            text = (MS / rel).read_text(encoding='utf-8')
            hits = raw_addr.findall(text)
            self.assertEqual(hits, [], f'R-ARCH-11 violation in {rel}: {hits}')
        for rel in ('photo_enhance_gates.S', 'photo_tools_gates.S'):
            text = (MS / rel).read_text(encoding='utf-8')
            self.assertIn('.quad', text, f'{rel} must use 64-bit literal PIE_JUMP')

    def test_plugin_abi_headers_alignment(self) -> None:
        checks = {
            'photo_enhance': (
                'port_abi/port_photo_enhance.h',
                (
                    '"camera.photo.enhance"',
                    'FX_Z63_PHOTO_ENHANCE_VERSION       2u',
                    'FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES  16u',
                    'sizeof(FxZ63PhotoEnhanceRequest) == 8u',
                    'sizeof(FxZ63PhotoEnhanceStatus) == 16u',
                    'sizeof(FxZ63PhotoEnhanceReport) == 24u',
                ),
            ),
            'photo_tools': (
                'port_abi/port_photo_tools.h',
                (
                    '"camera.photo.tools"',
                    'FX_Z63_PHOTO_TOOLS_VERSION       2u',
                    'FX_Z63_PHOTO_TOOLS_XMP_CHUNK     512u',
                    'sizeof(FxZ63PhotoToolsStatus) == 24u',
                    'sizeof(FxZ63PhotoToolsReport) == 24u',
                    'sizeof(FxZ63PhotoToolsRouteB) == 44u',
                    'sizeof(FxZ63PhotoToolsXmpChunk) == 532u',
                    'sizeof(FxZ63PhotoToolsRequest) == 8u',
                ),
            ),
            'af_overlay': (
                'port_abi/port_af_overlay.h',
                (
                    '"camera.af.subject_overlay"',
                    'FX_Z63_AF_OVERLAY_VERSION 1u',
                    'FX_Z63_TEXT_WORDS         340u',
                    'sizeof(FxZ63FeatureEvent) == 8u',
                    'sizeof(FxZ63AfConfig) == 24u',
                    'sizeof(FxZ63AfStatus) == 32u',
                    'sizeof(FxZ63AfObservation) == 8u',
                    'FX_Z63_AF_OP_OBSERVE = 6u',
                    'sizeof(FxZ63AfRequest) == 8u',
                ),
            ),
        }
        for plugin, (local_rel, needles) in checks.items():
            plugin_hdr = PLUGINS_ROOT / plugin / 'include/fenestra_z63_sdk.h'
            if not plugin_hdr.exists():
                continue
            local_text = (MS / local_rel).read_text(encoding='utf-8')
            for needle in needles:
                self.assertIn(needle, local_text, f'missing {needle} in {local_rel}')

    def test_aarch64_pie_freestanding_compile_and_symbols(self) -> None:
        cc = _tool('clang', CLANG_FALLBACK)
        nm = _tool('llvm-nm', NM_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            objs = []
            for rel, is_c in (
                ('photo_enhance.c', True),
                ('photo_enhance_gates.S', False),
                ('photo_tools_svc.c', True),
                ('photo_tools_ops.c', True),
                ('photo_tools_hooks.c', True),
                ('photo_sdr_frame.c', True),
                ('photo_sdr_frame_gates.S', False),
                ('photo_sdr_codec.c', True),
                ('photo_sdr_codec_gates.S', False),
                ('photo_tools_gates.S', False),
                ('photo_nef_writer.c', True),
                ('af_overlay.c', True),
            ):
                out = Path(tmp) / f'{Path(rel).name}.o'
                flags = [
                    '-target', 'aarch64-none-elf',
                    '-fPIE', '-ffreestanding', '-DFX_FREESTANDING=1',
                    '-O2', '-Wall', '-Wextra', '-Werror',
                ]
                if is_c:
                    flags += ['-std=c11', '-fvisibility=hidden', '-fno-builtin',
                              '-mgeneral-regs-only', '-Wconversion', '-Wshadow']
                cmd = [cc, *flags, *(f'-I{p}' for p in MS_INCLUDES), '-c', str(MS / rel), '-o', str(out)]
                res = subprocess.run(cmd, capture_output=True, text=True)
                self.assertEqual(res.returncode, 0, f'{rel} failed:\n{res.stderr}')
                objs.append(out)
            if nm:
                syms = subprocess.run([nm, '--defined-only', *(str(o) for o in objs)],
                                      capture_output=True, text=True, check=True).stdout
                for sym in (
                    'fx_z63_photo_enhance_service',
                    'fx_z63_photo_exposure_gate',
                    'fx_z63_photo_lenr_gate',
                    'fx_z63_photo_exposure_filter',
                    'fx_z63_photo_lenr_should_run',
                    'fx_z63_photo_tools_service',
                    'fx_z63_photo_sdr_ctx_gate',
                    'fx_z63_photo_sdr_shot_gate',
                    'fx_z63_photo_sdr_sync_gate',
                    'fx_z63_photo_sdr_copy_gate',
                    'fx_z63_photo_tools_sdr_apply_shot',
                    'fx_z63_photo_tools_sdr_apply_ctx',
                    'fx_z63_photo_routeb_lv_gate',
                    'fx_z63_photo_routeb_af_gate',
                    'fx_z63_photo_routeb_jpeg_gate',
                    'fx_z63_photo_routeb_heif_gate',
                    'fx_z63_photo_nef45_original',
                    'fx_z63_photo_nef0b_original',
                    'fx_z63_photo_nefxmp_original',
                    'fx_z63_photo_nef45_hook',
                    'fx_z63_photo_nef0b_hook',
                    'fx_z63_photo_nefxmp_hook',
                    'fx_z63_nef_crc16',
                    'fx_z63_nef_write_crop45',
                    'fx_z63_nef_write_info0b',
                    'fx_z63_af_overlay_service',
                    'fx_z63_af_overlay_hooks',
                    'fx_z63_af_overlay_gate_context',
                    'fx_z63_af_overlay_menu_project',
                    'fx_z63_af_overlay_menu_text_project',
                ):
                    self.assertIn(f' {sym}', syms, f'missing exported symbol {sym}')
            # Card builds pass FX_FREESTANDING only to C, never to .S.
            for rel, is_c in (
                ('photo_tools_svc.c', True),
                ('photo_tools_ops.c', True),
                ('photo_tools_hooks.c', True),
                ('photo_sdr_frame.c', True),
                ('photo_sdr_frame_gates.S', False),
                ('photo_sdr_codec.c', True),
                ('photo_sdr_codec_gates.S', False),
                ('photo_tools_gates.S', False),
            ):
                out = Path(tmp) / f'rb_{Path(rel).name}.o'
                flags = [
                    '-target', 'aarch64-none-elf',
                    *(['-fPIE', '-ffreestanding', '-DFX_FREESTANDING=1',
                       '-DFX_Z63_ROUTE_B_PRODUCTION=1'] if is_c else ['-DFX_CARD_PORT_INPUTS=1']),
                    '-O2', '-Wall', '-Wextra', '-Werror',
                ]
                if is_c:
                    flags += ['-std=c11', '-fvisibility=hidden', '-fno-builtin',
                              '-mgeneral-regs-only', '-Wconversion', '-Wshadow']
                cmd = [cc, *flags, *(f'-I{p}' for p in MS_INCLUDES), '-c', str(MS / rel), '-o', str(out)]
                res = subprocess.run(cmd, capture_output=True, text=True)
                self.assertEqual(res.returncode, 0, f'RB {rel} failed:\n{res.stderr}')

                if not is_c and nm:
                    calls = subprocess.run([nm, '--undefined-only', str(out)], capture_output=True,
                                           text=True, check=True).stdout
                    if rel == 'photo_sdr_frame_gates.S':
                        for sym in ('pt_sdr_prepare', 'pt_sdr_project'):
                            self.assertIn(sym, calls)
                    elif rel == 'photo_sdr_codec_gates.S':
                        for sym in ('pt_sc_vui', 'pt_sc_nclx', 'pt_sc_box', 'pt_sc_copy', 'pt_sc_detach'):
                            self.assertIn(sym, calls)
                    else:
                        for op in ('jpeg', 'heif', 'lv_route', 'af_route'):
                            self.assertIn('fx_z63_photo_tools_routeb_' + op, calls)

    def test_host_services_and_compat_guards(self) -> None:
        from tests.test_z63_milestone2_host import STUB_PROFILE
        cc = _tool('clang', CLANG_FALLBACK)
        if not cc:
            self.skipTest('clang not installed')
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / 'harness.c'
            (Path(tmp) / 'platform_port_profile.h').write_text(STUB_PROFILE, encoding='utf-8')
            src.write_text(HARNESS, encoding='utf-8')
            exe = Path(tmp) / ('harness.exe' if os.name == 'nt' else 'harness')
            cmd = [
                cc, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror', f'-I{tmp}', '-DFX_CARD_PORT_INPUTS=1', '-DFX_Z63_ROUTE_B_PRODUCTION=1',
                *(['-D_CRT_SECURE_NO_WARNINGS'] if os.name == 'nt' else []),
                *(f'-I{p}' for p in MS_INCLUDES),
                f'-I{ROOT / "src/platform/common"}',
                str(src),
                str(ROOT / 'src/memory.c'),
                str(ROOT / 'src/native_menu.c'),
                str(MS / 'recording_state.c'),
                str(MS.parent / 'z63_core_svcs.c'),
                str(MS / 'photo_enhance.c'),
                str(MS / 'photo_tools_svc.c'),
                str(MS / 'photo_tools_ops.c'),
                str(MS / 'photo_tools_hooks.c'),
                str(MS / 'photo_sdr_frame.c'),
                str(MS / 'photo_sdr_codec.c'),
                str(MS / 'photo_nef_writer.c'),
                str(MS / 'af_overlay.c'),
                str(MS.parent / 'native_menus/native_page_override.c'),
                str(MS.parent / 'native_menus/ai_native_pages.c'),
                str(MS.parent / 'native_menus/ai_native_pages_build.c'),
                '-o', str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f'host compile failed:\n{res.stderr}')
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f'host test failed:\n{run.stdout}\n{run.stderr}')
            self.assertIn('PASS photo_enhance', run.stdout)
            self.assertIn('PASS photo_tools_and_nef', run.stdout)
            self.assertIn('PASS af_overlay', run.stdout)


if __name__ == '__main__':
    unittest.main()
