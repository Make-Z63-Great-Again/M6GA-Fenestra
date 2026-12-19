#define _CRT_SECURE_NO_WARNINGS
#include "port.h"
#include "sdk.h"
#include "fenestra_gate.h"
#include "menu_layout.h"
#include "fenestra_native_menu.h"
#include "fenestra_native_font.h"
#include "fenestra_hooks.h"
#include "prores.h"
#include "debug_bridge.h"
#include "ptp.h"
#include "resources.h"
#include "r3d_ne.h"
#include "z63_fw_addrs.h"
#include "z63_feature_catalog.h"
#include "nlog_nr_runtime.h"
#include "view_assist_runtime.h"
#include "af_overlay_menu.h"
#include "card_boot_native.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FxZ63PortState *g_port;
static int g_aborted;
static int g_mounted = 1;
static uint8_t g_gate_cfg[64];
static uint32_t g_gate_cfg_len;
static int g_gate_cfg_present;
static uint32_t g_gate_cfg_pos;
static uint8_t g_hif[256];
static uint32_t g_hif_len;
static uint32_t g_hif_pos;
static uint32_t g_hif_opens;

static uint64_t g_stock_ptrs[Z63_FONT_TABLE_ENTRIES];
static uint32_t g_stock_sizes[Z63_FONT_TABLE_ENTRIES];
static uint64_t g_ptrs_slot;
static uint64_t g_sizes_slot;
static struct z63_font_cache g_font_cache;

static FxNativePage g_setup_page;
static FxNativeDescriptor g_stock_desc;
static uint8_t g_stock_header[340];
static FxNativeRow g_stock_rows[50];
static uintptr_t g_stock_events[50];
static FxNativeEvent g_stock_nav[56];
static FxNativePage g_video_page;
static FxNativeDescriptor g_video_desc;
static uint8_t g_video_header[340];
static FxNativeRow g_video_rows[FX_Z63_VIDEO_STOCK_ROWS];
static uintptr_t g_video_events[FX_Z63_VIDEO_STOCK_ROWS];
static FxNativeEvent g_video_nav[FX_Z63_MENU_HANDLER_EVENTS];
static uintptr_t g_video_callbacks[5] = {1u, 1u, 1u, 1u, 1u};
static FxNativePage g_monitor_page;
static FxNativeDescriptor g_monitor_desc;
static uint8_t g_monitor_header[340];
static FxNativeRow g_monitor_rows[FX_Z63_MONITOR_STOCK_ROWS];
static uintptr_t g_monitor_events[FX_Z63_MONITOR_STOCK_ROWS];
static FxNativeEvent g_monitor_nav[FX_Z63_MENU_HANDLER_EVENTS];
static FxNativeEvent g_monitor_row29[23];
static uintptr_t g_monitor_callbacks[5] = {1u, 1u, 1u, 1u, 1u};
static uint8_t g_stock_fonts[3285];
static uint8_t g_stock_attr_lang1[3285];
static uintptr_t g_stock_attrs[29];
static _Atomic uintptr_t g_font_root;
static _Atomic uintptr_t g_attr_root;
static z63_assets_backend_t g_backend;

static uint32_t g_log_words[4];
static uint32_t g_prores_restore_calls;
static uint32_t g_video_settings[2];
uint8_t fx_test_z63_va_index;
uint32_t fx_test_z63_va_variant;
uint8_t fx_test_z63_va_cache_byte;
static uint32_t g_row_state_calls, g_row_state_last;
static uint32_t g_row_value_calls;
static uint32_t g_offset_calls, g_offset_group, g_offset_value;
static uint32_t g_addable_calls, g_addable_code;
uint32_t fx_test_z63_file_type = 0u;

/* Satisfy port.c / menu.c / resources.c / fenestra_gate.c externs. */
int fx_card_port_boot_aborted(void) { return g_aborted; }
int fx_card_port_card_mounted(void) { return g_mounted; }
int fx_card_port_attachment_ready(void) { return 1; }
int fx_z63_port_admits_modules(void) { return g_mounted && !g_aborted; }
void fx_card_port_notify_shutdown(void) { g_aborted = 1; }
FxResult fx_card_port_close_start_window(void) { return FX_OK; }
uint64_t fx_z63_bootstrap_dispatch(void *m, uint32_t s) { (void)m; (void)s; return 0u; }
uintptr_t fx_card_port_state_get(void) { return (uintptr_t)g_port; }
uintptr_t fx_card_port_state_publish(uintptr_t c) { if (!g_port) g_port = (FxZ63PortState *)c; return (uintptr_t)g_port; }
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) { (void)ctx; return calloc(1u, bytes ? bytes : 1u); }
void fx_card_boot_release(void *ctx, void *p) { (void)ctx; free(p); }
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return 100u; }
FxResult fx_card_boot_wait_ms(void *ctx, uint32_t ms) { (void)ctx; (void)ms; return FX_OK; }
uint64_t fx_z63_wav_stock_play(uint64_t a0, uint64_t a1, uint64_t a2,
                               uint64_t a3, uint64_t a4, uint64_t a5,
                               uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return 1u;
}
int fx_test_z63_wav_read(uint32_t preset, uint8_t *buffer, uint32_t capacity,
                         uint32_t *out_bytes) {
    (void)preset; (void)buffer; (void)capacity; (void)out_bytes;
    return 0;
}
uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *out) {
    if (!out) return 0u;
    if (key == FX_Z63_NLOG_NR_LEVEL_KEY) { *out = g_video_settings[0]; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { *out = g_video_settings[1]; return 1u; }
    return 0u;
}
uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value) {
    if (key == FX_Z63_NLOG_NR_LEVEL_KEY) { g_video_settings[0] = value & 3u; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { g_video_settings[1] = value & 1u; return 1u; }
    return 0u;
}
uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key) {
    return (key == FX_Z63_NLOG_NR_TONE_H265 || key == FX_Z63_NLOG_NR_TONE_PRORES) ? 2u : 0u;
}
uint32_t fx_z63_nlog_nr_stock_level(uint32_t key) {
    (void)key;
    return g_video_settings[0];
}

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx; (void)mode;
    if (!path) return -1;
    if (strcmp(path, "A:\\FENESTRA\\GATE.CFG") == 0) {
        if (!g_gate_cfg_present) return -1;
        g_gate_cfg_pos = 0u;
        return 11;
    }
    if (strcmp(path, Z63_ASSETS_FONT_PATH) == 0) {
        ++g_hif_opens;
        g_hif_pos = 0u;
        return 12;
    }
    return -1;
}

uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buf, uint32_t len, uint32_t *actual) {
    (void)ctx;
    if (fd == 11) {
        uint32_t avail = g_gate_cfg_pos < g_gate_cfg_len ? g_gate_cfg_len - g_gate_cfg_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        if (n) memcpy(buf, g_gate_cfg + g_gate_cfg_pos, n);
        g_gate_cfg_pos += n;
        if (actual) *actual = n;
        return 0u;
    }
    if (fd == 12) {
        uint32_t avail = g_hif_pos < g_hif_len ? g_hif_len - g_hif_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        if (n) memcpy(buf, g_hif + g_hif_pos, n);
        g_hif_pos += n;
        if (actual) *actual = n;
        return 0u;
    }
    return 1u;
}

uint32_t fx_card_boot_close(void *ctx, int32_t fd) {
    (void)ctx; (void)fd;
    return 0u;
}

/* Native-module services (module_api.c) and the startup journal are outside
 * this fixture: no module registers rows or patches, and the settings toggle
 * is not exercised here. */
#include "module_api.h"
uint32_t fx_z63_journal_native_remove(const char *path) { (void)path; return 0u; }
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to) { (void)from; (void)to; return 0u; }
FxResult fx_z63_startup_settings_request(FxZ63PortState *state, uint32_t command) {
    (void)state; (void)command; return FX_STATE;
}
int64_t fx_z63_code_patch(uint64_t owner, uint64_t address, const uint32_t *words, uint64_t count,
                          const uint32_t *expected, uint64_t flags) {
    (void)owner; (void)address; (void)words; (void)count; (void)expected; (void)flags; return FX_CAPABILITY;
}
int64_t fx_z63_code_release(uint64_t owner) { (void)owner; return FX_OK; }
int64_t fx_z63_module_rows(uint64_t owner, FxZ63ModuleRows *rows) { (void)owner; (void)rows; return FX_CAPABILITY; }
uint64_t fx_z63_ui_ready(void) { return 0u; }
void fx_z63_ui_set_ready(void) {}
uint32_t fx_z63_module_owners(uint32_t first[FX_Z63_MODULE_ROW_OWNERS], uint32_t count[FX_Z63_MODULE_ROW_OWNERS]) {
    (void)first; (void)count; return 0u;
}
int fx_z63_module_title(uint32_t k, uint16_t *out, uint32_t chars) { (void)k; (void)out; (void)chars; return 0; }
uint32_t fx_z63_module_rows_generation(void) { return 0u; }
int fx_z63_module_row_text(uint32_t row, uint16_t *out, uint32_t chars) { (void)row; (void)out; (void)chars; return 0; }
void fx_z63_module_row_press(uint32_t row) { (void)row; }

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attr) {
    (void)flags; (void)attr;
    if (path && strcmp(path, "A:\\FENESTRA\\GATE.CFG") == 0) {
        g_gate_cfg_len = 0u;
        g_gate_cfg_pos = 0u;
        return 21;
    }
    return -1;
}

uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg) {
    (void)arg;
    if (fd != 21 || bytes > sizeof(g_gate_cfg)) return 1u;
    memcpy(g_gate_cfg, data, bytes);
    g_gate_cfg_len = bytes;
    g_gate_cfg_present = 1;
    if (done) *done = bytes;
    return 0u;
}

/* Stubs for other Port modules not under menu/gate test. */
FxResult fx_z63_startup_inspect(FxZ63PortState *p) { (void)p; return FX_OK; }
void fx_z63_startup_activate(FxZ63PortState *p) { (void)p; }
void fx_z63_startup_settings_start(FxZ63PortState *p) { (void)p; }
void fx_z63_startup_stop(FxZ63PortState *p) { (void)p; }
void fx_z63_record_session_init(FxZ63RecordSession *r) { memset(r, 0, sizeof(*r)); }
void fx_z63_nraw_init(FxZ63Nraw *n) { memset(n, 0, sizeof(*n)); }
int fx_z63_r3d_ne_state(void) { return FX_Z63_R3D_STOCK; }
FxResult fx_z63_prores_restore(FxZ63PortState *p, uint32_t m) { (void)m; ++g_prores_restore_calls; if (p) p->prores_captured = 0u; return FX_OK; }
int fx_z63_prores_read(FxZ63PortState *p, uint32_t *v, uint32_t *r, uint32_t *w,
                       uint32_t movie, int admitted) {
    (void)p;
    if (v) *v = 0u;
    if (r) *r = 1u;
    if (w) *w = movie == 0u && admitted ? 1u : 0u;
    return 1;
}
FxResult fx_z63_prores_apply(FxZ63PortState *p, uint32_t v, uint32_t m, int a) {
    (void)p; (void)v; (void)m; (void)a;
    return FX_OK;
}
void fx_z63_imenu_prepare(FxZ63PortState *p) { (void)p; }
FxResult fx_z63_video_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
FxResult fx_z63_photo_color(uint32_t o, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)q; (void)a; return FX_OK; }
FxResult fx_z63_record_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
FxResult fx_z63_nraw_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
uint32_t fx_z63_raw_setting_get(uint32_t k) { (void)k; return 0u; }
int fx_test_z63_photo_preimage_ok = 1;
uint32_t fx_z63_photo_setting_get(uint32_t k) {
    return k == UINT32_C(0x00002026) ? 0u : 0u;
}
uint32_t fx_z63_photo_setting_set(uint32_t k, uint32_t v) {
    (void)k; (void)v;
    return 1u;
}
uint32_t fx_z63_photo_ui_find(FxNativePage *p, uint32_t item) {
    (void)p; (void)item; return 0u;
}
uint32_t fx_z63_photo_ui_select(FxNativePage *p, uint32_t i, uint32_t v) {
    (void)p; (void)i; (void)v; return 0u;
}
uint32_t fx_z63_photo_ui_state(void) { return 0u; }
uint32_t fx_z63_photo_ui_item(FxNativePage *p, uint32_t item) {
    (void)p; (void)item; return 0u;
}
uint32_t fx_z63_photo_ui_focus(FxNativePage *p, uint32_t item, uint32_t v) {
    (void)p; (void)item; (void)v; return 0u;
}
uint32_t fx_z63_photo_ui_stock_enter(FxNativePage *p) {
    (void)p; return 0u;
}
uint32_t fx_z63_raw_index_get(void) { return 0u; }
void fx_z63_raw_index_set(uint32_t i) { (void)i; }
void fx_z63_ptp_init(FxPtp *ptp) {
    static const FxPtpIdentity id = {201u, 0u, 1u, "Nikon Z6III", "C 2.01", 0, 0, 0};
    if (ptp) fx_ptp_init_target(ptp, &id);
}
void fx_z63_ptp_probe(FxZ63PortState *state) {
    if (state) {
        atomic_store_explicit(&state->ptp_ready, 1u, memory_order_release);
        fx_z63_debug_set_preimage(state, 1);
    }
}
void fx_z63_ptp_poll(void) {}
int fx_z63_ptp_ready(void) {
    return g_port && atomic_load_explicit(&g_port->ptp_ready, memory_order_acquire) &&
           (!atomic_load_explicit(&g_port->fenestra_gate_enforced, memory_order_acquire) ||
            atomic_load_explicit(&g_port->fenestra_master_on, memory_order_acquire));
}
int fx_z63_worker_snapshot(const FxZ63ModuleWorker *w, FxZ63DebugModule *out) {
    (void)w; (void)out;
    return 0;
}
int fx_z63_raw_preimage(int w) { (void)w; return 1; }
uint32_t fx_test_z63_movie_state = 0u;
FxZ63RecordSession *fx_z63_record_session_state(void) { return g_port ? &g_port->record : 0; }

FxNativePage *fx_z63_menu_page(uint32_t, uint32_t);
void fx_z63_menu_text(int32_t, int32_t, const uint16_t **, uint32_t *);
int fx_z63_menu_font(int32_t, int32_t);

FxResult fx_native_hook_page(FxPlatformOwner *owner, uint8_t *p, FxHookCell *c, uint32_t *retained) {
    (void)owner; (void)p; (void)c; *retained = 0u; return FX_CAPABILITY;
}
FxNativePage *fx_z63_page_original(uint32_t g, uint32_t id) {
    (void)g;
    if ((id & 0xffffu) == 0x010au) return &g_video_page;
    if ((id & 0xffffu) == 0x0193u) return &g_monitor_page;
    return &g_setup_page;
}
void fx_z63_text_original(int32_t l, int32_t id, const uint16_t **t, uint32_t *b) { (void)l; (void)id; static const uint16_t s[] = u"stock"; *t = s; *b = 10u; }
int fx_z63_font_original(int32_t l, int32_t id) { (void)l; (void)id; return 1; }
uint64_t fx_z63_navigate_original(uint32_t p) { (void)p; return 0u; }
uint32_t fx_z63_af_overlay_stock_context(uint32_t f, void *o) { (void)f; (void)o; return 0u; }
uint32_t fx_z63_af_overlay_stock_setting_get(uint32_t k) { (void)k; return 0u; }

FxNativePage *fx_test_z63_setup_page(void) { return &g_setup_page; }
uintptr_t fx_test_z63_stock_descriptor(void) { return (uintptr_t)&g_stock_desc; }
const FxNativeEvent *fx_test_z63_stock_navigation(void) { return g_stock_nav; }
_Atomic uintptr_t *fx_test_z63_font_root(void) { return &g_font_root; }
_Atomic uintptr_t *fx_test_z63_attribute_root(void) { return &g_attr_root; }
const FxNativePage *fx_test_z63_video_page(void) { return &g_video_page; }
const FxNativeDescriptor *fx_test_z63_video_descriptor(void) { return &g_video_desc; }
const FxNativePage *fx_test_z63_monitor_page(void) { return &g_monitor_page; }
const FxNativeDescriptor *fx_test_z63_monitor_descriptor(void) { return &g_monitor_desc; }
const FxNativeEvent *fx_test_z63_monitor_row29_events(void) { return g_monitor_row29; }

uint64_t fx_z63_bl_stock_row_state(uint64_t window, uint32_t index, uint32_t state) {
    (void)window; (void)index;
    ++g_row_state_calls; g_row_state_last = state; return 0u;
}
void *fx_z63_bl_stock_row_value(uint64_t window, uint32_t id, uint32_t widget) {
    (void)window; (void)id; (void)widget;
    ++g_row_value_calls; return (void *)(uintptr_t)0x55u;
}
void fx_z63_bl_stock_cs_offset(uint32_t group, uint32_t offset) {
    ++g_offset_calls; g_offset_group = group; g_offset_value = offset;
}
uint32_t fx_z63_bl_stock_addable(uint32_t code) {
    ++g_addable_calls; g_addable_code = code; return 1u;
}
uint64_t fx_z63_bl_menu_row_show(uint64_t, uint32_t, uint32_t);
void *fx_z63_bl_menu_row_value(uint64_t, uint32_t, uint32_t);
void fx_z63_bl_menu_offset(uint32_t, uint32_t);
uint32_t fx_z63_bl_menu_addable(uint32_t);

static uint32_t mock_log_read32(void *ctx, uint64_t va) {
    (void)ctx;
    if (va == Z63_VA_LOG3G10_TONE_SITE + 0u) return 0x7100091Fu;
    if (va == Z63_VA_LOG3G10_TONE_SITE + 4u) return 0x9A890179u;
    if (va == Z63_VA_LOG3G10_MAP_ENTRY)      return 0x12003C08u;
    if (va == Z63_VA_LOG3G10_TPL_SITE + 0u)  return 0x7107D41Fu;
    if (va == Z63_VA_LOG3G10_TPL_SITE + 4u)  return 0x540000A1u;
    if (va == Z63_VA_LOG3G10_E4084_ENTRY)    return 0x12003C08u;
    if (va == Z63_VA_LOG3G10_E2BE8_ENTRY)    return 0x12003C08u;
    if (va == Z63_VA_LOG3G10_CURVE_ENTRY)    return 0xA9BD5FFEu;
    if (va == Z63_VA_LOG3G10_COLR_LEN)       return 0xB40000E0u;
    if (va == Z63_VA_LOG3G10_COLR_PAY)       return 0xF81E0FFEu;
    return 0u;
}
static int mock_log_patch32(void *ctx, uint64_t va, uint32_t v) { (void)ctx; (void)va; (void)v; return 0; }
static int mock_log_patch_block(void *ctx, uint64_t va, const void *d, uint32_t l) { (void)ctx; (void)va; (void)d; (void)l; return 0; }
static int mock_log_writable(void *ctx, uint64_t va, uint32_t l) { (void)ctx; (void)va; (void)l; return 0; }

static int host_font_open(void *ctx, const char *path) { return fx_card_boot_open(ctx, path, 0u); }
static int64_t host_font_seek_end(void *ctx, int fd) { (void)ctx; return fd == 12 ? (int64_t)g_hif_len : -1; }
static int host_font_seek_set(void *ctx, int fd, uint32_t off) { (void)ctx; if (fd != 12) return -1; g_hif_pos = off; return 0; }
static int host_font_read(void *ctx, int fd, void *buf, uint32_t len) { uint32_t got = 0u; if (fx_card_boot_read_native(ctx, fd, buf, len, &got) != 0u) return -1; return (int)got; }
static void host_font_close(void *ctx, int fd) { (void)fx_card_boot_close(ctx, fd); }
static void *host_font_alloc(void *ctx, uint32_t bytes) { return fx_card_boot_allocate(ctx, bytes); }
static void host_font_free(void *ctx, void *p) { fx_card_boot_release(ctx, p); }

void fx_test_z63_assets_backend(z63_assets_backend_t *b) {
    memset(b, 0, sizeof(*b));
    b->log.read32 = mock_log_read32;
    b->log.patch32 = mock_log_patch32;
    b->log.patch_block = mock_log_patch_block;
    b->log.writable = mock_log_writable;
    b->font.ptrs_slot = &g_ptrs_slot;
    b->font.sizes_slot = &g_sizes_slot;
    b->font.stock_ptrs_va = (uint64_t)(uintptr_t)g_stock_ptrs;
    b->font.stock_sizes_va = (uint64_t)(uintptr_t)g_stock_sizes;
    b->font.cache = &g_font_cache;
    b->font.fs_open = host_font_open;
    b->font.fs_seek_end = host_font_seek_end;
    b->font.fs_seek_set = host_font_seek_set;
    b->font.fs_read = host_font_read;
    b->font.fs_close = host_font_close;
    b->font.alloc_persist = host_font_alloc;
    b->font.free_persist = host_font_free;
    (void)g_backend;
    (void)g_log_words;
}

static void build_valid_hif(void) {
    memset(g_hif, 0, 160u);
    g_hif[0] = 'h'; g_hif[1] = 'i'; g_hif[2] = 'f'; g_hif[3] = 1u;
    g_hif[0x28] = 52u; g_hif[0x2c] = 68u; g_hif[0x30] = 100u;
    g_hif[52] = 2u; g_hif[68] = 1u; g_hif[76] = 1u;
    g_hif_len = 160u;
}

static void init_stock_menu_fixture(void) {
    g_video_settings[0] = 1u;
    g_video_settings[1] = 0u;
    memset(&g_setup_page, 0, sizeof(g_setup_page));
    memset(&g_stock_desc, 0, sizeof(g_stock_desc));
    memset(g_stock_rows, 0, sizeof(g_stock_rows));
    memset(g_stock_events, 0, sizeof(g_stock_events));
    memset(g_stock_nav, 0, sizeof(g_stock_nav));
    memset(&g_video_page, 0, sizeof(g_video_page));
    memset(&g_video_desc, 0, sizeof(g_video_desc));
    memset(g_video_header, 0, sizeof(g_video_header));
    memset(g_video_rows, 0, sizeof(g_video_rows));
    memset(g_video_events, 0, sizeof(g_video_events));
    memset(g_video_nav, 0, sizeof(g_video_nav));
    g_row_state_calls = g_row_state_last = 0u;
    g_row_value_calls = 0u;
    g_offset_calls = g_offset_group = g_offset_value = 0u;
    g_addable_calls = g_addable_code = 0u;
    g_stock_rows[47].word[0] = 912u;
    g_stock_nav[0].event = 0x2b3u;
    g_stock_nav[1].event = 0x2abu;
    g_stock_nav[55].event = 0x3f2u;
    g_stock_desc.count = 50u;
    g_stock_desc.header = (uintptr_t)g_stock_header;
    g_stock_desc.rows = (uintptr_t)g_stock_rows;
    g_stock_desc.events = (uintptr_t)g_stock_events;
    g_setup_page.identity = (690u << 16) | 2u;
    g_setup_page.descriptor = (uintptr_t)&g_stock_desc;
    for (uint32_t i = 0u; i < 29u; ++i) g_stock_attrs[i] = (uintptr_t)g_stock_attr_lang1;
    atomic_store(&g_font_root, (uintptr_t)g_stock_fonts);
    atomic_store(&g_attr_root, (uintptr_t)g_stock_attrs);

    g_video_rows[9].word[6] = FX_Z63_VIDEO_NRAW_STOCK_ROW_ID;
    g_video_rows[10].word[0] = 0x123u;
    g_video_rows[19].word[6] = FX_Z63_VIDEO_ISO_STOCK_ROW_ID;
    g_video_nav[0].event = 0x2b3u;
    g_video_nav[FX_Z63_MENU_HANDLER_EVENTS - 1u].event = 0x3f2u;
    g_video_events[9] = (uintptr_t)g_video_nav;
    g_video_events[10] = 0xabcdu;
    g_video_events[19] = (uintptr_t)g_video_nav;
    g_video_desc.flags = UINT32_C(0x80001003);
    g_video_desc.header = (uintptr_t)g_video_header;
    g_video_desc.rows = (uintptr_t)g_video_rows;
    g_video_desc.events = (uintptr_t)g_video_events;
    g_video_desc.count = FX_Z63_VIDEO_STOCK_ROWS;
    g_video_page.identity = UINT32_C(0x010a0002);
    g_video_page.descriptor = (uintptr_t)&g_video_desc;
    g_video_page.callbacks = (uintptr_t)g_video_callbacks;

    memset(&g_monitor_page, 0, sizeof(g_monitor_page));
    memset(&g_monitor_desc, 0, sizeof(g_monitor_desc));
    memset(g_monitor_header, 0, sizeof(g_monitor_header));
    memset(g_monitor_rows, 0, sizeof(g_monitor_rows));
    memset(g_monitor_events, 0, sizeof(g_monitor_events));
    memset(g_monitor_nav, 0, sizeof(g_monitor_nav));
    memset(g_monitor_row29, 0, sizeof(g_monitor_row29));
    g_monitor_nav[0].event = 0x2ccu;
    g_monitor_nav[FX_Z63_MENU_HANDLER_EVENTS - 1u].event = 0x3f2u;
    g_monitor_rows[FX_Z63_MONITOR_VIEW_ASSIST_ROW].word[6] = FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID;
    g_monitor_events[FX_Z63_MONITOR_VIEW_ASSIST_ROW] = (uintptr_t)g_monitor_nav;
    g_monitor_rows[29].word[0] = 0x448u;
    g_monitor_rows[29].word[2] = 0x448u;
    g_monitor_rows[29].word[4] = 0x101840u;
    g_monitor_rows[29].word[6] = 0x3487u;
    g_monitor_events[29] = (uintptr_t)g_monitor_row29;
    static const uint64_t select_events[4] = {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu};
    for (uint32_t i = 0u; i < 4u; ++i) {
        g_monitor_row29[i].event = select_events[i];
        g_monitor_row29[i].callback = 0x403c2c5cu;
        g_monitor_row29[i].condition = 0u;
        g_monitor_row29[i].next = 0x1bfu;
    }
    g_monitor_row29[12].event = 0x2aeu;
    g_monitor_row29[12].callback = 0x403c2cecu;
    g_monitor_row29[12].condition = 0x403c2d68u;
    g_monitor_row29[12].next = 0x712u;
    g_monitor_row29[22].event = 0x3f2u;
    g_monitor_row29[22].next = 0x712u;
    g_monitor_desc.flags = UINT32_C(0x80001200);
    g_monitor_desc.header = (uintptr_t)g_monitor_header;
    g_monitor_desc.rows = (uintptr_t)g_monitor_rows;
    g_monitor_desc.events = (uintptr_t)g_monitor_events;
    g_monitor_desc.count = FX_Z63_MONITOR_STOCK_ROWS;
    g_monitor_page.identity = UINT32_C(0x01930002);
    g_monitor_page.descriptor = (uintptr_t)&g_monitor_desc;
    g_monitor_page.callbacks = (uintptr_t)g_monitor_callbacks;

    for (uint32_t i = 0u; i < Z63_FONT_TABLE_ENTRIES; ++i) {
        g_stock_ptrs[i] = UINT64_C(0x100000) + (uint64_t)i * 0x1000u;
        g_stock_sizes[i] = 0x800u + i;
    }
    g_ptrs_slot = (uint64_t)(uintptr_t)g_stock_ptrs;
    g_sizes_slot = (uint64_t)(uintptr_t)g_stock_sizes;
    memset(&g_font_cache, 0, sizeof(g_font_cache));
    build_valid_hif();
}

static int u16_eq(const uint16_t *a, const uint16_t *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static int u16_contains(const uint16_t *text, const uint16_t *needle) {
    if (!text || !needle || !*needle) return 0;
    for (uint32_t i = 0u; text[i]; ++i) {
        uint32_t j = 0u;
        while (needle[j] && text[i + j] == needle[j]) ++j;
        if (!needle[j]) return 1;
    }
    return 0;
}

static uint32_t fixture_crc32(const uint8_t *data, uint32_t bytes) {
    uint32_t crc = UINT32_C(0xffffffff);
    for (uint32_t i = 0u; i < bytes; ++i) {
        crc ^= data[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static uint32_t (*row_select_cb(FxNativeMenu *menu, uint32_t row))(void *) {
    return (uint32_t (*)(void *))(uintptr_t)menu->handlers[row][0].callback;
}

static const FxNamedBinding *find_binding(const FxPlatform *platform, const char *name) {
    for (uint32_t i = 0u; i < platform->count; ++i) {
        if (strcmp(platform->bindings[i].name, name) == 0) {
            return &platform->bindings[i];
        }
    }
    return 0;
}

static uint32_t category_row(FxNativeMenu *menu, const uint16_t *needle) {
    for (uint32_t i = 0u; i < menu->descriptor.count; ++i) {
        const uint16_t *text = 0;
        uint32_t bytes = 0u;
        fx_z63_menu_text(1, (int32_t)menu->rows[i].word[0], &text, &bytes);
        if (u16_contains(text, needle)) return i;
    }
    return 0xffffffffu;
}

int main(void) {
    init_stock_menu_fixture();
    FxZ63PortState state1;
    memset(&state1, 0, sizeof(state1));
    g_port = &state1;
    g_gate_cfg_present = 0;
    g_hif_opens = 0u;

    /* 1. First boot defaults master ON, enables ZH_CN.HIF, projects Setup rows. */
    assert(fx_z63_fenestra_gate_boot(&state1) == Z63_GATE_OK);
    assert(state1.fenestra_master_on == 1u);
    assert(fx_z63_item51_master(&state1.item51) == 1);
    assert(fx_z63_item51_select_desqueeze(&state1, FX_Z63_DESQ_150) == 1);
    assert(fx_z63_item51_desq_ratio(&state1) == FX_Z63_DESQ_150);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.nlog_nr") == 1);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.log_type") == 1);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.view_assist") == 1);
    assert(fx_z63_nlog_nr_apply(&state1, FX_Z63_NLOG_NR_NORMAL) == 0);
    assert(g_video_settings[0] == FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_item51_select_log_type(&state1, FX_Z63_LOG_LOG3G10) == 1);
    assert(fx_z63_item51_apply_view_assist(&state1, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(state1.font_active == 1u);
    assert(state1.fenestra_adapter.font_armed == 1);
    assert(g_hif_opens == 1u);
    assert(g_gate_cfg_present == 1);
    fx_z63_menu_install(&state1);
    assert(state1.menu != 0u);

    FxNativePage *fen_page = fx_z63_menu_page(2u, 0x7000u);
    assert(fen_page != &g_setup_page);
    FxNativeDescriptor *fen_desc = (FxNativeDescriptor *)(uintptr_t)fen_page->descriptor;
    assert(fen_desc->count == 9u); /* Switch, Status, 4 categories, External modules, Restore, Back */
    const uint16_t *txt = 0;
    uint32_t txt_bytes = 0u;
    FxNativeRow *fen_rows = (FxNativeRow *)(uintptr_t)fen_desc->rows;
    fx_z63_menu_text(1, (int32_t)fen_rows[2].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"照片功能 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[3].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"视频功能 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[4].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"对焦与模型 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[5].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"系统与调试 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[6].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"外部模块 >"));

    FxNativePage *photo_page = fx_z63_menu_page(2u, 0x7014u);
    FxNativePage *video_cat_page = fx_z63_menu_page(2u, 0x7015u);
    FxNativePage *focus_page = fx_z63_menu_page(2u, 0x7016u);
    FxNativePage *system_page = fx_z63_menu_page(2u, 0x7017u);
    assert(photo_page && photo_page != &g_setup_page);
    assert(video_cat_page && video_cat_page != &g_setup_page);
    assert(focus_page && focus_page != &g_setup_page);
    assert(system_page && system_page != &g_setup_page);
    assert(((FxNativeDescriptor *)(uintptr_t)photo_page->descriptor)->count == 7u);
    assert(((FxNativeDescriptor *)(uintptr_t)video_cat_page->descriptor)->count == 12u);
    assert(((FxNativeDescriptor *)(uintptr_t)focus_page->descriptor)->count == 3u);
    assert(((FxNativeDescriptor *)(uintptr_t)system_page->descriptor)->count == 7u);

    FxNativeDescriptor *setup_desc = (FxNativeDescriptor *)(uintptr_t)g_setup_page.descriptor;
    assert(setup_desc->count == 53u); /* 1 Fenestra + 50 stock + 2 Setup ext rows */
    assert(fx_z63_menu_font(1, 3285) == Z63_FONT_FID_ZH_CN);
    assert(fx_z63_menu_font(1, (int32_t)((const FxNativeRow *)setup_desc->rows)[51].word[0]) == Z63_FONT_FID_ZH_CN);

    fx_z63_menu_text(1, 3286, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Fenestra 总开关: 开启"));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(u16_eq(txt, u"状态: 已启用 25/25 · MiSans"));
    fx_z63_menu_text(1, 3288, &txt, &txt_bytes);
    assert(u16_eq(txt, u"恢复默认设置"));
    fx_z63_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &txt, &txt_bytes);
    assert(u16_eq(txt, u"单点 AF 主体叠加: 关闭"));
    fx_z63_menu_text(1, 3338, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 类型: Log3G10"));
    fx_z63_menu_text(1, 3339, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 类型"));
    fx_z63_menu_text(1, 3340, &txt, &txt_bytes);
    assert(u16_eq(txt, u"高 ISO 降噪"));
    fx_z63_menu_text(1, 3341, &txt, &txt_bytes);
    assert(u16_eq(txt, u"View Assist"));
    fx_z63_menu_text(1, 3343, &txt, &txt_bytes);
    assert(u16_eq(txt, u"S-Log3"));
    fx_z63_menu_text(1, 3345, &txt, &txt_bytes);
    assert(u16_eq(txt, u"高"));
    fx_z63_menu_text(1, 3346, &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 标准"));
    fx_z63_menu_text(1, 3350, &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 开启"));

    /* Native Video page & row labels 3290-3292, 3338 must resolve even when Setup descriptor is inactive! */
    uintptr_t saved_setup_desc = g_setup_page.descriptor;
    g_setup_page.descriptor = (uintptr_t)&g_stock_desc;
    FxNativePage *vid_page = fx_z63_menu_page(2u, 0x010au);
    assert(vid_page && vid_page != &g_video_page);
    const FxNativeDescriptor *vid_desc = (const FxNativeDescriptor *)(uintptr_t)vid_page->descriptor;
    assert(vid_desc->count == FX_Z63_VIDEO_ROWS);
    const FxNativeRow *vrows = (const FxNativeRow *)(uintptr_t)vid_desc->rows;
    assert(vrows[9].word[0] == 3291u && vrows[10].word[0] == 3290u &&
           vrows[11].word[0] == 3292u && vrows[12].word[0] == 3293u &&
           vrows[13].word[0] == 3338u);
    for (uint32_t r = 9u; r <= 13u; ++r) {
        assert((vrows[r].word[4] & UINT32_C(0x221d)) == 0u);
        assert((vrows[r].word[4] & UINT32_C(0x40)) == UINT32_C(0x40));
        assert(vrows[r].word[5] == 0xffffu);
    }
    fx_z63_menu_text(1, (int32_t)vrows[9].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"N-RAW 画质: 高画质"));
    assert(fx_z63_menu_font(1, (int32_t)vrows[9].word[0]) == Z63_FONT_FID_ZH_CN);
    fx_z63_menu_text(1, (int32_t)vrows[10].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"H.265 码率: 100%"));
    assert(fx_z63_menu_font(1, (int32_t)vrows[10].word[0]) == Z63_FONT_FID_ZH_CN);
    fx_z63_menu_text(1, (int32_t)vrows[11].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"变形反压缩: 1.50倍"));
    assert(fx_z63_menu_font(1, (int32_t)vrows[11].word[0]) == Z63_FONT_FID_ZH_CN);
    fx_z63_menu_text(1, (int32_t)vrows[12].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"ProRes 质量: HQ"));
    assert(fx_z63_menu_font(1, (int32_t)vrows[12].word[0]) == Z63_FONT_FID_ZH_CN);
    fx_z63_menu_text(1, (int32_t)vrows[13].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 类型: Log3G10"));
    assert(fx_z63_menu_font(1, (int32_t)vrows[13].word[0]) == Z63_FONT_FID_ZH_CN);
    FxNativePage *h265_opt_page = fx_z63_menu_page(2u, 0x7004u);
    assert(h265_opt_page != 0);
    fx_z63_menu_text(1, 3298, &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 100%"));
    g_setup_page.descriptor = saved_setup_desc;

    /* Per-feature switches: H.265 off hides its native row/option page and hook. */
    FxNativePage *video_page = fx_z63_menu_page(2u, 0x10au);
    assert(video_page && video_page != &g_video_page);
    FxNativeDescriptor *video_desc = (FxNativeDescriptor *)(uintptr_t)video_page->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_ROWS);
    FxNativeRow *video_rows = (FxNativeRow *)(uintptr_t)video_desc->rows;
    assert(video_rows[9].word[6] == 0x7f40u);
    assert(video_rows[10].word[6] == 0x7f41u);
    assert(video_rows[11].word[6] == 0x7f42u);
    assert(video_rows[12].word[6] == 0x7f43u);
    assert(video_rows[13].word[6] == 0x7f44u);
    FxNativeMenu *video_cat_menu = (FxNativeMenu *)video_cat_page;
    uint32_t h265_row = category_row(video_cat_menu, u"H.265 码率");
    assert(h265_row != 0xffffffffu);
    assert(row_select_cb(video_cat_menu, h265_row)(0) == 1u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "h265_quality") == 0);
    assert(fx_z63_item51_select_h265(&state1, Z63_H265_TIER_60) == 0);
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    video_desc = (FxNativeDescriptor *)(uintptr_t)fx_z63_menu_page(2u, 0x10au)->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_ROWS - 1u);
    video_rows = (FxNativeRow *)(uintptr_t)video_desc->rows;
    assert(video_rows[9].word[6] == 0x7f40u);
    assert(video_rows[10].word[6] == 0x7f42u);
    fx_z63_menu_text(1, (int32_t)video_cat_menu->rows[h265_row].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"H.265 码率: 关闭"));
    {
        FxZ63PortState state_mask;
        memset(&state_mask, 0, sizeof(state_mask));
        g_port = &state_mask;
        assert(fx_z63_fenestra_gate_boot(&state_mask) == Z63_GATE_OK);
        assert(state_mask.fenestra_master_on == 1u);
        assert(!z63_fenestra_adapter_feature_enabled(&state_mask.fenestra_adapter,
                                                     Z63_FEATURE_H265_QUALITY));
        assert(fx_z63_fenestra_feature_allowed(&state_mask, "h265_quality") == 0);
        assert(fx_z63_fenestra_feature_allowed(&state_mask, "nraw_tier") == 1);
        g_port = &state1;
    }
    assert(row_select_cb(video_cat_menu, h265_row)(0) == 1u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "h265_quality") == 1);
    assert(fx_z63_item51_select_h265(&state1, Z63_H265_TIER_60) == 1);
    assert(fx_z63_menu_page(2u, 0x7004u) != 0);
    video_desc = (FxNativeDescriptor *)(uintptr_t)fx_z63_menu_page(2u, 0x10au)->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_ROWS);

    /* Disabling all video features removes those rows and restores stock video page. */
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_TIER, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DESQUEEZE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NLOG_NR, 0) == Z63_GATE_OK);
    assert(fx_z63_menu_page(2u, 0x10au) == fx_z63_page_original(2u, 0x10au));
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    assert(fx_z63_menu_page(2u, 0x7005u) == 0);
    assert(fx_z63_menu_page(2u, 0x7006u) == 0);
    assert(fx_z63_menu_page(2u, 0x7007u) == 0);
    assert(fx_z63_menu_page(2u, 0x7009u) == 0);
    assert(fx_z63_menu_page(2u, 0x700au) == 0);
    assert(fx_z63_item51_select_nraw(&state1, FX_Z63_NRAW_BASIC) == 0);
    assert(fx_z63_item51_select_desqueeze(&state1, FX_Z63_DESQ_150) == 0);
    {
        const FxPlatform *platform = fx_z63_sdk_platform();
        const FxNamedBinding *desq = find_binding(platform, "camera.video.desqueeze");
        FxPlatformOwner owner = {0};
        uint64_t cookie = 0u;
        assert(desq != 0);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     desq, &owner, 1u, &cookie, 0, 0) == FX_CAPABILITY);
    }
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_TIER, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DESQUEEZE, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NLOG_NR, 1) == Z63_GATE_OK);
    assert(fx_z63_menu_page(2u, 0x10au) != fx_z63_page_original(2u, 0x10au));
    {
        const FxPlatform *platform = fx_z63_sdk_platform();
        const FxNamedBinding *desq = find_binding(platform, "camera.video.desqueeze");
        FxPlatformOwner owner = {0};
        uint64_t cookie = 0u;
        assert(desq != 0);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     desq, &owner, 2u, &cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_DETACH,
                                     desq, &owner, 2u, &cookie, 0, 0) == FX_OK);
    }

    /* Black-level stills switch lives in native Custom Settings > Shooting/display. */
    FxNativePage *custom = fx_z63_menu_page(2u, 0x193u);
    assert(custom != 0 && custom != &g_monitor_page);
    FxNativeDescriptor *custom_desc = (FxNativeDescriptor *)(uintptr_t)custom->descriptor;
    assert(custom_desc->count == 97u && custom_desc->rows != (uintptr_t)g_monitor_rows);
    const FxNativeRow *custom_rows = (const FxNativeRow *)(uintptr_t)custom_desc->rows;
    assert(custom_rows[29].word[6] == 0x3487u && custom_rows[29].word[0] != 0x448u &&
           (custom_rows[29].word[4] & UINT32_C(0x225d)) == UINT32_C(0x40) &&
           custom_rows[29].word[5] == 0xffffu);
    fx_z63_menu_text(1, (int32_t)custom_rows[29].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"静态照片黑电平: 关闭"));
    const FxNativeEvent *row29_events =
        (const FxNativeEvent *)((const uintptr_t *)(uintptr_t)custom_desc->events)[29];
    assert(row29_events[22].event == 0x3f2u);
    uint32_t opens = 0u;
    for (uint32_t i = 0u; i < 23u; ++i) {
        uint32_t event = (uint32_t)row29_events[i].event & 65535u;
        if (event == 0x2b3u || event == 0x2b8u || event == 0x2ccu || event == 0x2dbu) {
            assert(row29_events[i].next == 0x700cu);
            ++opens;
        }
    }
    assert(opens == 4u);
    FxNativePage *bl_option_page = fx_z63_menu_page(2u, 0x700cu);
    assert(bl_option_page != 0 && bl_option_page != custom);
    FxNativeDescriptor *bl_desc = (FxNativeDescriptor *)(uintptr_t)bl_option_page->descriptor;
    assert(bl_desc->count == 3u);
    const FxNativeRow *bl_rows = (const FxNativeRow *)(uintptr_t)bl_desc->rows;
    fx_z63_menu_text(1, (int32_t)bl_rows[0].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 关闭"));
    const FxNativeEvent *bl_events =
        (const FxNativeEvent *)((const uintptr_t *)(uintptr_t)bl_desc->events)[1];
    uint32_t (*pick_on)(void *) = (uint32_t (*)(void *))(uintptr_t)bl_events[0].callback;
    assert(pick_on(0) == 1u);
    assert(fx_z63_item51_blacklevel_stills(&state1) == 1u);
    fx_z63_menu_text(1, (int32_t)custom_rows[29].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"静态照片黑电平: 开启"));
    fx_z63_menu_text(1, (int32_t)bl_rows[0].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"关闭"));
    fx_z63_menu_text(1, (int32_t)bl_rows[1].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 开启"));
    g_row_state_calls = 0u;
    assert(fx_z63_bl_menu_row_show((uint64_t)(uintptr_t)custom, 29u, 1u) == 0u);
    assert(g_row_state_calls == 1u && g_row_state_last == 0u);
    g_row_value_calls = 0u;
    assert(fx_z63_bl_menu_row_value((uint64_t)(uintptr_t)custom, 0x3487u, 0x4dc0u) == 0);
    assert(g_row_value_calls == 0u);
    assert(fx_z63_bl_menu_row_value((uint64_t)(uintptr_t)custom, 0x1234u, 0x4dc0u) ==
           (void *)(uintptr_t)0x55u);
    assert(g_row_value_calls == 1u);
    g_offset_calls = 0u;
    fx_z63_bl_menu_offset(3u, 2u);
    assert(g_offset_calls == 1u && g_offset_group == 3u && g_offset_value == 1u);
    fx_z63_bl_menu_offset(2u, 2u);
    assert(g_offset_calls == 2u && g_offset_group == 2u && g_offset_value == 2u);
    g_addable_calls = 0u;
    assert(fx_z63_bl_menu_addable(0x4033u) == 0u && g_addable_calls == 0u);
    assert(fx_z63_bl_menu_addable(0x4034u) == 1u && g_addable_calls == 1u);
    assert(g_addable_code == 0x4034u);

    /* Select Setup extension row 51 -> routed through adapter dispatch. */
    g_setup_page.selected = 51u;
    const FxNativeEvent *ext51_ev = (const FxNativeEvent *)((const uintptr_t *)setup_desc->events)[51];
    uint32_t (*ext_cb)(void *) = (uint32_t (*)(void *))(uintptr_t)ext51_ev[0].callback;
    assert(ext_cb(0) == 1u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "nraw_tier") == 1);
    FxServiceRequest asset_req = {.operation = FX_RESOURCE_CALL, .arg = {0u, 0u, Z63_ASSETS_GET, Z63_ASSETS_FONT}};
    FxServiceReply asset_rep = {0};
    assert(fx_z63_assets_resource(FX_RESOURCE_CALL, &asset_req, &asset_rep) == FX_OK);

    /* Arm debug bridge + PTP while Master Switch is ON. */
    fx_z63_ptp_init(&state1.ptp);
    fx_z63_debug_prepare(&state1);
    fx_z63_ptp_probe(&state1);
    FxPlatformOwner dbg_owner = {0};
    uint64_t dbg_cookie = 0u;
    FxServiceRequest dbg_req = {0};
    FxServiceReply dbg_rep = {0};
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_ENABLE;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    assert(fx_z63_ptp_ready() == 1);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DEBUG_BRIDGE, 0) == Z63_GATE_OK);
    assert(state1.debug.enabled == 0u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_CAPABILITY);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DEBUG_BRIDGE, 1) == Z63_GATE_OK);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.enabled == 1u);

    /* 2. Toggle Total Switch OFF -> hides Setup ext rows, rolls back features & font. */
    atomic_store(&state1.nraw.bound, 1u);
    atomic_store(&state1.nraw.tier, FX_Z63_NRAW_HIGH);
    atomic_store(&state1.record.bound, 1u);
    FxNativeMenu *fen_menu = (FxNativeMenu *)fen_page;
    assert(row_select_cb(fen_menu, 0u)(0) == 1u);
    assert(state1.fenestra_master_on == 0u);
    assert(fx_z63_item51_master(&state1.item51) == 0);
    assert(fx_z63_item51_desq_ratio(&state1) == FX_Z63_DESQ_OFF);
    assert(fx_z63_item51_blacklevel_stills(&state1) == 0u);
    assert(fx_z63_item51_select_desqueeze(&state1, FX_Z63_DESQ_200) == 0);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.nlog_nr") == 0);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.log_type") == 0);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.view_assist") == 0);
    uint32_t item_value = 0u;
    assert(fx_z63_item51_nlog_nr(&state1, &item_value) == 0);
    assert(fx_z63_item51_log_type(&state1, &item_value) == 0);
    assert(fx_z63_item51_view_assist(&state1, &item_value) == 0);
    assert(g_video_settings[0] == 1u);
    assert(g_video_settings[1] == 0u);
    assert(state1.font_active == 0u);
    assert(setup_desc->count == 51u); /* Extension rows hidden/removed */
    assert(atomic_load(&state1.nraw.bound) == 0u);
    assert(atomic_load(&state1.record.bound) == 0u);
    assert(g_prores_restore_calls >= 1u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "nraw_tier") == 0);
    assert(fx_z63_fenestra_feature_allowed(&state1, "zh_font") == 0);
    assert(fx_z63_assets_resource(FX_RESOURCE_CALL, &asset_req, &asset_rep) == FX_CAPABILITY);
    assert(state1.debug.enabled == 0u);
    assert(atomic_load(&state1.ptp.enabled) == 0u);
    assert(fx_z63_ptp_ready() == 0);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_POLL;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_CAPABILITY);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 43u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_CAPABILITY);
    assert(ext_cb(0) == 0u); /* Stale/hidden Setup ext dispatch fails closed */
    assert(fx_z63_menu_page(2u, 0x193u) == &g_monitor_page);
    assert(fx_z63_menu_page(2u, 0x700cu) == 0);
    g_row_state_calls = 0u;
    assert(fx_z63_bl_menu_row_show((uint64_t)(uintptr_t)&g_monitor_page, 29u, 1u) == 0u);
    assert(g_row_state_calls == 1u && g_row_state_last == 1u);
    g_row_value_calls = 0u;
    assert(fx_z63_bl_menu_row_value((uint64_t)(uintptr_t)&g_monitor_page,
                                    0x3487u, 0x4dc0u) == (void *)(uintptr_t)0x55u);
    assert(g_row_value_calls == 1u);
    g_addable_calls = 0u;
    assert(fx_z63_bl_menu_addable(0x4033u) == 1u && g_addable_calls == 1u);
    assert(fx_z63_menu_font(1, 3285) == 1); /* Reverted to stock font */
    fx_z63_menu_text(1, 3286, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Fenestra 总开关: 关闭"));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(u16_eq(txt, u"状态: 已关闭 (默认模式)"));
    assert(fx_z63_menu_page(2u, 0x010au) == &g_video_page);
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);

    /* 3. Reboot with saved OFF state -> stays off, never opens ZH_CN.HIF. */
    init_stock_menu_fixture();
    FxZ63PortState state2;
    memset(&state2, 0, sizeof(state2));
    g_port = &state2;
    uint32_t opens_before = g_hif_opens;
    assert(fx_z63_fenestra_gate_boot(&state2) == Z63_GATE_OK);
    assert(fx_z63_assets_font_boot(&state2) == Z63_FONT_ERR_NOT_ACTIVE);
    assert(g_hif_opens == opens_before);
    assert(state2.fenestra_master_on == 0u);
    assert(fx_z63_item51_master(&state2.item51) == 0);
    assert(fx_z63_item51_desq_ratio(&state2) == FX_Z63_DESQ_OFF);
    assert(state2.font_active == 0u);
    fx_z63_menu_install(&state2);
    setup_desc = (FxNativeDescriptor *)(uintptr_t)g_setup_page.descriptor;
    assert(setup_desc->count == 51u);

    /* 4. Turn ON then trigger Restore Factory -> resets saved settings & saves master OFF. */
    fen_menu = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7000u);
    assert(row_select_cb(fen_menu, 0u)(0) == 1u);
    assert(state2.fenestra_master_on == 1u);
    assert(state2.font_active == 1u);
    assert(setup_desc->count == 53u);
    atomic_store(&state2.nraw.tier, FX_Z63_NRAW_HIGH);
    state2.prores_grade = 3u;
    state2.record.cfg_lo = 0x1234u;
    assert(row_select_cb(fen_menu, 7u)(0) == 1u); /* Restore: row 6 is External modules */
    assert(state2.fenestra_master_on == 0u);
    assert(fx_z63_item51_master(&state2.item51) == 0);
    assert(fx_z63_item51_desq_ratio(&state2) == FX_Z63_DESQ_OFF);
    assert(state2.font_active == 0u);
    assert(setup_desc->count == 51u);
    assert(atomic_load(&state2.nraw.tier) == FX_Z63_NRAW_NONE);
    assert(state2.prores_grade == 0u);
    assert(state2.record.cfg_lo == 0u);

    /* 5. Direct Video page open before visiting Setup still installs menu & resolves row texts. */
    init_stock_menu_fixture();
    g_gate_cfg_present = 0;
    FxZ63PortState state3;
    memset(&state3, 0, sizeof(state3));
    g_port = &state3;
    assert(fx_z63_fenestra_gate_boot(&state3) == Z63_GATE_OK);
    FxNativePage *direct_vid = fx_z63_menu_page(2u, 0x010au);
    assert(direct_vid && direct_vid != &g_video_page);
    fx_z63_menu_text(1, 3291, &txt, &txt_bytes);
    assert(u16_eq(txt, u"N-RAW 画质: 高画质"));
    fx_z63_menu_text(1, 3290, &txt, &txt_bytes);
    assert(u16_eq(txt, u"H.265 码率: 100%"));
    fx_z63_menu_text(1, 3292, &txt, &txt_bytes);
    assert(u16_eq(txt, u"变形反压缩: 关闭"));

    /* 6. Legacy FXGT1 record migrates master and keeps all features enabled. */
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 16u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT1\0\0", 8u);
    uint32_t legacy_crc = fixture_crc32(g_gate_cfg, 12u);
    memcpy(g_gate_cfg + 12u, &legacy_crc, sizeof(legacy_crc));
    FxZ63PortState legacy;
    memset(&legacy, 0, sizeof(legacy));
    g_port = &legacy;
    assert(fx_z63_fenestra_gate_boot(&legacy) == Z63_GATE_OK);
    assert(legacy.fenestra_master_on == 0u);
    assert(fx_z63_fenestra_gate_set_master(&legacy, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "h265_quality") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "nraw_tier") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "desqueeze") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "debug_bridge") == 1);
    assert(g_gate_cfg_len == 20u && memcmp(g_gate_cfg, "FXGT2\0\0", 8u) == 0);

    printf("ALL C2.01 PORT FENESTRA GATE INTEGRATION TESTS PASSED!\n");
    return 0;
}
