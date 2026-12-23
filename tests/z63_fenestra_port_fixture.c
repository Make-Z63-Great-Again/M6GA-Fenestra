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
#include "fenestra_debug_control.h"
#include "ptp.h"
#include "resources.h"
#include "r3d_ne.h"
#include "sdk_services/z63_callbacks.h"
#include "sdk_services/z63_font.h"
#include "z63_fw_addrs.h"
#include "z63_feature_catalog.h"
#include "nlog_nr_runtime.h"
#include "view_assist_runtime.h"
#include "log_interlock.h"
#include "sdk_services/z63_menu_ids.h"
#include "sdk_services/z63_af_overlay.h"
#include "sdk_services/z63_plugin_text.h"
#include "sdk_services/z63_video_color.h"
#include "menu_layout.h"
#include "card_boot_native.h"
#include "save_diag.h"
#include "boot_package_cache.h"
#include "fenestra_boot_package.h"
#include "blacklevel_bridge.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int16_t fx_z63_desq_stock_inset(uint32_t output) { return output == 0u ? 2 : 0; }
uint64_t fx_z63_desq_stock_mode(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                                uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
void *fx_z63_desq_stock_pb_fit(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                               uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
int fx_z63_record_h265_active(void) { return 0; }
void *fx_z63_desq_stock_window(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                               uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
void *fx_z63_desq_stock_af(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                           uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
void *fx_z63_desq_stock_touch(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                              uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
void *fx_z63_desq_stock_lit(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                            uint64_t e, uint64_t f, uint64_t g, uint64_t h) {
    (void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;(void)h; return 0;
}
void *fx_z63_desq_stock_memcmp(void *a, const void *b, uint64_t c) {
    (void)a;(void)b;(void)c; return 0;
}
#include <string.h>
#include "video_native_menu.h"
#include "fenestra_z63_sdk.h"
#include "sdk_services/z63_menu_declare.h"
#include "sdk_services/z63_gate.h"

static FxZ63PortState *g_port;
static int g_aborted;
static int g_mounted = 1;
static uint8_t g_gate_cfg[64];
static uint32_t g_gate_cfg_len;
static int g_gate_cfg_present;
static uint32_t g_gate_cfg_pos;
static uint32_t g_gate_open_flags;
static int32_t g_gate_open_error;
static uint32_t g_gate_write_short;
static uint32_t g_gate_write_error;
static uint32_t g_gate_close_error;

static void fixture_install_blacklevel_policy(FxZ63PortState *state)
{
    (void)state;
    FxPlatformOwner owner;
    FxServiceRequest request;
    FxServiceReply reply;
    uint64_t cookie = 0u;
    memset(&owner, 0, sizeof(owner));
    memset(&request, 0, sizeof(request));
    memset(&reply, 0, sizeof(reply));
    owner.owner = 77u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    assert(fx_z63_blacklevel_resource(FX_RESOURCE_ATTACH, &owner, 0x7777u,
                                      &cookie, &request, &reply) == FX_OK);
    assert(cookie == 0x7777u);
    FxZ63BlacklevelSet set;
    memset(&set, 0, sizeof(set));
    set.revision = 1u;
    set.active = 1u;
    set.mode_first = 8u;
    set.mode_last = 16u;
    set.mode_inhibit_mask = 0xffu;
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
    set.publish_aux_mask = 0xffffffffu;
    set.publish_aux_blocked = 1u;
    set.pass_step_before = 2u;
    set.fast_packet = UINT32_C(0x08302881);
    set.slow_packet = UINT32_C(0x01302881);
    set.lens_word = UINT32_C(0x00000004);
    set.row_hide_limit = 97u;
    set.row_value_id = 0x3487u;
    set.row_value_widget = 0x4dc0u;
    set.offset_group = 3u;
    set.offset_from = 2u;
    set.offset_to = 1u;
    set.blocked_code = 0x4033u;
    request.arg[2] = FX_Z63_BLACKLEVEL_SET;
    request.bytes = (uint32_t)sizeof(set);
    memcpy(request.data, &set, sizeof(set));
    assert(fx_z63_blacklevel_resource(FX_RESOURCE_CALL, &owner, 0x7777u,
                                      &cookie, &request, &reply) == FX_OK);
}
static uint32_t g_gate_read_extra;
static int32_t g_gate_read_mutate = -1;
static uint8_t g_gate_read_xor;
static char g_modules_cfg[2048];
static uint32_t g_modules_cfg_len;
static uint32_t g_modules_cfg_pos;
static int g_modules_cfg_present;
static uint32_t g_modules_cfg_opens;
static uint8_t g_diag_cfg[6144];
static uint32_t g_diag_cfg_len;
static uint32_t g_diag_cfg_pos;
static int g_diag_cfg_present;
static uint8_t g_diag_new[6144];
static uint32_t g_diag_new_len;
static uint32_t g_diag_new_pos;
static int g_diag_new_present;
static uint32_t g_diag_new_open_flags;
static uint32_t g_diag_new_open_attr;
static uint32_t g_diag_new_writes;
static uint32_t g_diag_remove_calls;
static uint32_t g_diag_rename_calls;
static uint32_t g_diag_live_write_opens;
static uint32_t g_diag_write_error;
static uint32_t g_diag_write_short;
static uint32_t g_diag_close_error;
static uint32_t g_diag_new_read_extra;
static int32_t g_diag_new_open_error;
static uint32_t g_diag_remove_error;
static uint32_t g_diag_rename_failures;
static uint8_t g_hif[256];
static uint32_t g_hif_len;
static uint32_t g_hif_pos;
static uint32_t g_hif_opens;
static uint32_t g_debug_key_mask;
static FxZ63ModuleWorker *g_fake_worker = (FxZ63ModuleWorker *)(uintptr_t)1;
static FxZ63ModuleWorker *g_fake_workers[1] = { (FxZ63ModuleWorker *)(uintptr_t)1 };
static uint32_t g_fake_phase = 1u;
static uint32_t g_fake_entered = 1u;
static uint32_t g_fake_runtime = 1u;
static char g_fake_name[16] = "cfgmenu";

static void debug_put32(uint8_t *out, uint32_t value) {
    for (uint32_t i = 0u; i < 4u; ++i) out[i] = (uint8_t)(value >> (i * 8u));
}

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
#define SOUND_STOCK 6u
static FxNativePage g_sound_page, g_photo_page;
static FxNativeDescriptor g_sound_desc, g_photo_desc;
static FxNativeRow g_sound_rows[SOUND_STOCK], g_photo_rows[2];
static uintptr_t g_sound_events[SOUND_STOCK], g_photo_events[2];
static FxNativeEvent g_sound_nav[2];
static uint8_t g_stock_fonts[3285];
static uint8_t g_stock_attr_lang1[3285];
static uintptr_t g_stock_attrs[29];
static _Atomic uintptr_t g_font_root;
static _Atomic uintptr_t g_attr_root;
static z63_assets_backend_t g_backend;

static uint32_t g_log_words[4];
static uint32_t g_prores_restore_calls;
static uint32_t g_video_settings[2];
static uint32_t g_tone_prores, g_tone_h265;
uint8_t fx_test_z63_va_index;
uint32_t fx_test_z63_va_variant;
uint8_t fx_test_z63_va_cache_byte;
static uint32_t g_row_state_calls, g_row_state_last;
static uint32_t g_row_value_calls;
static uint32_t g_offset_calls, g_offset_group, g_offset_value;
static uint32_t g_addable_calls, g_addable_code;
uint32_t fx_test_z63_file_type = 0u;

static const uintptr_t g_r3d_sites[26] = {
    0x40519a20u, 0x40519a28u, 0x40519a30u, 0x40519a38u, 0x40519a44u,
    0x403b3d0cu, 0x406ddc14u, 0x406ddc38u, 0x40e99364u, 0x40761cd0u,
    0x40761d14u, 0x407618ecu, 0x40761944u, 0x40762658u, 0x40762674u,
    0x40d1b764u, 0x40cf003cu, 0x40cf007cu, 0x40cf0080u, 0x40cf0084u,
    0x40cf0088u, 0x4035268cu, 0x403526a8u, 0x408bc518u, 0x40ceb32cu,
    0x408bc4b0u,
};
static const uint32_t g_r3d_stock[26] = {
    0xd2940c15u, 0xf2a88115u, 0xf2c00015u, 0xf2e00015u, 0x528000e1u,
    0x7100091fu, 0x7100181fu, 0x71001c1fu, 0xf9452c08u, 0x71001adfu,
    0xb876d908u, 0x71001d1fu, 0xb8687939u, 0x7100191fu, 0x3868692bu,
    0x350015c8u, 0x7100093fu, 0xd282b201u, 0xf2a856e1u, 0xf2c00001u,
    0xf2e00001u, 0x7100111fu, 0x3868692bu, 0x7100301fu, 0x54000220u,
    0x7100329fu,
};
static uint32_t g_r3d_words[26];
static uint32_t g_r3d_cave[0x400u / 4u];
static uint32_t g_r3d_template[(0x56u + 3u) / 4u];
static uint32_t g_r3d_name_table[7u * 16u / 4u];
static uint32_t g_r3d_native_get_fail;
static uint32_t g_r3d_native_set_fail;

static int r3d_range(uintptr_t address, uintptr_t base, uintptr_t bytes)
{
    return address >= base && address < base + bytes;
}

static int r3d_site_index(uintptr_t address)
{
    for (int i = 0; i < 26; ++i)
        if (address == g_r3d_sites[i]) return i;
    return -1;
}

static void r3d_fixture_init(void)
{
    memcpy(g_r3d_words, g_r3d_stock, sizeof(g_r3d_words));
    memset(g_r3d_cave, 0, sizeof(g_r3d_cave));
    memset(g_r3d_template, 0, sizeof(g_r3d_template));
    memset(g_r3d_name_table, 0, sizeof(g_r3d_name_table));
    ((uint8_t *)g_r3d_template)[4] = 'N';
    ((uint8_t *)g_r3d_template)[5] = 'R';
    ((uint8_t *)g_r3d_template)[6] = 'A';
    ((uint8_t *)g_r3d_template)[7] = 'W';
}

uint32_t fx_test_z63_r3d_word(uintptr_t address)
{
    int index = r3d_site_index(address);
    if (index >= 0) return g_r3d_words[index];
    if (r3d_range(address, 0x416f0000u, 0x400u))
        return g_r3d_cave[(address - 0x416f0000u) / 4u];
    if (r3d_range(address, 0x42b71590u, 0x56u))
        return g_r3d_template[(address - 0x42b71590u) / 4u];
    if (r3d_range(address, 0x4408a060u, 7u * 16u))
        return g_r3d_name_table[(address - 0x4408a060u) / 4u];
    return 0u;
}

int32_t fx_test_z63_r3d_patch32(uintptr_t address, uint32_t value)
{
    int index = r3d_site_index(address);
    if (index < 0) return -1;
    g_r3d_words[index] = value;
    return 0;
}

int32_t fx_test_z63_r3d_patch_block(uintptr_t address, const void *bytes, uint32_t len)
{
    if (!bytes || len == 0u || (len & 3u) != 0u ||
        !r3d_range(address, 0x416f0000u, 0x400u) ||
        !r3d_range(address + len - 1u, 0x416f0000u, 0x400u)) return -1;
    memcpy((uint8_t *)g_r3d_cave + (address - 0x416f0000u), bytes, len);
    return 0;
}

int fx_test_z63_r3d_writable(uintptr_t address, uint32_t bytes)
{
    if (!bytes) return 0;
    if (r3d_range(address, 0x416f0000u, 0x400u) &&
        r3d_range(address + bytes - 1u, 0x416f0000u, 0x400u)) return 1;
    return r3d_site_index(address) >= 0 && bytes == 4u;
}

/* Satisfy port.c / menu.c / resources.c / fenestra_gate.c externs. */
uint32_t fx_z63_directory_open(const char *path, int32_t *fd) {
    (void)path;
    if (fd) *fd = -1;
    return 1u;
}
uint32_t fx_z63_directory_next(int32_t fd, void *entry) {
    (void)fd;
    (void)entry;
    return UINT32_C(0x80000030);
}
uint32_t fx_z63_directory_close(int32_t fd) {
    (void)fd;
    return 0u;
}
int fx_card_port_boot_aborted(void) { return g_aborted; }
int fx_card_port_card_mounted(void) { return g_mounted; }
int fx_z63_data_service_guard_active(void) { return 1; }
int fx_card_port_attachment_ready(void) { return 1; }
int fx_z63_port_admits_modules(void) { return g_mounted && !g_aborted; }
static FxPlatformOwner g_vcl_owner;
static int vcl_attach(void) {
    int saved = g_mounted;
    g_mounted = 1;
    FxResult r = z63_svc_video_color_resource(
        FX_RESOURCE_ATTACH, &g_vcl_owner, 1u, 0, 0);
    g_mounted = saved;
    return r == FX_OK;
}
static int vcl_publish(const FxZ63VideoColorView *view) {
    FxServiceRequest q = {0};
    FxServiceReply a = {0};
    q.arg[2] = FX_Z63_VIDEO_COLOR_UI_VIEW;
    q.bytes = (uint32_t)sizeof(*view);
    memcpy(q.data, view, sizeof(*view));
    return z63_svc_video_color_resource(
        FX_RESOURCE_CALL, &g_vcl_owner, 1u, &q, &a) == FX_OK;
}
void fx_card_port_notify_shutdown(void) { g_aborted = 1; }
void fx_card_port_quiesce(void) {}
void fx_card_port_uninstall(void) {}
int fx_card_port_wait_attach_idle(uint32_t max_ms) { (void)max_ms; return 1; }
void fx_card_port_uninstall_ex(uint32_t f, uint32_t a, int idle) { (void)f; (void)a; (void)idle; }
uint32_t fx_z63_startup_stop_status(void) { return 0u; }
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
static void seed_af_text(void) {
    static const uint16_t row[] = u"单点 AF 主体叠加: 关闭";
    static const uint16_t label[] = u"单点 AF 主体叠加";
    static const uint16_t filler[] = u"x";
    const uint16_t *parts[9] = {row, filler, filler, filler, filler,
                                filler, filler, filler, label};
    FxZ63FeatureTextBatch batch;
    FxServiceRequest request;
    FxServiceReply reply;
    uint32_t pos = 0u;
    memset(&batch, 0, sizeof(batch));
    memset(&request, 0, sizeof(request));
    for (uint32_t k = 0u; k < 9u; ++k) {
        uint32_t n = 0u;
        while (parts[k][n]) ++n;
        for (uint32_t i = 0u; i <= n; ++i) batch.text[pos++] = parts[k][i];
    }
    batch.first_slot = 0u;
    batch.slot_count = 9u;
    batch.units = pos;
    request.bytes = (uint32_t)sizeof(batch);
    memcpy(request.data, &batch, sizeof(batch));
    assert(z63_svc_text_store(1u, &request, &reply) == FX_OK);
    fx_z63_af_overlay_config_state = (FxZ63AfConfig){
        0x0600056du, 0x0600058du, 0x92u, 0x7011u, 3424u, 0x7f88u,
    };
}
uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *out) {
    if (!out) return 0u;
    if (key == FX_Z63_LOG_FILE_TYPE_KEY) {
        if (g_r3d_native_get_fail) return 0u;
        *out = fx_test_z63_file_type;
        return 1u;
    }
    if (key == FX_Z63_TONE_KEY_NLOG_NR_LEVEL) { *out = g_video_settings[0]; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { *out = g_video_settings[1]; return 1u; }
    if (key == FX_Z63_PRO_RES_TONE_KEY) { *out = g_tone_prores; return 1u; }
    if (key == FX_Z63_TONE_KEY_TONE_H265) { *out = g_tone_h265; return 1u; }
    return 0u;
}
uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value) {
    if (key == FX_Z63_LOG_FILE_TYPE_KEY) {
        if (g_r3d_native_set_fail) return 0u;
        fx_test_z63_file_type = value;
        return 1u;
    }
    if (key == FX_Z63_TONE_KEY_NLOG_NR_LEVEL) { g_video_settings[0] = value & 3u; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { g_video_settings[1] = value & 1u; return 1u; }
    return 0u;
}
uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key) {
    return (key == FX_Z63_TONE_KEY_TONE_H265 || key == FX_Z63_TONE_KEY_TONE_PRORES) ? 2u : 0u;
}
uint32_t fx_z63_nlog_nr_stock_level(uint32_t key) {
    (void)key;
    return g_video_settings[0];
}

static uint32_t g_gate_opens;
static uint32_t fixture_crc32(const uint8_t *data, uint32_t bytes);
static void put_gate_record(uint32_t master, uint64_t mask) {
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT4\0\0", 8u);
    memcpy(g_gate_cfg + 8u, &master, 4u);
    memcpy(g_gate_cfg + 12u, &mask, 8u);
    uint32_t crc = fixture_crc32(g_gate_cfg, 20u);
    memcpy(g_gate_cfg + 20u, &crc, 4u);
    g_gate_cfg_len = 24u;
    g_gate_cfg_present = 1;
}
static uint64_t gate_record_mask(void) {
    uint64_t mask;
    memcpy(&mask, g_gate_cfg + 12u, 8u);
    return mask;
}
int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx; (void)mode;
    if (!path) return -1;
    if (strcmp(path, "A:\\FENESTRA\\GATE.CFG") == 0) {
        ++g_gate_opens;
        if (!g_gate_cfg_present) return -1;
        g_gate_cfg_pos = 0u;
        return 11;
    }
    if (strcmp(path, "A:\\FENESTRA\\MODULES.CFG") == 0) {
        ++g_modules_cfg_opens;
        if (!g_modules_cfg_present) return -1;
        g_modules_cfg_pos = 0u;
        return 14;
    }
    if (strcmp(path, Z63_ASSETS_FONT_PATH) == 0) {
        ++g_hif_opens;
        g_hif_pos = 0u;
        return 12;
    }
    if (strcmp(path, "A:\\FENESTRA\\DIAG.TXT") == 0) {
        if (!g_diag_cfg_present) return -1;
        g_diag_cfg_pos = 0u;
        return 13;
    }
    if (strcmp(path, "A:\\FENESTRA\\DIAG.NEW") == 0) {
        if (!g_diag_new_present) return -1;
        g_diag_new_pos = 0u;
        return 15;
    }
    return -1;
}

uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buf, uint32_t len, uint32_t *actual) {
    (void)ctx;
    if (fd == 11) {
        uint32_t readable = g_gate_cfg_len + g_gate_read_extra;
        uint32_t avail = g_gate_cfg_pos < readable ? readable - g_gate_cfg_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        for (uint32_t i = 0u; i < n; ++i) {
            uint32_t at = g_gate_cfg_pos + i;
            uint8_t value = at < g_gate_cfg_len ? g_gate_cfg[at] : 0x5au;
            if (g_gate_read_mutate >= 0 && at == (uint32_t)g_gate_read_mutate)
                value ^= g_gate_read_xor ? g_gate_read_xor : 1u;
            ((uint8_t *)buf)[i] = value;
        }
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
    if (fd == 14) {
        uint32_t avail = g_modules_cfg_pos < g_modules_cfg_len ? g_modules_cfg_len - g_modules_cfg_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        if (n) memcpy(buf, g_modules_cfg + g_modules_cfg_pos, n);
        g_modules_cfg_pos += n;
        if (actual) *actual = n;
        return 0u;
    }
    if (fd == 13) {
        uint32_t avail = g_diag_cfg_pos < g_diag_cfg_len ? g_diag_cfg_len - g_diag_cfg_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        if (n) memcpy(buf, g_diag_cfg + g_diag_cfg_pos, n);
        g_diag_cfg_pos += n;
        if (actual) *actual = n;
        return 0u;
    }
    if (fd == 14) {
        uint32_t avail = g_modules_cfg_pos < g_modules_cfg_len
            ? g_modules_cfg_len - g_modules_cfg_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        if (n) memcpy(buf, g_modules_cfg + g_modules_cfg_pos, n);
        g_modules_cfg_pos += n;
        if (actual) *actual = n;
        return 0u;
    }
    if (fd == 15) {
        uint32_t readable = g_diag_new_len + g_diag_new_read_extra;
        uint32_t avail = g_diag_new_pos < readable ? readable - g_diag_new_pos : 0u;
        uint32_t n = len < avail ? len : avail;
        for (uint32_t i = 0u; i < n; ++i) {
            uint32_t at = g_diag_new_pos + i;
            ((uint8_t *)buf)[i] = at < g_diag_new_len ? g_diag_new[at] : 0x5au;
        }
        g_diag_new_pos += n;
        if (actual) *actual = n;
        return 0u;
    }
    return 1u;
}

uint32_t fx_card_boot_close(void *ctx, int32_t fd) {
    (void)ctx;
    if ((fd == 11 || fd == 21) && g_gate_close_error != 0u)
        return g_gate_close_error;
    if (fd == 24 && g_diag_close_error != 0u)
        return g_diag_close_error;
    return 0u;
}

uint32_t fx_z63_journal_native_remove(const char *path) {
    if (!path) return 1u;
    if (strcmp(path, "A:\\FENESTRA\\DIAG.NEW") == 0) {
        ++g_diag_remove_calls;
        g_diag_new_present = 0;
        g_diag_new_len = 0u;
        g_diag_new_pos = 0u;
        return 0u;
    }
    if (strcmp(path, "A:\\FENESTRA\\DIAG.TXT") == 0) {
        ++g_diag_remove_calls;
        if (g_diag_remove_error != 0u) return g_diag_remove_error;
        if (!g_diag_cfg_present) return 0u;
        g_diag_cfg_present = 0;
        g_diag_cfg_len = 0u;
        g_diag_cfg_pos = 0u;
        return 0u;
    }
    return 1u;
}
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to) {
    ++g_diag_rename_calls;
    if (g_diag_rename_failures != 0u) {
        --g_diag_rename_failures;
        return 1u;
    }
    if (!from || !to) return 1u;
    if (strcmp(from, "A:\\FENESTRA\\DIAG.NEW") != 0 ||
        strcmp(to, "A:\\FENESTRA\\DIAG.TXT") != 0 ||
        !g_diag_new_present) return 1u;
    memcpy(g_diag_cfg, g_diag_new, g_diag_new_len);
    g_diag_cfg_len = g_diag_new_len;
    if (g_diag_cfg_len < sizeof(g_diag_cfg)) g_diag_cfg[g_diag_cfg_len] = 0;
    g_diag_cfg_pos = 0u;
    g_diag_cfg_present = 1;
    g_diag_new_present = 0;
    g_diag_new_len = 0u;
    g_diag_new_pos = 0u;
    return 0u;
}
int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attr) {
    if (path && strcmp(path, "A:\\FENESTRA\\GATE.CFG") == 0) {
        g_gate_open_flags = flags;
        if (g_gate_open_error != 0) return g_gate_open_error;
        if (g_gate_cfg_present && (flags & 0x200u) == 0u) return -1;
        g_gate_cfg_len = 0u;
        g_gate_cfg_pos = 0u;
        return 21;
    }
    if (path && strcmp(path, "A:\\FENESTRA\\DIAG.TXT") == 0) {
        /* DIAG.TXT is never rewritten in place: the dump uses DIAG.NEW. */
        ++g_diag_live_write_opens;
        return -1;
    }
    if (path && strcmp(path, "A:\\FENESTRA\\DIAG.NEW") == 0) {
        g_diag_new_open_flags = flags;
        g_diag_new_open_attr = attr;
        if (g_diag_new_open_error != 0) return g_diag_new_open_error;
        if (flags != 0x302u) return -1;
        if (g_diag_new_present) return -1;
        g_diag_new_len = 0u;
        g_diag_new_pos = 0u;
        g_diag_new_present = 1;
        return 24;
    }
    return -1;
}

uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes, uint32_t *done, void *arg) {
    (void)arg;
    if (fd == 24) {
        ++g_diag_new_writes;
        if (!data || !bytes || bytes >= sizeof(g_diag_new)) return 1u;
        if (g_diag_write_error != 0u) {
            if (done) *done = 0u;
            return g_diag_write_error;
        }
        uint32_t stored = bytes > g_diag_write_short ? bytes - g_diag_write_short : 0u;
        if (stored) memcpy(g_diag_new, data, stored);
        g_diag_new_len = stored;
        g_diag_new[stored] = 0;
        g_diag_new_pos = 0u;
        if (done) *done = stored;
        return 0u;
    }
    if (fd != 21 || bytes > sizeof(g_gate_cfg)) return 1u;
    uint32_t stored = bytes > g_gate_write_short ? bytes - g_gate_write_short : 0u;
    if (stored) memcpy(g_gate_cfg, data, stored);
    g_gate_cfg_len = stored;
    g_gate_cfg_pos = 0u;
    g_gate_cfg_present = 1;
    if (done) *done = stored;
    return g_gate_write_error;
}

/* Stubs for other Port modules not under menu/gate test. */
FxResult fx_z63_startup_inspect(FxZ63PortState *p) { (void)p; return FX_OK; }
void fx_z63_startup_activate(FxZ63PortState *p) { (void)p; }
void fx_z63_startup_settings_start(FxZ63PortState *p) { (void)p; }
void fx_z63_startup_stop(FxZ63PortState *p) { (void)p; }
FxResult fx_z63_boot_record_write(FxZ63PortState *p) { (void)p; return FX_OK; }
#include "sdk_services/z63_gate_ops.h"
void fx_z63_record_session_init(FxZ63RecordSession *r) { memset(r, 0, sizeof(*r)); }
static int fixture_paired_hdr_gate_ctrl(FxZ63PortState *p, uint32_t op) {
    if (op == Z63_GATE_OP_ROLLBACK) {
        if (atomic_load_explicit(&p->record.phase, memory_order_acquire) == FX_Z63_RECORD_ARMED)
            atomic_store_explicit(&p->record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
        atomic_store_explicit(&p->record.bound, 0u, memory_order_release);
    } else if (op == Z63_GATE_OP_RESET) {
        p->record.cfg_lo = 0u;
        p->record.cfg_hi = 0u;
    }
    return 0;
}
Z63_GATE_REGISTER_FEATURE(paired_hdr_stub, {
    .id_code = Z63_FEATURE_PAIRED_HDR,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = fixture_paired_hdr_gate_ctrl,
});
void fx_z63_nraw_init(FxZ63Nraw *n) { memset(n, 0, sizeof(*n)); }
static int fixture_nraw_gate_ctrl(FxZ63PortState *p, uint32_t op) {
    if (op == Z63_GATE_OP_ROLLBACK) {
        atomic_store_explicit(&p->nraw.bound, 0u, memory_order_release);
        atomic_store_explicit(&p->nraw.phase, FX_Z63_NRAW_IDLE, memory_order_release);
    } else if (op == Z63_GATE_OP_RESET) {
        atomic_store_explicit(&p->item51.nraw_tier, 3u, memory_order_release);
    }
    atomic_store_explicit(&p->nraw.tier, FX_Z63_NRAW_NONE, memory_order_release);
    return 0;
}
Z63_GATE_REGISTER_FEATURE(nraw_tier_stub, {
    .id_code = Z63_FEATURE_NRAW_TIER,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = fixture_nraw_gate_ctrl,
});
void fx_z63_prores_master_off(FxZ63PortState *p) {
    ++g_prores_restore_calls;
    if (p) {
        p->prores_captured = 0u;
        p->prores_pending = 0u;
        p->prores_grade = FX_Z63_PRO_RES_HQ;
        atomic_store_explicit(&p->prores_deferred, 0u, memory_order_release);
    }
}
static int fixture_prores_gate_ctrl(FxZ63PortState *p, uint32_t op) {
    (void)op;
    fx_z63_prores_master_off(p);
    return 0;
}
Z63_GATE_REGISTER_FEATURE(prores_ctrl_stub, {
    .id_code = Z63_FEATURE_PRO_RES_CTRL,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = fixture_prores_gate_ctrl,
});
int fx_z63_prores_bridge_read(FxZ63PortState *p, uint32_t *v, uint32_t *r, uint32_t *w,
                              uint32_t movie) {
    (void)p;
    (void)movie;
    if (v) *v = 0u;
    if (r) *r = 1u;
    if (w) *w = 0u;
    return 1;
}
FxResult fx_z63_prores_resource(uint32_t op, FxPlatformOwner *owner,
                                uint64_t token, uint64_t *cookie,
                                const FxServiceRequest *q, FxServiceReply *a) {
    (void)owner; (void)q; (void)a;
    if (!cookie) return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie) return FX_BUSY;
        *cookie = token;
        return FX_OK;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_STALE;
        if (op == FX_RESOURCE_DETACH) *cookie = 0u;
        return FX_OK;
    }
    return op == FX_RESOURCE_CALL ? FX_CAPABILITY : FX_ARGUMENT;
}
void fx_z63_imenu_prepare(FxZ63PortState *p) { (void)p; }
FxResult fx_z63_video_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
FxResult fx_z63_photo_color(uint32_t o, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)q; (void)a; return FX_OK; }
FxResult fx_z63_record_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
FxResult fx_z63_nraw_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
uint32_t fx_z63_opengate_policy_revision(FxZ63PortState *p) { (void)p; return 0u; }
FxResult fx_z63_opengate_resource(uint32_t o, FxPlatformOwner *w, uint64_t t, uint64_t *c, const FxServiceRequest *q, FxServiceReply *a) { (void)o; (void)w; (void)t; (void)c; (void)q; (void)a; return FX_OK; }
uint32_t fx_z63_raw_setting_get(uint32_t k) { (void)k; return 0u; }
uint32_t fx_z63_pc_hsfc(void) { return 1u; }
int fx_test_z63_photo_preimage_ok = 1;
int fx_test_z63_photo_tools_sdr_wired = 0;
int fx_test_z63_photo_tools_sdr_preimage_ok = 0;
int fx_test_z63_photo_routeb_preimages_ok = 0;
/* Menu callbacks only forward to the plugin; no worker is bound here. */
int fx_z63_worker_action_feature(uint32_t f, uint32_t a) { (void)f; (void)a; return 0; }
uint32_t fx_z63_photo_setting_get(uint32_t k) {
    return k == UINT32_C(0x00002026) ? 0u : 0u;
}
uint32_t fx_z63_photo_setting_set(uint32_t k, uint32_t v) {
    (void)k; (void)v;
    return 1u;
}
FxResult fx_z63_dehaze_preimage_check(void) { return FX_OK; }
int fx_test_z63_dehaze_setting_preimage_ok = 1;
int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (rate >= 32u) return 0;
    uint32_t bit = 1u << rate;
    uint32_t std = (1u << FX_Z63_NRAW_RATE_30) | (1u << FX_Z63_NRAW_RATE_25) |
                   (1u << FX_Z63_NRAW_RATE_24);
    uint32_t praw6 = (1u << FX_Z63_NRAW_RATE_25) | (1u << FX_Z63_NRAW_RATE_24);
    if (file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW && kind == FX_Z63_NRAW_OPENGATE_6K)
        return (praw6 & bit) != 0u;
    if (file_type == FX_Z63_OPENGATE_FILE_NRAW ||
        file_type == FX_Z63_OPENGATE_FILE_PRORES_422 ||
        file_type == FX_Z63_OPENGATE_FILE_PRORES_RAW)
        return (std & bit) != 0u &&
               (kind == FX_Z63_NRAW_OPENGATE_6K || kind == FX_Z63_NRAW_OPENGATE_4K);
    if (file_type == FX_Z63_OPENGATE_FILE_H265_8BIT ||
        file_type == FX_Z63_OPENGATE_FILE_H265_10BIT)
        return (std & bit) != 0u && kind == FX_Z63_H265_OPENGATE;
    return 0;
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
static uint32_t fixture_ptp_backend(void *context, uint16_t opcode,
                                    const uint8_t *input, uint32_t bytes,
                                    uint8_t *output, uint32_t *count) {
    if (opcode != 10u) return FX_PTP_UNSUPPORTED;
    return (uint32_t)fx_z63_debug_port_request((FxZ63PortState *)context,
                                               input, bytes, output, count);
}
void fx_z63_ptp_poll(void) {
    FxZ63PortState *state = fx_z63_port_state();
    if (state && fx_z63_ptp_ready() &&
        atomic_load_explicit(&state->ptp.enabled, memory_order_acquire))
        (void)fx_ptp_poll(&state->ptp, fixture_ptp_backend, state);
}
int fx_z63_ptp_ready(void) {
    return g_port && atomic_load_explicit(&g_port->ptp_ready, memory_order_acquire) &&
           (!atomic_load_explicit(&g_port->fenestra_gate_enforced, memory_order_acquire) ||
            atomic_load_explicit(&g_port->fenestra_master_on, memory_order_acquire));
}
int fx_z63_worker_snapshot(const FxZ63ModuleWorker *w, FxZ63DebugModule *out) {
    if (w != g_fake_worker || !out) return 0;
    memset(out, 0, sizeof(*out));
    memcpy(out->name, g_fake_name, sizeof(out->name));
    out->phase = g_fake_phase;
    out->entered = g_fake_entered;
    out->bytes = 512u;
    return 1;
}
uint32_t fx_z63_worker_phase(const FxZ63ModuleWorker *w) {
    return w == g_fake_worker ? g_fake_phase : 0u;
}
/* activation.c is not linked into this fixture; no plugin result records. */
uint32_t fx_z63_plugin_result_count(const FxZ63PortState *state) { (void)state; return 0u; }
int fx_z63_plugin_result_get(const FxZ63PortState *state, uint32_t index, FxZ63PluginResult *out) {
    (void)state; (void)index; (void)out; return 0;
}
int fx_z63_plugin_stack_water(const FxZ63PortState *state, uint32_t index,
                              uint32_t *native_used, uint32_t *user_used) {
    (void)state; (void)index; (void)native_used; (void)user_used; return 0;
}
int fx_z63_worker_set_runtime_enabled(FxZ63ModuleWorker *w, uint32_t enabled) {
    if (w != g_fake_worker) return 0;
    g_fake_runtime = enabled ? 1u : 0u;
    return 1;
}
uint32_t fx_z63_worker_runtime_enabled(const FxZ63ModuleWorker *w) {
    return w == g_fake_worker ? g_fake_runtime : 0u;
}
int fx_z63_test_debug_key(uint32_t mask) {
    g_debug_key_mask = mask;
    return 1;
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
    if ((id & 0xffffu) == 0x02efu) return &g_sound_page;
    if ((id & 0xffffu) == 0x002bu) return &g_photo_page;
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
const FxNativePage *fx_test_z63_sound_page(void) { return &g_sound_page; }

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
uint32_t fx_z63_bl_stock_gain(uint32_t type, uint64_t ctx) {
    (void)type; (void)ctx; return 0u;
}
uint32_t fx_z63_bl_stock_publish(uint32_t sel, uint32_t flags) {
    (void)sel; (void)flags; return 0u;
}
uint32_t fx_z63_bl_stock_pass(void) { return 0u; }
uint32_t fx_z63_bl_stock_dispatch(uint32_t type, uint64_t ctx) {
    (void)type; (void)ctx; return 0u;
}
uint32_t fx_z63_bl_stock_send(uint64_t bytes, uint64_t lens) {
    (void)bytes; (void)lens; return 0u;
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
    if (va == Z63_VA_LOG3G10_RGB_COPY)       return 0x941450BCu;
    if (va == Z63_VA_LOG3G10_NLG_A_ENTRY)    return 0x941467C3u;
    if (va == Z63_VA_LOG3G10_NLG_B_ENTRY)    return 0x9414573Bu;
    if (va == Z63_VA_LOG3G10_COLR_LEN)        return 0xB40000E0u;
    if (va == Z63_VA_LOG3G10_COLR_PAY)        return 0xF81E0FFEu;
    if (va == Z63_VA_LOG3G10_GAMUT_ENTRY)    return 0xF2E0000Du;
    return 0u;
}
static int mock_log_patch32(void *ctx, uint64_t va, uint32_t v) { (void)ctx; (void)va; (void)v; return 0; }
static int mock_log_patch_block(void *ctx, uint64_t va, const void *d, uint32_t l) { (void)ctx; (void)va; (void)d; (void)l; return 0; }
static int mock_log_writable(void *ctx, uint64_t va, uint32_t l) { (void)ctx; (void)va; (void)l; return 0; }

static int host_font_open(void *ctx, const char *path) { return fx_card_boot_open(ctx, path, 0u); }
static int64_t host_font_seek_end(void *ctx, int fd) { (void)ctx; return fd == 12 ? (int64_t)g_hif_len : -1; }
static int host_font_size(void *ctx, int fd, uint32_t *bytes) {
    (void)ctx;
    if (fd != 12 || !bytes) return -1;
    *bytes = g_hif_len;
    return 0;
}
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
    b->files.open = host_font_open;
    b->files.size = host_font_size;
    b->files.seek_set = host_font_seek_set;
    b->files.read = host_font_read;
    b->files.close = host_font_close;
    (void)g_backend;
    (void)g_log_words;
}

/* Host-side stand-in for zh_font.wlm driving the real Port font service. */
static int g_fixture_font_plugin = 1;
static int g_fixture_font_fail;
static int g_fixture_font_timeout;

static FxResult fixture_font_svc(FxZ63PortState *port, uint32_t operation,
                                 const void *payload, uint32_t bytes,
                                 FxServiceReply *reply)
{
    FxServiceRequest request;
    memset(&request, 0, sizeof(request));
    request.operation = FX_RESOURCE_CALL;
    request.arg[2] = operation;
    request.bytes = bytes;
    if (payload && bytes) memcpy(request.data, payload, bytes);
    memset(reply, 0, sizeof(*reply));
    return z63_svc_font_call(port, &request, reply);
}

static int fixture_font_boot(FxZ63PortState *port)
{
    if (g_fixture_font_fail)
        return g_fixture_font_fail;
    FxServiceReply reply;
    FxResult res = fixture_font_svc(port, FX_Z63_FONT_STATUS, 0, 0u, &reply);
    if (res != FX_OK || reply.bytes != (uint32_t)sizeof(FxZ63FontStatus))
        return Z63_FONT_ERR_INVALID_ARG;
    FxZ63FontStatus status;
    memcpy(&status, reply.data, sizeof(status));
    if (status.active && status.handle && status.handle != UINT32_MAX)
        return Z63_FONT_OK_ALREADY_ACTIVE;
    if (status.handle == UINT32_MAX)
        return Z63_FONT_ERR_CORRUPT;

    res = fixture_font_svc(port, FX_Z63_FONT_FILE_OPEN, 0, 0u, &reply);
    if (res != FX_OK)
        return Z63_FONT_ERR_OPEN;

    FxZ63FontHandle file = {1u, 0u};
    res = fixture_font_svc(port, FX_Z63_FONT_FILE_SIZE, &file,
                           (uint32_t)sizeof(file), &reply);
    if (res != FX_OK || !reply.value[0] || reply.value[0] > UINT32_MAX) {
        (void)fixture_font_svc(port, FX_Z63_FONT_FILE_CLOSE, &file,
                               (uint32_t)sizeof(file), &reply);
        return Z63_FONT_ERR_READ;
    }
    uint32_t size = (uint32_t)reply.value[0];
    if (size < Z63_FONT_HIF_MIN_BYTES || size > Z63_FONT_HIF_MAX_BYTES) {
        (void)fixture_font_svc(port, FX_Z63_FONT_FILE_CLOSE, &file,
                               (uint32_t)sizeof(file), &reply);
        return Z63_FONT_ERR_SIZE;
    }
    FxZ63FontAlloc alloc = {size, 0u};
    res = fixture_font_svc(port, FX_Z63_FONT_ALLOC, &alloc,
                           (uint32_t)sizeof(alloc), &reply);
    if (res != FX_OK || !reply.value[0] || reply.value[0] > UINT32_MAX) {
        (void)fixture_font_svc(port, FX_Z63_FONT_FILE_CLOSE, &file,
                               (uint32_t)sizeof(file), &reply);
        return Z63_FONT_ERR_ALLOC;
    }
    uint32_t handle = (uint32_t)reply.value[0];

    uint8_t chunk[512u];
    uint8_t payload[16u + 512u];
    for (uint32_t offset = 0u; offset < size; offset += 512u) {
        uint32_t n = size - offset;
        if (n > 512u) n = 512u;
        FxZ63FontRead read_req = {1u, offset, n, 0u};
        res = fixture_font_svc(port, FX_Z63_FONT_FILE_READ, &read_req,
                               (uint32_t)sizeof(read_req), &reply);
        if (res != FX_OK || reply.bytes != n)
            goto fail_both;
        memcpy(chunk, reply.data, n);
        FxZ63FontChunk write_req = {handle, offset, n, 0u};
        memcpy(payload, &write_req, sizeof(write_req));
        memcpy(payload + sizeof(write_req), chunk, n);
        res = fixture_font_svc(port, FX_Z63_FONT_WRITE, payload,
                               (uint32_t)sizeof(write_req) + n, &reply);
        if (res != FX_OK)
            goto fail_both;
    }
    (void)fixture_font_svc(port, FX_Z63_FONT_FILE_CLOSE, &file,
                           (uint32_t)sizeof(file), &reply);

    FxZ63FontPrepare prep = {handle, size, 0u, 0u};
    res = fixture_font_svc(port, FX_Z63_FONT_PREPARE, &prep,
                           (uint32_t)sizeof(prep), &reply);
    if (res != FX_OK)
        goto fail_block;
    FxZ63FontHandle h = {handle, 0u};
    res = fixture_font_svc(port, FX_Z63_FONT_CLEAN, &h,
                           (uint32_t)sizeof(h), &reply);
    if (res != FX_OK)
        goto fail_block;
    res = fixture_font_svc(port, FX_Z63_FONT_PUBLISH, &h,
                           (uint32_t)sizeof(h), &reply);
    if (res != FX_OK)
        goto fail_block;
    return Z63_FONT_OK;

fail_both:
    (void)fixture_font_svc(port, FX_Z63_FONT_FILE_CLOSE, &file,
                           (uint32_t)sizeof(file), &reply);
fail_block:
    if (handle) {
        FxZ63FontHandle free_h = {handle, 0u};
        (void)fixture_font_svc(port, FX_Z63_FONT_FREE, &free_h,
                               (uint32_t)sizeof(free_h), &reply);
    }
    return Z63_FONT_ERR_READ;
}

static int fixture_font_restore(FxZ63PortState *port)
{
    FxServiceReply reply;
    FxResult res = fixture_font_svc(port, FX_Z63_FONT_STATUS, 0, 0u, &reply);
    if (res != FX_OK || reply.bytes != (uint32_t)sizeof(FxZ63FontStatus))
        return Z63_FONT_ERR_INVALID_ARG;
    FxZ63FontStatus status;
    memcpy(&status, reply.data, sizeof(status));
    if (!status.handle)
        return Z63_FONT_OK;
    if (status.handle == UINT32_MAX)
        return Z63_FONT_ERR_CORRUPT;
    FxZ63FontHandle h = {status.handle, 0u};
    res = fixture_font_svc(port, FX_Z63_FONT_RESTORE, &h,
                           (uint32_t)sizeof(h), &reply);
    return res == FX_OK ? Z63_FONT_OK : Z63_FONT_ERR_CORRUPT;
}

int fx_z63_callback_attached(uint32_t feature)
{
    return g_fixture_font_plugin && feature == FX_Z63_CB_ZH_FONT;
}

FxResult fx_z63_callback_call(uint32_t feature, uint32_t kind,
                              uint32_t arg0, uint32_t arg1, uint32_t timeout_ms)
{
    (void)arg0;
    (void)arg1;
    (void)timeout_ms;
    if (!g_fixture_font_plugin || feature != FX_Z63_CB_ZH_FONT)
        return FX_CAPABILITY;
    if (g_fixture_font_timeout)
        return FX_TIMEOUT;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port)
        return FX_STATE;
    if (kind == FX_Z63_CB_FONT_RESTORE)
        return (FxResult)fixture_font_restore(port);
    if (kind == FX_Z63_CB_FONT_BOOT || kind == FX_Z63_CB_FONT_APPLY)
        return (FxResult)fixture_font_boot(port);
    return FX_ARGUMENT;
}

/* Split form used by the non-blocking late font load: the request is answered
 * on the first poll after it was posted, like a plugin worker tick. */
static uint32_t g_fixture_font_posted_sequence;
static uint32_t g_fixture_font_posted_kind;

int32_t fx_z63_callback_post(uint32_t feature, uint32_t kind,
                             uint32_t arg0, uint32_t arg1)
{
    if (!g_fixture_font_plugin || feature != FX_Z63_CB_ZH_FONT)
        return (int32_t)FX_CAPABILITY;
    (void)arg0;
    (void)arg1;
    g_fixture_font_posted_sequence++;
    g_fixture_font_posted_kind = kind;
    return (int32_t)g_fixture_font_posted_sequence;
}

FxResult fx_z63_callback_result(uint32_t feature, uint32_t sequence)
{
    if (!g_fixture_font_plugin || feature != FX_Z63_CB_ZH_FONT)
        return FX_ARGUMENT;
    if (sequence != g_fixture_font_posted_sequence)
        return FX_BUSY;
    /* Acknowledge once, then the slot is quiet again. */
    g_fixture_font_posted_sequence = 0u;
    if (g_fixture_font_timeout)
        return FX_TIMEOUT;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port)
        return FX_STATE;
    if (g_fixture_font_posted_kind == FX_Z63_CB_FONT_RESTORE)
        return (FxResult)fixture_font_restore(port);
    return (FxResult)fixture_font_boot(port);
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

    memset(&g_sound_page, 0, sizeof(g_sound_page));
    memset(&g_photo_page, 0, sizeof(g_photo_page));
    for (uint32_t i = 0u; i < SOUND_STOCK; ++i) g_sound_events[i] = (uintptr_t)g_sound_nav;
    g_sound_nav[0].event = 0x2b3u;
    g_sound_nav[1].event = 0x3f2u;
    for (uint32_t i = 0u; i < 2u; ++i) g_photo_events[i] = (uintptr_t)g_monitor_row29;
    g_sound_desc = (FxNativeDescriptor){.flags = UINT32_C(0x80001002), .header = (uintptr_t)g_monitor_header,
        .rows = (uintptr_t)g_sound_rows, .events = (uintptr_t)g_sound_events, .count = SOUND_STOCK};
    g_sound_page.identity = UINT32_C(0x02ef0002);
    g_sound_page.descriptor = (uintptr_t)&g_sound_desc;
    g_photo_desc = (FxNativeDescriptor){.flags = UINT32_C(0x80001000), .header = (uintptr_t)g_monitor_header,
        .rows = (uintptr_t)g_photo_rows, .events = (uintptr_t)g_photo_events, .count = 2u};
    g_photo_page.identity = UINT32_C(0x002b0002);
    g_photo_page.descriptor = (uintptr_t)&g_photo_desc;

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

static void reset_gate_faults(void) {
    g_gate_open_error = 0;
    g_gate_write_short = 0u;
    g_gate_write_error = 0u;
    g_gate_close_error = 0u;
    g_gate_read_extra = 0u;
    g_gate_read_mutate = -1;
    g_gate_read_xor = 0u;
}

static void reset_diag_faults(void) {
    g_diag_write_error = 0u;
    g_diag_write_short = 0u;
    g_diag_close_error = 0u;
    g_diag_new_read_extra = 0u;
    g_diag_new_open_error = 0;
    g_diag_remove_error = 0u;
    g_diag_rename_failures = 0u;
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

/* Drive one SDK exchange the way the scheduler does: dispatch the pending
 * request to the Port's resource entry, stamp the reply with the request
 * sequence and the Port's result (src/services.c does this for real), then
 * let the client take it. Returns the Port's result. */
static const FxPlatform *g_sdk_platform;
static FxPlatformOwner *g_sdk_owner;
static uint64_t *g_sdk_cookie;
static FxServiceExchange *g_sdk_exchange;
static FxSdkClient *g_sdk_client;
static FxServiceModule *g_sdk_api;
static FxServiceReply *g_sdk_reply;
static FxResult sdk_round_trip(const FxNamedBinding *binding) {
    FxResult result = g_sdk_platform->io.resource(g_sdk_platform->io.context, FX_RESOURCE_CALL, binding,
                                                  g_sdk_owner, 5u, g_sdk_cookie,
                                                  &g_sdk_exchange->request, &g_sdk_exchange->reply);
    g_sdk_exchange->reply.sequence = g_sdk_exchange->request.sequence;
    g_sdk_exchange->reply.result = (uint32_t)result;
    assert(fx_sdk_take(g_sdk_client, g_sdk_api, g_sdk_reply) == FX_OK);
    return result;
}

static int category_row_text_is(const uint16_t *text, const uint16_t *expected) {
    if (!text || !expected) return 0;
    for (uint32_t i = 0u; ; ++i) {
        if (text[i] != expected[i]) return 0;
        if (!expected[i]) return 1;
    }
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

static void native_video_test(void) {
    struct { FxNativeDescriptor d; uint64_t tail[2]; } stock = {0};
    FxNativeRow rows[10] = {0};
    FxNativeEvent ev[16] = {{0}};
    uintptr_t events[10], cb[5] = {1, 2, 3, 4, 5};
    FxNativePage p = {.identity = 0x1160002u, .descriptor = (uintptr_t)&stock.d,
                      .callbacks = (uintptr_t)cb};
    VideoList v = {0};
    stock.d.rows = (uintptr_t)rows;
    stock.d.events = (uintptr_t)events;
    stock.d.count = 10;
    stock.tail[1] = 2;
    assert(!video_original(&p, 0) && !video_original(NULL, 1));
    for (uint32_t i = 0; i < 10; i++) {
        events[i] = (uintptr_t)ev;
        rows[i].word[6] = 100u + i;
    }
    ev[2] = (FxNativeEvent){0x2b0, 0x40590464, 0, 0x712};
    ev[12] = (FxNativeEvent){0x335, 0x405904fc, 0, 0x712};
    ev[5] = (FxNativeEvent){0x2b3, 0x403c2c5c, 0, 0x117};
    ev[6] = (FxNativeEvent){0x2b8, 0x40590708, 0, 0x713};
    ev[9] = (FxNativeEvent){0x2cc, 0x403c2c5c, 0x403c2d14, 0x117};
    ev[11] = (FxNativeEvent){0x2db, 0x40590708, 0, 0x713};
    ev[15].event = 0x3f2;
    video_build(&v, &p, 100, 0, 3303);
    assert(v.desc.count == 15 && v.tail[1] == 2 && v.callbacks[0] == 100 && v.callbacks[4] == 5);
    assert(v.rows[5].word[0] == 3305 && v.rows[7].word[6] == 104);
    for (unsigned i = 4; i <= 6; i++) {
        assert(video_grade(v.rows[i].word[6]) == (int)i - 3);
        assert(v.events[i] == (uintptr_t)v.actions);
        assert((v.rows[i].word[4] & UINT32_C(0x0d)) == UINT32_C(0x0d));
        assert((v.rows[i].word[4] & UINT32_C(0x2210)) == 0u);
    }
    assert(v.rows[13].word[6] == FILE_SINGLE_ID);
    assert(v.events[13] == (uintptr_t)v.actions);
    assert((v.rows[13].word[4] & UINT32_C(0x0d)) == UINT32_C(0x0d));
    assert(v.rows[14].word[6] == FILE_SINGLE_ID2);
    assert(v.events[14] == (uintptr_t)v.toggle_events);
    assert((v.rows[14].word[4] & UINT32_C(0x0d)) == UINT32_C(0x0d));
    for (unsigned i = 0; i < 15; i++) assert(v.rows[i].word[6] != 11837u);
    assert(v.actions[6].callback == 0x403c2c5c && v.actions[6].next == 0x117);
    assert(v.actions[11].callback == 0x403c2c5c && v.actions[11].next == 0x117);
    assert(v.actions[9].condition == 0x403c2d14 && v.actions[15].event == 0x3f2);
    assert(ev[6].next == 0x713 && cb[0] == 1 && stock.d.count == 10);
    video_bind_moves(&v, 0, 123);
    for (unsigned i = 0; i < 15; ++i) {
        const FxNativeEvent *e = (const FxNativeEvent *)v.events[i];
        assert(e[2].callback == 123 && e[12].callback == 123);
        assert(e[6].next == ((i >= 3 && i <= 6) || i == 13 || i == 14 ? 0x117u : 0x713u));
    }
    assert(ev[2].callback == 0x40590464);
    ev[2].callback = 0x40590d74;
    ev[12].callback = 0x40590f50;
    p.identity = 0x1170002u;
    stock.d.count = 9;
    ev[5] = ev[6] = ev[11] = (FxNativeEvent){0x2b8, 0x40590fc0, 0, 0x714};
    video_build(&v, &p, 101, 102, 3342);
    assert(v.events[0] == events[0] && v.events[4] == (uintptr_t)v.actions);
    assert(v.actions[5].callback == 102 && v.actions[6].callback == 102 && v.actions[11].callback == 102);
    assert(v.rows[9].word[0] == 3343 && v.rows[12].word[0] == 3344 && v.rows[12].word[6] == TONE_EXTRA_B2);
    video_bind_moves(&v, 1, 124);
    assert(v.actions[2].callback == 124 && v.actions[12].callback == 124);
    assert(v.events[0] == events[0] && ev[2].callback == 0x40590d74);
    for (unsigned i = 9; i < 13; ++i)
        assert((v.rows[i].word[4] & UINT32_C(0x0d)) == 0u);
    assert(video_admit(FILE_EXTRA_ID, 9, 2, 1, 0) && video_admit(STOCK_HV10, 11, 2, 0, 0));
    assert(video_admit(FILE_EXTRA_ID, 10, 4, 1, 0) && video_admit(STOCK_HV10, 12, 4, 0, 0));
    assert(!video_admit(FILE_EXTRA_ID, 10, 1, 1, 0) && !video_admit(FILE_EXTRA_ID, 10, 4, 1, 1));
    assert(!video_admit(STOCK_PR_HQ, 9, 0, 1, 0) && !video_admit(STOCK_HV10, 10, 1, 1, 0));
    assert(!video_admit(0x3184, 9, 1, 1, 0) && !video_admit(11837, 4, 1, 1, 0));
    /* RAW file types keep only stock rows: 0x3184 -> 0/1, 0x3185 -> 2/3. */
    assert(video_admit(STOCK_RAW_A, 0, 1, 1, 0) && video_admit(STOCK_RAW_A, 1, 1, 1, 0));
    assert(video_admit(STOCK_RAW_B, 2, 1, 1, 0) &&
           video_admit(STOCK_RAW_B, 3, 1, 1, 0));
    assert(!video_admit(STOCK_RAW_A, 2, 1, 1, 0) && !video_admit(STOCK_RAW_A, 9, 1, 1, 0));
    assert(!video_admit(STOCK_RAW_B, 0, 1, 1, 0) &&
           !video_admit(STOCK_RAW_B, 10, 1, 1, 0));
    assert(!video_admit(STOCK_RAW_A, 0, 1, 1, 1));
    assert(video_admit(FILE_SINGLE_ID, 0, 1, 0, 0) &&
           !video_admit(FILE_SINGLE_ID, 1, 1, 0, 0) &&
           !video_admit(FILE_SINGLE_ID, 0, 1, 0, 1));
}

extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void);

static void debug_request(uint16_t op, uint32_t id, uint32_t arg0, uint64_t address,
                          uint32_t arg1, uint8_t *reply, uint32_t *reply_bytes) {
    uint8_t raw[32];
    memset(raw, 0, sizeof(raw));
    memcpy(raw, "FDBG", 4u);
    raw[4] = 2u;
    raw[6] = (uint8_t)op;
    raw[7] = (uint8_t)(op >> 8);
    debug_put32(raw + 8, id);
    debug_put32(raw + 12, arg0);
    debug_put32(raw + 16, (uint32_t)address);
    debug_put32(raw + 20, (uint32_t)(address >> 32));
    debug_put32(raw + 24, arg1);
    *reply_bytes = 1024u;
    assert(fx_z63_debug_port_request(g_port, raw, sizeof(raw), reply, reply_bytes) == FX_PTP_OK);
    assert(*reply_bytes >= 32u && memcmp(reply, "FDBR", 4u) == 0);
    uint32_t status = 0u;
    memcpy(&status, reply + 12, sizeof(status));
    assert(status == FX_Z63_DEBUG_OK);
}

static void assert_diag_contains(const char *needle) {
    assert(g_port->fenestra_master_on == 1u);
    g_port->debug.attached = 1u;
    g_port->debug.enabled = 1u;
    g_port->debug.preimage_ok = 1u;
    uint8_t reply[1024];
    uint32_t bytes = 0u;
    debug_request(FX_Z63_DEBUG_DIAG_DUMP, 900u, 0u, 0u, 0u, reply, &bytes);
    assert(bytes == 32u + 16u);
    assert(g_diag_cfg_present == 1 && g_diag_new_present == 0);
    assert(g_diag_live_write_opens == 0u);
    char text[8193];
    uint32_t offset = 0u;
    uint32_t total = 0u;
    for (;;) {
        uint32_t want = 512u;
        if (total != 0u && total - offset < want)
            want = total - offset;
        if (want == 0u)
            break;
        debug_request(FX_Z63_DEBUG_DIAG_READ, 901u, offset, 0u, want, reply, &bytes);
        assert(bytes >= 32u + 16u);
        uint32_t actual = 0u;
        uint32_t chunk_total = 0u;
        memcpy(&actual, reply + 32u + 4u, sizeof(actual));
        memcpy(&chunk_total, reply + 32u + 8u, sizeof(chunk_total));
        assert(actual <= want && actual == bytes - 32u - 16u);
        assert(chunk_total <= (uint32_t)(sizeof(text) - 1u));
        if (total == 0u) {
            total = chunk_total;
            assert(total != 0u);
        } else {
            assert(chunk_total == total);
        }
        assert(offset + actual <= total);
        memcpy(text + offset, reply + 32u + 16u, actual);
        offset += actual;
        if (offset >= total || actual == 0u)
            break;
    }
    text[offset] = 0;
    assert(offset == total);
    assert(strstr(text, needle) != 0);
}

static uint32_t count_write_enable_logs(const FxZ63PortState *state) {
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < state->debug.log_count; ++i) {
        const FxZ63DebugLog *entry =
            &state->debug.logs[(state->debug.log_head + i) % FX_Z63_DEBUG_LOG_SLOTS];
        if (strstr(entry->text, "card write permission enabled by menu") != 0)
            ++count;
    }
    return count;
}

void fx_z63_menu_cat_stats(const FxZ63PortState *owner, uint32_t cat[4], uint32_t decl[4]);
static FxZ63Menu2Row live_row(const char *id, uint32_t place, int32_t order) {
    FxZ63Menu2Row row = {0};
    row.size = (uint32_t)sizeof(row);
    row.version = FX_Z63_MENU2_VERSION;
    strcpy(row.id, id);
    row.place = place;
    row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    row.order = order;
    memcpy(row.title_zh, u"A", sizeof(u"A"));
    memcpy(row.title_en, u"A", sizeof(u"A"));
    row.visible = 1u;
    row.enabled = 1u;
    return row;
}

/* The menu engine stores its widgets in a page when it enters it and reads
 * them back on every key press. Nothing a plugin does from its own task, and
 * no lookup of another page, may drop them while the page is open. */
static void open_page_keeps_its_widgets(FxZ63PortState *port) {
    static uint8_t surface, content;
    const uint64_t cells[3] = {UINT64_C(0x1111), UINT64_C(0x2222), UINT64_C(0x3333)};
    static const uint32_t pages[4] = {0x7014u, 0x7015u, 0x7016u, 0x7017u};
    static const uint32_t extra_place[2] = {FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,
                                            FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW};
    FxPlatformOwner owner = {0};
    owner.owner = 0x4c495645u;
    for (uint32_t c = 0u; c < 4u; ++c) {
        uint32_t cat[4], decl[4];
        fx_z63_menu_cat_stats(port, cat, decl);
        const uint32_t before = cat[c];
        uint32_t first = 0u, more[3] = {0u};
        FxZ63Menu2Row row = live_row("live.first", c + 1u, -100);
        assert(z63_menu2_register(port, &row, &owner, 0x4c495645u, &first) == FX_OK);
        FxNativePage *page = fx_z63_menu_page(2u, pages[c]);
        assert(page);
        const FxNativeDescriptor *desc = (const FxNativeDescriptor *)page->descriptor;
        assert(desc->count == before + 1u);
        /* entered */
        page->surface = (uintptr_t)&surface;
        page->content = (uintptr_t)&content;
        memcpy(page->unknown, cells, sizeof(cells));
        page->selected = 0u;
        /* A switch enters the open page again, and its new value builds the
         * page again. The engine gives its cells back only through the page:
         * lost ones are lost until the camera restarts. */
        for (uint32_t v = 1u; v <= 12u; ++v) {
            FxZ63Menu2Update flip = {.handle = first, .value = v & 1u, .visible = 1u, .enabled = 1u};
            assert(z63_menu2_update(port, first, &flip) == FX_OK);
            assert(fx_z63_menu_page(2u, pages[c]) == page);
            assert(page->surface == (uintptr_t)&surface && page->content == (uintptr_t)&content);
            assert(!memcmp(page->unknown, cells, sizeof(cells)));
        }
        const FxNativeRow top = ((const FxNativeRow *)desc->rows)[0];
        /* switched on: the worker declares more rows, here and elsewhere */
        row = live_row("live.same", c + 1u, -200);
        assert(z63_menu2_register(port, &row, &owner, 0x4c495645u, &more[0]) == FX_OK);
        for (uint32_t i = 0u; i < 2u; ++i) {
            row = live_row(i ? "live.sound" : "live.photo", extra_place[i], 5);
            assert(z63_menu2_register(port, &row, &owner, 0x4c495645u, &more[i + 1u]) == FX_OK);
        }
        FxZ63Menu2Update change = {.handle = first, .value = 1u, .visible = 1u, .enabled = 1u};
        assert(z63_menu2_update(port, first, &change) == FX_OK);
        assert(page->surface == (uintptr_t)&surface && page->content == (uintptr_t)&content);
        assert(page->identity >> 16 == pages[c] && desc->count == before + 1u);
        assert(!memcmp(&top, (const FxNativeRow *)desc->rows, sizeof(top)));
        /* diagnostics already count the row that the next entry will show */
        fx_z63_menu_cat_stats(port, cat, decl);
        assert(cat[c] == before + 2u && decl[c] == before + 2u);
        /* switched off again, still on the same page */
        for (uint32_t i = 0u; i < 3u; ++i)
            assert(z63_menu2_unregister(port, more[i]) == FX_OK);
        assert(page->surface == (uintptr_t)&surface && page->content == (uintptr_t)&content);
        /* no row left while the page is open: entering again is refused and
         * the open page stays usable */
        atomic_store(&port->fenestra_master_on, 0u);
        assert(!fx_z63_menu_page(2u, pages[c]));
        atomic_store(&port->fenestra_master_on, 1u);
        assert(page->surface == (uintptr_t)&surface && page->content == (uintptr_t)&content);
        assert(page->identity >> 16 == pages[c] && desc->count == before + 1u);
        /* the next entry shows the current rows */
        assert(z63_menu2_unregister(port, first) == FX_OK);
        assert(page->surface == (uintptr_t)&surface);
        (void)fx_z63_menu_page(2u, pages[c]);
        assert(!memcmp(page->unknown, cells, sizeof(cells)));
        page = fx_z63_menu_page(2u, pages[c]);
        assert((page ? ((const FxNativeDescriptor *)page->descriptor)->count : 0u) == before);
    }
    /* Stock pages that carry a plugin row: the camera looks every page up
     * again each time it opens one, also the page that is already open. */
    static const uint32_t stock[2] = {0x2bu, 0x2efu};
    for (uint32_t i = 0u; i < 2u; ++i) {
        uint32_t handle[2] = {0u};
        FxZ63Menu2Row row = live_row("live.one", extra_place[i], 5);
        assert(z63_menu2_register(port, &row, &owner, 0x4c495645u, &handle[0]) == FX_OK);
        FxNativePage *page = fx_z63_menu_page(2u, stock[i]);
        assert(page && page != fx_z63_page_original(2u, stock[i]));
        page->surface = (uintptr_t)&surface;
        page->content = (uintptr_t)&content;
        memcpy(page->unknown, cells, sizeof(cells));
        (void)fx_z63_menu_page(2u, 0x10au);
        assert(fx_z63_menu_page(2u, stock[i]) == page);
        assert(page->surface == (uintptr_t)&surface && page->content == (uintptr_t)&content);
        row = live_row("live.two", extra_place[i], 1);
        assert(z63_menu2_register(port, &row, &owner, 0x4c495645u, &handle[1]) == FX_OK);
        assert(z63_menu2_unregister(port, handle[0]) == FX_OK);
        assert(fx_z63_menu_page(2u, stock[i]) == page);
        assert(page->surface == (uintptr_t)&surface && page->content == (uintptr_t)&content);
        assert(!memcmp(page->unknown, cells, sizeof(cells)));
        const FxNativeDescriptor *desc = (const FxNativeDescriptor *)page->descriptor;
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(z63_menu2_slot(port, handle[1]), &ids);
        assert(((const FxNativeRow *)desc->rows)[desc->count - 1u].word[0] == ids.title);
        assert(z63_menu2_unregister(port, handle[1]) == FX_OK);
        assert(fx_z63_menu_page(2u, stock[i]) == fx_z63_page_original(2u, stock[i]));
    }
}

int main(void) {
    seed_af_text();
    native_video_test();
    r3d_fixture_init();
    init_stock_menu_fixture();
    static FxZ63PortState state1;
    memset(&state1, 0, sizeof(state1));
    fx_z63_item51_init(&state1.item51);
    g_port = &state1;
    fx_test_z63_file_type = FX_Z63_LOG_FILE_H265_10;
    g_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    g_tone_prores = FX_Z63_LOG_TONE_NLOG;
    g_gate_cfg_present = 0;
    g_hif_opens = 0u;
    {
        static FxZ63PortState no_font;
        memset(&no_font, 0, sizeof(no_font));
        g_fixture_font_plugin = 0;
        assert(fx_z63_font_boot(&no_font) == Z63_FONT_ERR_NOT_ACTIVE);
        assert(no_font.font_active == 0u);
        g_fixture_font_plugin = 1;
        g_fixture_font_fail = Z63_FONT_ERR_FORMAT;
        assert(fx_z63_font_boot(&no_font) == Z63_FONT_ERR_FORMAT);
        assert(no_font.font_active == 0u);
        g_fixture_font_fail = 0;
        g_fixture_font_timeout = 1;
        assert(fx_z63_font_boot(&no_font) < 0);
        assert(no_font.font_active == 0u);
        g_fixture_font_timeout = 0;
        assert(g_hif_opens == 0u);
    }
    {
        /* Font plugin arrives after attach: the APP_READY retry arms it and
         * updates the Port armed-mask mirror used by DIAG.TXT. */
        static FxZ63PortState late_font;
        memset(&late_font, 0, sizeof(late_font));
        g_port = &late_font;
        fx_z63_ptp_init(&late_font.ptp);
        fx_z63_debug_prepare(&late_font);
        fx_z63_ptp_probe(&late_font);
        const uint64_t font_mask = UINT64_C(1) << Z63_FEATURE_ZH_FONT;
        g_fixture_font_plugin = 0;
        assert(fx_z63_fenestra_gate_boot(&late_font) == Z63_GATE_OK);
        assert(late_font.font_active == 0u);
        assert(late_font.fenestra_adapter.font_armed == 0);
        assert((late_font.fenestra_armed_mask & font_mask) == 0u);
        assert(g_hif_opens == 0u);
        g_fixture_font_plugin = 1;
        /* The maintenance-worker late load must never block: the first tick
         * only posts the callback request, the next tick collects the ACK. */
        atomic_store_explicit(&late_font.app_ready, 1u, memory_order_release);
        late_font.maintenance_ticks = 10u;
        fx_z63_font_boot_if_attached(&late_font);
        assert(late_font.fenestra_adapter.font_armed == 0);
        assert(late_font.font_active == 0u);
        assert(g_hif_opens == 0u);
        late_font.maintenance_ticks = 11u;
        fx_z63_font_boot_if_attached(&late_font);
        assert(late_font.fenestra_adapter.font_armed == 1);
        assert(late_font.font_active == 1u);
        assert(late_font.fenestra_adapter.font_last_result == Z63_FONT_OK);
        assert((late_font.fenestra_armed_mask & font_mask) != 0u);
        assert(g_hif_opens == 1u);
        /* Armed now: further ticks neither post nor touch the HIF again. */
        fx_z63_font_boot_if_attached(&late_font);
        assert(g_hif_opens == 1u);
        assert(fx_z63_assets_font_restore(&late_font) == Z63_FONT_OK);
        assert(late_font.font_active == 0u);
        assert(g_ptrs_slot == (uint64_t)(uintptr_t)g_stock_ptrs);
        late_font.fenestra_adapter.font_armed = 0u;
        late_font.fenestra_armed_mask &= ~font_mask;
        atomic_store_explicit(&late_font.app_ready, 0u, memory_order_release);
        g_hif_opens = 0u;
        assert(fx_z63_fenestra_gate_boot(&late_font) == Z63_GATE_OK);
        assert(late_font.font_active == 1u);
        assert(late_font.fenestra_adapter.font_armed == 1);
        assert(late_font.fenestra_adapter.font_last_result == Z63_FONT_OK);
        assert((late_font.fenestra_armed_mask & font_mask) != 0u);
        assert(g_hif_opens == 1u);
        assert(fx_z63_assets_font_restore(&late_font) == Z63_FONT_OK);
        assert(late_font.font_active == 0u);
        assert(g_ptrs_slot == (uint64_t)(uintptr_t)g_stock_ptrs);
        g_gate_cfg_present = 0;
        g_hif_opens = 0u;
        g_port = &state1;
    }
    /* Port attach probes PTP before the gate boots, so the saved debug bridge arms. */
    fx_z63_ptp_init(&state1.ptp);
    fx_z63_debug_prepare(&state1);
    fx_z63_ptp_probe(&state1);

    /* 1. First boot defaults master ON, enables ZH_CN.HIF, projects Setup rows. */
    assert(fx_z63_fenestra_gate_boot(&state1) == Z63_GATE_OK);
    assert(g_gate_cfg_present == 0);
    atomic_store(&state1.app_ready, 1u);
    assert(state1.fenestra_master_on == 1u);
    assert(fx_z63_item51_master(&state1.item51) == 1);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_NRAW_OPENGATE));
    assert(!fx_z63_item51_opengate_available(&state1, 6u));
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_OPENGATE, 1) == Z63_GATE_OK);
    assert(fx_z63_item51_choose_opengate_row(&state1, 6u, 0x319bu));
    fx_test_z63_movie_state = 1u;
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_OPENGATE, 0) == Z63_GATE_ERR_STATE);
    assert(fx_z63_fenestra_gate_set_master(&state1, 0) == Z63_GATE_ERR_STATE);
    assert(fx_z63_fenestra_gate_restore_factory(&state1) == Z63_GATE_ERR_STATE);
    assert(fx_z63_item51_opengate(&state1, 6u, 0, 0));
    fx_test_z63_movie_state = 0u;
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_OPENGATE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_OPENGATE, 1) == Z63_GATE_OK);
    assert(!fx_z63_item51_opengate(&state1, 6u, 0, 0));
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_OPENGATE, 0) == Z63_GATE_OK);
    /* Debug bridge is default-off; the System menu toggle is the explicit arm. */
    assert(fx_z63_fenestra_feature_allowed(&state1, "debug_bridge") == 0);
    assert(state1.debug.enabled == 0u);
    assert(atomic_load(&state1.ptp.enabled) == 0u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.nlog_nr") == 1);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.log_type") == 0);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.view_assist") == 0);
    assert(fx_z63_fenestra_feature_allowed(&state1, "item51.custom_lut") == 0);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_VIEW_ASSIST, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_3D_LUT, 1) == Z63_GATE_OK);
    FxZ63NlogNrPlan nlog_plan;
    memset(&nlog_plan, 0, sizeof(nlog_plan));
    nlog_plan.active = 1u;
    nlog_plan.r115_stock_result = 2u;
    nlog_plan.r115_key0 = FX_Z63_TONE_KEY_TONE_H265;
    nlog_plan.r115_key1 = FX_Z63_TONE_KEY_TONE_PRORES;
    nlog_plan.frame_tone = 2u;
    nlog_plan.file_type_key = FX_Z63_TONE_KEY_FILE_TYPE;
    nlog_plan.file_type0 = 3u;
    nlog_plan.file_type1 = 4u;
    nlog_plan.level_key = FX_Z63_TONE_KEY_NLOG_NR_LEVEL;
    nlog_plan.level_count = FX_Z63_NLOG_NR_COUNT;
    nlog_plan.mirror_allowed = 1u;
    nlog_plan.mirror_selected = 1u;
    nlog_plan.mirror_level = FX_Z63_NLOG_NR_NORMAL;
    assert(z63_svc_nlog_nr_configure(&state1, &nlog_plan) == FX_OK);
    assert(atomic_load_explicit(&state1.item51.nlog_nr, memory_order_acquire) ==
           FX_Z63_NLOG_NR_NORMAL);
    assert(fx_z63_item51_select_log_type(&state1, FX_Z63_LOG_LOG3G10) == 1);
    assert(fx_z63_item51_apply_view_assist(&state1, FX_Z63_VIEW_ASSIST_ON) == 0);
    assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(state1.font_active == 1u);
    assert(state1.fenestra_adapter.font_armed == 1);
    assert(g_hif_opens == 1u);
    assert(g_gate_cfg_present == 1);
    fx_z63_menu_reserve(&state1);
    void *reserved1 = state1.menu_reserved;
    assert(reserved1 != 0);
    fx_z63_menu_install(&state1);
    assert(state1.menu == (uintptr_t)reserved1);
    assert(state1.menu_reserved == 0);
    assert(atomic_load(&state1.menu_install_reason) == FX_Z63_MENU_OK);

    FxNativePage *fen_page = fx_z63_menu_page(2u, 0x7000u);
    assert(fen_page != &g_setup_page);
    FxNativeDescriptor *fen_desc = (FxNativeDescriptor *)(uintptr_t)fen_page->descriptor;
    assert(fen_desc->count == 10u); /* Switch, Status, DevMode, 4 categories, Restore, Update plugins, About */
    const uint16_t *txt = 0;
    uint32_t txt_bytes = 0u;
    FxNativeRow *fen_rows = (FxNativeRow *)(uintptr_t)fen_desc->rows;
    assert(fen_rows[2].word[6] == 0x7ff9u && fen_rows[2].word[0] == DEV_MODE_TEXT);
    fx_z63_menu_text(1, (int32_t)fen_rows[2].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"开发者模式: 关闭"));
    /* With 0 plugins declared, all four Extensions category pages are empty. */
    {
        extern void fx_z63_menu_cat_stats(const FxZ63PortState *, uint32_t[4], uint32_t[4]);
        uint32_t cat[4] = {99u, 99u, 99u, 99u}, decl[4] = {99u, 99u, 99u, 99u};
        fx_z63_menu_cat_stats(&state1, cat, decl);
        for (int ci = 0; ci < 4; ++ci)
            assert(cat[ci] == 0u && decl[ci] == 0u);
    }
    fx_z63_menu_text(1, 3474, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    fx_z63_menu_text(1, 3481, &txt, &txt_bytes);
    assert(u16_eq(txt, u"开发者模式: 关闭"));
    fx_z63_menu_text(1, (int32_t)fen_rows[3].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"照片功能 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[4].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"视频功能 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[5].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"对焦与模型 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[6].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"系统与调试 >"));
    static const uint16_t *const main_help[] = {
        u"关闭会隐藏扩展并恢复默认行为",
        u"显示当前声明的行数与字体状态",
        u"允许电脑调试连接并读写卡上文件",
        u"已加载的照片类插件开关",
        u"已加载的视频类插件开关",
        u"已加载的对焦类插件开关",
        u"已加载的系统类插件开关",
        u"关闭全部扩展并恢复默认设置",
        u"不用重启，按开关和卡上文件更新",
        u"查看版本、许可证和版权说明",
    };
    for (uint32_t i = 0u; i < sizeof(main_help) / sizeof(main_help[0]); ++i) {
        fx_z63_menu_text(1, (int32_t)fen_rows[i].word[1], &txt, &txt_bytes);
        assert(txt_bytes && u16_eq(txt, main_help[i]));
    }

    /* About page: built on first use, then the same page every time. */
    FxNativePage *about = fx_z63_menu_page(2u, 0x7002u);
    assert(about && about != &g_setup_page && fx_z63_menu_page(2u, 0x7002u) == about);
    FxNativeDescriptor *about_desc = (FxNativeDescriptor *)(uintptr_t)about->descriptor;
    assert(about_desc->count == 5u);
    for (uint32_t i = 0u; i < about_desc->count; ++i) {
        const FxNativeRow *row = (const FxNativeRow *)(uintptr_t)about_desc->rows + i;
        fx_z63_menu_text(1, (int32_t)row->word[0], &txt, &txt_bytes);
        assert(txt_bytes);
        fx_z63_menu_text(1, (int32_t)row->word[1], &txt, &txt_bytes);
        assert(txt_bytes);
    }

    /* With zero plugins declared, all four Extensions category pages are empty. */
    assert(fx_z63_menu_page(2u, 0x7014u) == 0);
    assert(fx_z63_menu_page(2u, 0x7015u) == 0);
    assert(fx_z63_menu_page(2u, 0x7016u) == 0);
    assert(fx_z63_menu_page(2u, 0x7017u) == 0);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_DEHAZE));
    {
        FxNativeMenu *main_menu = (FxNativeMenu *)fen_page;
        /* Developer Mode lives on the Port main page (row 2), default OFF; one
         * toggle opens both the debug bridge and card write. */
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
        assert(row_select_cb(main_menu, 2u)(0) == 1u);
        assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
        assert(fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
        assert(state1.debug.write_enabled == 1u);
        assert(row_select_cb(main_menu, 2u)(0) == 1u);
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
        assert(state1.debug.write_enabled == 0u);
        /* Fail closed when the PTP preimage is not ready: arm refused + rolled back. */
        atomic_store(&state1.ptp_ready, 0u);
        assert(row_select_cb(main_menu, 2u)(0) == 0u);
        assert(!fx_z63_fenestra_feature_allowed(&state1, "debug_bridge"));
        assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
        assert(state1.debug.write_enabled == 0u);
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        atomic_store(&state1.ptp_ready, 1u);
        assert(row_select_cb(main_menu, 2u)(0) == 1u);
        assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
        assert(fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
        assert(state1.debug.write_enabled == 1u);
        /* Power-off must not hang on a bridge stuck in the card driver. */
        atomic_store(&state1.debug_lock, 1u);
        fx_z63_debug_shutdown(&state1);
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        assert(state1.debug.attached == 0u && state1.debug_token == 0u);
        assert(atomic_load(&state1.debug_lock) == 1u);
        atomic_store(&state1.debug_lock, 0u);
        assert(fx_z63_fenestra_feature_allowed(&state1, "debug_bridge"));
        assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                                Z63_FEATURE_DEBUG_BRIDGE, 0) == Z63_GATE_OK);
        assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                                Z63_FEATURE_DEBUG_BRIDGE, 1) == Z63_GATE_OK);
        assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
        fx_z63_debug_shutdown(&state1);
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        assert(atomic_load(&state1.debug_lock) == 0u);
        assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                                Z63_FEATURE_DEBUG_BRIDGE, 0) == Z63_GATE_OK);
        assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                                Z63_FEATURE_DEBUG_BRIDGE, 1) == Z63_GATE_OK);
        assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 0) == Z63_GATE_OK);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 1) == Z63_GATE_OK);
        assert(state1.debug.write_enabled == 1u);
    }
    assert(fx_z63_menu_page(2u, 0x700Du) == 0);
    /* Photo pages remain stock when no plugin declares rows for them. */
    assert(fx_z63_menu_page(2u, 0x2bu) == fx_z63_page_original(2u, 0x2bu));
    assert(fx_z63_menu_page(2u, 0x2cu) == fx_z63_page_original(2u, 0x2cu));
    assert(fx_z63_menu_page(2u, 0x2du) == fx_z63_page_original(2u, 0x2du));

    FxNativeDescriptor *setup_desc = (FxNativeDescriptor *)(uintptr_t)g_setup_page.descriptor;
    assert(setup_desc->count == 51u); /* 1 Fenestra + 50 stock; unready Setup rows hidden */
    assert(fx_z63_menu_font(1, 3285) == Z63_FONT_FID_ZH_CN);

    fx_z63_menu_text(1, 3285, &txt, &txt_bytes);
    assert(u16_eq(txt, u"扩展功能"));
    fx_z63_menu_text(1, 3286, &txt, &txt_bytes);
    assert(u16_eq(txt, u"扩展功能 总开关: 开启"));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(u16_eq(txt, u"状态: 已加载 0"));
    /* Dehaze policy lives in its WLM; the Port gate only tracks the switch. */
    assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                             Z63_FEATURE_DEHAZE, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_DEHAZE));
    assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                             Z63_FEATURE_DEHAZE, 0) == Z63_GATE_OK);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_DEHAZE));
    fx_z63_menu_text(1, 3288, &txt, &txt_bytes);
    assert(u16_eq(txt, u"恢复默认设置"));
    fx_z63_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    assert(vcl_attach());
    FxZ63VideoColorView vcl_view;
    memset(&vcl_view, 0, sizeof(vcl_view));
    vcl_view.flags = FX_Z63_VIDEO_COLOR_VIEW_ACTIVE;
    vcl_view.log_type = FX_Z63_LOG_LOG3G10;
    vcl_view.log_selected = 1u;
    vcl_view.supported_logs = 7u;
    vcl_view.format_type = FX_Z63_LOG_FILE_H265_10;
    vcl_view.lut_route = FX_Z63_VA_MODE_BOTH;
    vcl_view.lut_strength = FX_Z63_LUT3D_STRENGTH_100;
    vcl_view.lut_file_idx = FX_Z63_LUT3D_FILE_OFF;
    vcl_view.va_mode = FX_Z63_VIEW_ASSIST_ON;
    vcl_view.va_selected = 1u;
    assert(vcl_publish(&vcl_view));
    /* Hardcoded feature labels and help strings are gone from the Port. */
    fx_z63_menu_text(1, 3338, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3339, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3340, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3341, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    for (int i = 0; i < 5; ++i) {
        fx_z63_menu_text(1, 3469 + i, &txt, &txt_bytes);
        assert(txt_bytes == 0u);
    }
    fx_z63_menu_text(1, 3343, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3345, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3346, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3350, &txt, &txt_bytes);
    assert(txt_bytes == 0u);

    /* Native Video page stays untouched until a plugin declares a native video row. */
    uintptr_t saved_setup_desc = g_setup_page.descriptor;
    g_setup_page.descriptor = (uintptr_t)&g_stock_desc;
    FxNativePage *vid_page = fx_z63_menu_page(2u, 0x010au);
    assert(vid_page == &g_video_page);
    const FxNativeDescriptor *vid_desc = (const FxNativeDescriptor *)(uintptr_t)vid_page->descriptor;
    assert(vid_desc->count == FX_Z63_VIDEO_STOCK_ROWS);
    const FxNativeRow *vrows = (const FxNativeRow *)(uintptr_t)vid_desc->rows;
    assert(vrows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
    assert(vrows[10].word[0] == g_video_rows[10].word[0]);
    assert(!fx_z63_menu_page(2u, 0x7007u) && !fx_z63_menu_page(2u, 0x700au));
    fx_z63_menu_text(1, 3305, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3344, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    /* Without a declared NATIVE_VIDEO_TONE row, stock tone badges stay "stock". */
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    g_tone_h265 = FX_Z63_LOG_TONE_LOG3G10;
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    g_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    vcl_view.log_type = FX_Z63_LOG_SLOG3;
    assert(vcl_publish(&vcl_view));
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    g_tone_prores = FX_Z63_LOG_TONE_SDR;
    g_tone_h265 = FX_Z63_LOG_TONE_HLG;
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    vcl_view.log_type = FX_Z63_LOG_LOG3G10;
    assert(vcl_publish(&vcl_view));
    g_tone_prores = g_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    vcl_view.flags = 0u;
    vcl_view.log_selected = 0u;
    assert(vcl_publish(&vcl_view));
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    vcl_view.flags = FX_Z63_VIDEO_COLOR_VIEW_ACTIVE;
    vcl_view.log_selected = 1u;
    vcl_view.log_type = FX_Z63_LOG_NLOG;
    assert(vcl_publish(&vcl_view));
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    vcl_view.log_type = FX_Z63_LOG_LOG3G10;
    assert(vcl_publish(&vcl_view));
    g_tone_prores = g_tone_h265 = 0u;
    FxNativePage *h265_opt_page = fx_z63_menu_page(2u, 0x7004u);
    assert(h265_opt_page == 0);
    fx_z63_menu_text(1, 3298, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    g_setup_page.descriptor = saved_setup_desc;

    /* LUT & VA pages appear once the color plugin declares its tone and assist rows. */
    uint32_t vcl_tone_handle = 0u, vcl_va_handle = 0u;
    {
        FxPlatformOwner vcl_row_owner = {0};
        vcl_row_owner.owner = 0x56434c01u;
        FxZ63Menu2Row tone_decl = {0};
        tone_decl.size = (uint32_t)sizeof(tone_decl);
        tone_decl.version = FX_Z63_MENU2_VERSION;
        strcpy(tone_decl.id, "videocol.log");
        tone_decl.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE;
        tone_decl.control = FX_Z63_MENU2_CONTROL_CHOICE;
        tone_decl.order = 10;
        memcpy(tone_decl.title_zh, u"Log", sizeof(u"Log"));
        memcpy(tone_decl.title_en, u"Log", sizeof(u"Log"));
        memcpy(tone_decl.options[0], u"N-Log", sizeof(u"N-Log"));
        memcpy(tone_decl.options[1], u"S-Log3", sizeof(u"S-Log3"));
        memcpy(tone_decl.options[2], u"Log3G10", sizeof(u"Log3G10"));
        tone_decl.option_count = 3u;
        tone_decl.value = 1u;
        tone_decl.visible = 1u;
        tone_decl.enabled = 1u;
        assert(z63_menu2_register(&state1, &tone_decl, &vcl_row_owner, 0x56434c01u, &vcl_tone_handle) == FX_OK);
        FxZ63Menu2Row va_decl = tone_decl;
        strcpy(va_decl.id, "videocol.va");
        va_decl.place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST;
        va_decl.option_count = 4u;
        memset(va_decl.options, 0, sizeof(va_decl.options));
        memcpy(va_decl.options[0], u"关闭", sizeof(u"关闭"));
        memcpy(va_decl.options[1], u"仅监看", sizeof(u"仅监看"));
        memcpy(va_decl.options[2], u"仅录制", sizeof(u"仅录制"));
        memcpy(va_decl.options[3], u"监看+录制", sizeof(u"监看+录制"));
        va_decl.value = 3u;
        assert(z63_menu2_register(&state1, &va_decl, &vcl_row_owner, 0x56434c01u, &vcl_va_handle) == FX_OK);
    }
    /* Legacy Port-hardcoded LUT pages (0x7019..0x701c) are permanently removed. */
    assert(!fx_z63_menu_page(2u, 0x7019u) && !fx_z63_menu_page(2u, 0x701au) &&
           !fx_z63_menu_page(2u, 0x701bu) && !fx_z63_menu_page(2u, 0x701cu));
    /* Dynamic list control (FX_Z63_MENU2_CONTROL_LIST): chunked upload,
     * selection stays put with no hint text, auto-paging >34 items, and free on clear/unreg. */
    {
        FxPlatformOwner list_owner = {0};
        list_owner.owner = 0x56434c01u;
        FxZ63Menu2Row list_decl = {0};
        list_decl.size = (uint32_t)sizeof(list_decl);
        list_decl.version = FX_Z63_MENU2_VERSION;
        strcpy(list_decl.id, "test.dynlist");
        list_decl.place = FX_Z63_MENU_PLACE_OWN_PAGE;
        list_decl.control = FX_Z63_MENU2_CONTROL_LIST;
        list_decl.order = 10;
        memcpy(list_decl.title_zh, u"文件", sizeof(u"文件"));
        memcpy(list_decl.title_en, u"File", sizeof(u"File"));
        list_decl.value = FX_Z63_MENU2_LIST_NO_SELECTION;
        list_decl.visible = 1u;
        list_decl.enabled = 1u;
        uint32_t list_handle = 0u;
        assert(z63_menu2_register(&state1, &list_decl, &list_owner, 0x56434c01u, &list_handle) == FX_OK);
        /* Upload 40 items in chunks of 12 (tests multi-chunk and >34 paging). */
        for (uint32_t off = 0u; off < 40u; off += FX_Z63_MENU2_LIST_CHUNK) {
            FxZ63Menu2ListChunk chunk = {0};
            chunk.handle = list_handle;
            chunk.total = 40u;
            chunk.offset = off;
            chunk.count = (40u - off) < FX_Z63_MENU2_LIST_CHUNK ? (40u - off) : FX_Z63_MENU2_LIST_CHUNK;
            chunk.selected = 35u;
            for (uint32_t i = 0u; i < chunk.count; ++i) {
                uint32_t g = off + i;
                chunk.labels[i][0] = 'F';
                chunk.labels[i][1] = (uint16_t)('0' + (g / 10u));
                chunk.labels[i][2] = (uint16_t)('0' + (g % 10u));
            }
            assert(z63_menu2_list_set(&state1, list_handle, &chunk) == FX_OK);
        }
        FxZ63Menu2Slot *list_slot = z63_menu2_slot(&state1, list_handle);
        assert(list_slot != 0);
        uint32_t l_total = 0u, l_sel = 0u;
        assert(z63_menu2_list_info(&state1, list_slot, &l_total, &l_sel));
        assert(l_total == 40u && l_sel == 35u);
        FxZ63Menu2Text l_ids = {0};
        z63_menu2_text_ids(list_slot, &l_ids);
        fx_z63_menu_text(1, (int32_t)l_ids.title, &txt, &txt_bytes);
        assert(u16_eq(txt, u"文件: F35"));
        assert(z63_menu2_list_select(&state1, list_slot, 12u) == 1u);
        FxZ63Menu2Event lev = {0};
        assert(z63_menu2_next_event(&state1, list_handle, &lev) == FX_OK);
        assert(lev.event == FX_Z63_MENU2_CONTROL_LIST && lev.value == 12u);
        assert(z63_menu2_list_clear(&state1, list_handle) == FX_OK);
        assert(!z63_menu2_list_info(&state1, list_slot, &l_total, &l_sel));
        assert(z63_menu2_unregister(&state1, list_handle) == FX_OK);
    }
    FxNativePage *va_page = fx_z63_menu_page(2u, 0x700bu);
    assert(va_page != 0);
    FxNativeDescriptor *va_desc = (FxNativeDescriptor *)(uintptr_t)va_page->descriptor;
    assert(va_desc->count == 4u);
    const FxNativeRow *va_rows = (const FxNativeRow *)(uintptr_t)va_desc->rows;
    assert(va_rows[0].word[6] == 0x7e50u && va_rows[1].word[6] == 0x7e51u &&
           va_rows[2].word[6] == 0x7e52u && va_rows[3].word[6] == 0x7e53u);
    /* VA option rows come from the plugin's declared menu2 text IDs, not 3497..3500. */
    assert(va_rows[0].word[0] >= 3670u &&
           va_rows[3].word[0] == va_rows[0].word[0] + 3u);
    /* Old hardcoded LUT text IDs now fall through (no Port LUT text). */
    fx_z63_menu_text(1, 3482, &txt, &txt_bytes);
    assert(!u16_eq(txt, u"3D LUT: 关闭"));
    /* VA menu row clicks now dispatch strictly via z63.menu v2 events (not video_color UI queue). */
    FxNativeMenu *va_menu = (FxNativeMenu *)va_page;
    FxZ63Menu2Event va_ev = {0};
    for (uint32_t m = 0u; m < 4u; ++m) {
        va_page->selected = (uint16_t)m;
        va_page->tail = 0u;
        assert(row_select_cb(va_menu, m)(0) == 1u);
        assert(z63_menu2_next_event(&state1, vcl_va_handle, &va_ev) == FX_OK);
        assert(va_ev.value == m);
        assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    }
    /* Without any N-RAW/H.265 plugin row declared, 0x10a stays the stock page. */
    FxNativePage *video_page = fx_z63_menu_page(2u, 0x10au);
    assert(video_page == &g_video_page);
    FxNativeDescriptor *video_desc = (FxNativeDescriptor *)(uintptr_t)video_page->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_STOCK_ROWS);
    FxNativeRow *video_rows = (FxNativeRow *)(uintptr_t)video_desc->rows;
    assert(video_rows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
    assert(video_rows[10].word[0] == g_video_rows[10].word[0]);
    /* Video interlock: gate-controlled features (driven directly via gate API,
     * since menu rows are strictly plugin-declared via z63.menu v2). */
    {
        /* Verify pre-APP_READY toggle defers R3D patch install until APP_READY. */
        atomic_store(&state1.app_ready, 0u);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_R3D_NE, 1) == Z63_GATE_OK);
        assert(atomic_load(&state1.r3d_pending) == 1u);
        assert(atomic_load(&state1.r3d_written) == 0u);
        assert(fx_z63_fenestra_feature_allowed(&state1, "r3d_ne") == 1);
        assert(z63_fenestra_adapter_feature_enabled(&state1.fenestra_adapter,
                                                    Z63_FEATURE_R3D_NE) == 1);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_VIDEO_COLOR_LUT, 1) ==
               Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "video_color_lut") == 1);
        assert(z63_fenestra_adapter_feature_enabled(&state1.fenestra_adapter,
                                                    Z63_FEATURE_VIDEO_COLOR_LUT) == 1);
        /* Verify pre-APP_READY toggle defers R3D patch install until APP_READY. */
        atomic_store(&state1.app_ready, 0u);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_R3D_NE, 0) == Z63_GATE_OK);
        assert(atomic_load(&state1.r3d_pending) == 0u);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_VIDEO_COLOR_LUT, 0) ==
               Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "r3d_ne") == 0);
        assert(fx_z63_fenestra_feature_allowed(&state1, "video_color_lut") == 0);

        /* APP_READY install, writable SDK status/SET/CLEAR, selector restore. */
        atomic_store(&state1.app_ready, 1u);
        uint32_t saved_r3d_type = fx_test_z63_file_type;
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_R3D_NE, 1) ==
               Z63_GATE_OK);
        assert(atomic_load(&state1.r3d_written) == 1u);
        assert(atomic_load(&state1.r3d_state) == FX_Z63_R3D_ARMED);
        const FxPlatform *platform = fx_z63_sdk_platform();
        const FxNamedBinding *r3d = find_binding(platform, "camera.video.r3d_ne");
        FxPlatformOwner r3d_owner = {0};
        uint64_t r3d_cookie = 0u;
        assert(r3d);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     r3d, &r3d_owner, 1u, &r3d_cookie, 0, 0) == FX_OK);
        FxServiceRequest r3d_req = {0};
        FxServiceReply r3d_reply = {0};
        uint32_t revision = 0u, enabled = 0u, mode = 0u;
        r3d_req.arg[2] = 0u;
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     r3d, &r3d_owner, 1u, &r3d_cookie,
                                     &r3d_req, &r3d_reply) == FX_OK);
        assert(r3d_reply.bytes == 24u);
        memcpy(&revision, r3d_reply.data + 0u, 4u);
        memcpy(&enabled, r3d_reply.data + 8u, 4u);
        memcpy(&mode, r3d_reply.data + 12u, 4u);
        assert(enabled == 0u && mode == 7u);

        struct { uint32_t expected_revision, enabled, mode_id, flags; } r3d_set = {
            revision, 1u, 7u, 0u
        };
        r3d_req.arg[2] = 1u;
        r3d_req.bytes = sizeof(r3d_set);
        memcpy(r3d_req.data, &r3d_set, sizeof(r3d_set));
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     r3d, &r3d_owner, 1u, &r3d_cookie,
                                     &r3d_req, &r3d_reply) == FX_OK);
        assert(fx_test_z63_file_type == 7u);
        memcpy(&revision, r3d_reply.data + 0u, 4u);
        memcpy(&enabled, r3d_reply.data + 8u, 4u);
        memcpy(&mode, r3d_reply.data + 12u, 4u);
        assert(enabled == 1u && mode == 7u);

        r3d_req.bytes = 0u;
        r3d_req.arg[2] = 2u;
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     r3d, &r3d_owner, 1u, &r3d_cookie,
                                     &r3d_req, &r3d_reply) == FX_OK);
        assert(fx_test_z63_file_type == saved_r3d_type);
        assert(atomic_load(&state1.r3d_written) == 1u);
        assert(atomic_load(&state1.r3d_state) == FX_Z63_R3D_ARMED);
        memcpy(&revision, r3d_reply.data + 0u, 4u);
        memcpy(&enabled, r3d_reply.data + 8u, 4u);
        memcpy(&mode, r3d_reply.data + 12u, 4u);
        assert(enabled == 0u && mode == 7u);

        r3d_set.expected_revision = revision;
        r3d_req.arg[2] = 1u;
        r3d_req.bytes = sizeof(r3d_set);
        memcpy(r3d_req.data, &r3d_set, sizeof(r3d_set));
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     r3d, &r3d_owner, 1u, &r3d_cookie,
                                     &r3d_req, &r3d_reply) == FX_OK);
        assert(fx_test_z63_file_type == 7u);
        r3d_req.bytes = 0u;
        r3d_req.arg[2] = 2u;
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     r3d, &r3d_owner, 1u, &r3d_cookie,
                                     &r3d_req, &r3d_reply) == FX_OK);
        assert(fx_test_z63_file_type == saved_r3d_type);

        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_R3D_NE, 0) ==
               Z63_GATE_OK);
        assert(atomic_load(&state1.r3d_written) == 0u);
        assert(fx_z63_r3d_ne_state() == FX_Z63_R3D_STOCK);
        assert(fx_test_z63_file_type == saved_r3d_type);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     r3d, &r3d_owner, 2u, &r3d_cookie, 0, 0) ==
               FX_CAPABILITY);

        /* A failed native GET keeps the restore visible and retryable. */
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_R3D_NE, 1) ==
               Z63_GATE_OK);
        g_r3d_native_get_fail = 1u;
        assert(fx_z63_fenestra_gate_r3d_clear(&state1) == Z63_GATE_ERR_ROLLBACK);
        assert(atomic_load(&state1.r3d_last_result) == FX_IO);
        g_r3d_native_get_fail = 0u;
        assert(fx_z63_fenestra_gate_r3d_clear(&state1) == Z63_GATE_OK);
        assert(atomic_load(&state1.r3d_written) == 0u);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_R3D_NE, 0) ==
               Z63_GATE_OK);

        /* While the Port stops, a sidecar file may be closed, named or removed; nothing else is served. */
        {
            const int saved_mounted = g_mounted, saved_aborted = g_aborted;
            const FxNamedBinding *gyro = find_binding(platform, "camera.motion.gyro");
            FxPlatformOwner gyro_owner = {0};
            FxServiceRequest gyro_req = {0};
            FxServiceReply gyro_reply = {0};
            uint64_t gyro_cookie = 0u;
            assert(gyro);
            assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_GYRO_GCSV, 1) == Z63_GATE_OK);
            atomic_store(&gyro_owner.phase, FX_OWNER_RUNNING);
            g_mounted = 1;
            g_aborted = 1;
            for (uint32_t op = FX_Z63_GYRO_STATUS; op <= FX_Z63_GYRO_CLIP_RELEASE; ++op) {
                const int finishes = op == FX_Z63_GYRO_FILE_CLOSE || op == FX_Z63_GYRO_FILE_REMOVE ||
                    op == FX_Z63_GYRO_FILE_RENAME;
                gyro_req.arg[2] = op;
                const FxResult served = platform->io.resource(platform->io.context, FX_RESOURCE_CALL, gyro,
                    &gyro_owner, 1u, &gyro_cookie, &gyro_req, &gyro_reply);
                assert((served != FX_INTERRUPTED) == finishes);
            }
            g_mounted = 0;
            gyro_req.arg[2] = FX_Z63_GYRO_FILE_CLOSE;
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL, gyro, &gyro_owner, 1u,
                                         &gyro_cookie, &gyro_req, &gyro_reply) == FX_INTERRUPTED);
            g_mounted = saved_mounted;
            g_aborted = saved_aborted;
        }

        uint32_t restores = g_prores_restore_calls;
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 0) == Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "prores_ctrl") == 0);
        assert(g_prores_restore_calls > restores);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 1) == Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "prores_ctrl") == 1);

        uint32_t item_value = 0u;
        assert(fx_z63_item51_log_type(&state1, &item_value) == 1 &&
               item_value == FX_Z63_LOG_LOG3G10);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 0) == Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "item51.log_type") == 0);
        assert(fx_z63_item51_log_type(&state1, &item_value) == 0);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 1) == Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "item51.log_type") == 1);
        assert(fx_z63_item51_log_type(&state1, &item_value) == 0);

        const FxNamedBinding *color = find_binding(platform, "camera.video.color");
        const FxNamedBinding *desq = find_binding(platform, "camera.video.desqueeze");
        const FxNamedBinding *prores = find_binding(platform, "camera.video.codec_prores");
        const FxNamedBinding *session = find_binding(platform, "camera.video.record_session");
        FxPlatformOwner owner = {0};
        uint64_t cookie = 0u;
        assert(color && desq && prores && session);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     r3d, &owner, 1u, &cookie, 0, 0) == FX_CAPABILITY);
        /* The color plugin may attach while gated off to publish stock UI;
         * mutating calls stay gated until video_color_lut is enabled. */
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     color, &owner, 1u, &cookie, 0, 0) == FX_OK);
        /* camera.video.desqueeze may attach while gated off; only its calls
         * check the switch. Released again so that the next owner can attach. */
        uint64_t desq_cookie = 0u;
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     desq, &owner, 1u, &desq_cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_DETACH,
                                     desq, &owner, 1u, &desq_cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     prores, &owner, 1u, &cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     session, &owner, 1u, &cookie, 0, 0) == FX_OK);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 0) == Z63_GATE_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     prores, &owner, 2u, &cookie, 0, 0) == FX_CAPABILITY);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     session, &owner, 2u, &cookie, 0, 0) == FX_CAPABILITY);
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 1) == Z63_GATE_OK);
    }
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_feature_allowed(&state1, "h265_quality") == 0);
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    video_desc = (FxNativeDescriptor *)(uintptr_t)fx_z63_menu_page(2u, 0x10au)->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_STOCK_ROWS);
    video_rows = (FxNativeRow *)(uintptr_t)video_desc->rows;
    assert(video_rows[9].word[6] == FX_Z63_VIDEO_NRAW_STOCK_ROW_ID);
    assert(video_rows[10].word[0] == g_video_rows[10].word[0]);
    {
        static FxZ63PortState state_mask;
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
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_feature_allowed(&state1, "h265_quality") == 1);
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    video_desc = (FxNativeDescriptor *)(uintptr_t)fx_z63_menu_page(2u, 0x10au)->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_STOCK_ROWS);

    /* Disabling all video features removes those rows and restores stock video page. */
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_TIER, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DESQUEEZE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NLOG_NR, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_3D_LUT, 0) == Z63_GATE_OK);
    assert(z63_menu2_unregister(&state1, vcl_tone_handle) == FX_OK);
    assert(z63_menu2_unregister(&state1, vcl_va_handle) == FX_OK);
    assert(fx_z63_menu_page(2u, 0x10au) == fx_z63_page_original(2u, 0x10au));
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    assert(fx_z63_menu_page(2u, 0x7006u) == fx_z63_page_original(2u, 0x7006u));
    assert(fx_z63_menu_page(2u, 0x7007u) == 0);
    assert(fx_z63_menu_page(2u, 0x7009u) == fx_z63_page_original(2u, 0x7009u));
    assert(fx_z63_menu_page(2u, 0x700au) == 0);
    assert(fx_z63_menu_page(2u, 0x7019u) == 0);
    assert(fx_z63_menu_page(2u, 0x701au) == 0);
    assert(fx_z63_menu_page(2u, 0x701bu) == 0);
    assert(fx_z63_menu_page(2u, 0x701cu) == 0);
    /* The color plugin owns the VA page. With its main gate off the Port
     * must expose only stock pages rather than a stale plugin view. */
    assert(fx_z63_menu_page(2u, 0x700bu) == 0);

    {
        const FxPlatform *platform = fx_z63_sdk_platform();
        const FxNamedBinding *desq = find_binding(platform, "camera.video.desqueeze");
        FxPlatformOwner owner = {0};
        assert(desq != 0);
        /* Attaching never depends on the switch; the calls do. */
        uint64_t desq_cookie = 0u;
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     desq, &owner, 1u, &desq_cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_DETACH,
                                     desq, &owner, 1u, &desq_cookie, 0, 0) == FX_OK);
    }
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_TIER, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DESQUEEZE, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NLOG_NR, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_3D_LUT, 1) == Z63_GATE_OK);
    /* Gate bits alone never alter the stock Video page; a plugin declaration does. */
    assert(fx_z63_menu_page(2u, 0x10au) == fx_z63_page_original(2u, 0x10au));
    {
        FxPlatformOwner h265_owner = {0};
        h265_owner.owner = 0x48323635u;
        FxZ63Menu2Row h265_decl = {0};
        h265_decl.size = (uint32_t)sizeof(h265_decl);
        h265_decl.version = FX_Z63_MENU2_VERSION;
        strcpy(h265_decl.id, "h265q.mode");
        h265_decl.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265;
        h265_decl.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        h265_decl.order = 10;
        memcpy(h265_decl.title_zh, u"H.265", sizeof(u"H.265"));
        memcpy(h265_decl.title_en, u"H.265", sizeof(u"H.265"));
        h265_decl.visible = 1u;
        h265_decl.enabled = 1u;
        uint32_t h265_h = 0u;
        assert(z63_menu2_register(&state1, &h265_decl, &h265_owner, 0x48323635u, &h265_h) == FX_OK);
        assert(fx_z63_menu_page(2u, 0x10au) != fx_z63_page_original(2u, 0x10au));
        assert(z63_menu2_unregister(&state1, h265_h) == FX_OK);
    }
    open_page_keeps_its_widgets(&state1);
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
    assert(!fx_z63_fenestra_feature_allowed(&state1, "black_level"));
    assert(((const FxNativeRow *)(uintptr_t)
                ((const FxNativeDescriptor *)(uintptr_t)
                    fx_z63_menu_page(2u, 0x193u)->descriptor)->rows)[29].word[0] ==
           UINT32_C(0x448));
    /* Monitor row 29 stays stock until a plugin declares NATIVE_MONITOR_ROW. */
    FxNativePage *stock_mon = fx_z63_menu_page(2u, 0x193u);
    assert(((const FxNativeRow *)(uintptr_t)
                ((const FxNativeDescriptor *)(uintptr_t)stock_mon->descriptor)->rows)[29].word[0] ==
           UINT32_C(0x448));
    /* Without a declaring plugin, even blacklevel policy alone does not claim row 29. */
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_BLACKLEVEL, 1) ==
           Z63_GATE_OK);
    fixture_install_blacklevel_policy(&state1);
    assert(((const FxNativeRow *)(uintptr_t)
                ((const FxNativeDescriptor *)(uintptr_t)
                    fx_z63_menu_page(2u, 0x193u)->descriptor)->rows)[29].word[0] ==
           UINT32_C(0x448));
    /* Declare NATIVE_MONITOR_ROW via menu2 so the plugin owns row 29. */
    FxZ63Menu2Row bl_decl = {0};
    bl_decl.size = (uint32_t)sizeof(bl_decl);
    bl_decl.version = FX_Z63_MENU2_VERSION;
    strcpy(bl_decl.id, "blacklvl.stills");
    bl_decl.place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW;
    bl_decl.control = FX_Z63_MENU2_CONTROL_TOGGLE;
    bl_decl.order = 10;
    memcpy(bl_decl.title_zh, u"静态照片黑电平", sizeof(u"静态照片黑电平"));
    memcpy(bl_decl.title_en, u"Black level", sizeof(u"Black level"));
    bl_decl.visible = 1u;
    bl_decl.enabled = 1u;
    uint32_t bl_decl_handle = 0u;
    FxPlatformOwner bl_owner = {0};
    bl_owner.owner = 0x424c0001u;
    assert(z63_menu2_register(&state1, &bl_decl, &bl_owner, 0x424c0001u, &bl_decl_handle) == FX_OK);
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
    assert(bl_desc->count == 2u);
    const FxNativeRow *bl_rows = (const FxNativeRow *)(uintptr_t)bl_desc->rows;
    fx_z63_menu_text(1, (int32_t)bl_rows[0].word[0], &txt, &txt_bytes);
    assert(txt_bytes > 0u);
    const FxNativeEvent *bl_events =
        (const FxNativeEvent *)((const uintptr_t *)(uintptr_t)bl_desc->events)[1];
    bl_option_page->selected = 1u;
    bl_option_page->tail = 0u;
    uint32_t (*pick_on)(void *) = (uint32_t (*)(void *))(uintptr_t)bl_events[0].callback;
    assert(pick_on(0) == 1u);
    FxZ63Menu2Event bl_ev = {0};
    assert(z63_menu2_next_event(&state1, bl_decl_handle, &bl_ev) == FX_OK);
    assert(bl_ev.event == FX_Z63_MENU2_CONTROL_TOGGLE && bl_ev.value == 1u);
    fx_z63_menu_text(1, (int32_t)bl_rows[1].word[0], &txt, &txt_bytes);
    assert(txt_bytes > 0u);
    assert(z63_menu2_unregister(&state1, bl_decl_handle) == FX_OK);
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

    assert(fx_z63_fenestra_feature_allowed(&state1, "nraw_tier") == 1);
    FxServiceRequest asset_req = {.operation = FX_RESOURCE_CALL, .arg = {0u, 0u, Z63_ASSETS_GET, Z63_ASSETS_FONT}};
    FxServiceReply asset_rep = {0};
    assert(fx_z63_assets_resource(FX_RESOURCE_CALL, &asset_req, &asset_rep) == FX_OK);

    /* Debug bridge and PTP were armed by the menu toggle. C2.01 has no module UI:
     * the binding attach must keep the gate-armed bridge instead of clearing it. */
    assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
    assert(state1.debug.write_enabled == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
    FxPlatformOwner dbg_owner = {0};
    uint64_t dbg_cookie = 0u;
    FxServiceRequest dbg_req = {0};
    FxServiceReply dbg_rep = {0};
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    assert(state1.debug.write_enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_ENABLE;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    assert(fx_z63_ptp_ready() == 1);
    /* Regression: BIND_POLL executes the queued FDBG job in the worker task.
     * FS_LIST takes the state lock inside its probe, so holding the lock for
     * the whole poll self-deadlocks the only debug consumer. */
    uint8_t ptp_hello[64];
    assert(fx_ptp_hello(&state1.ptp, ptp_hello) == FX_PTP_OK);
    uint64_t ptp_session = 0u;
    for (uint32_t i = 0u; i < 8u; ++i)
        ptp_session |= (uint64_t)ptp_hello[8u + i] << (8u * i);
    uint8_t ptp_frame[64];
    memset(ptp_frame, 0, sizeof(ptp_frame));
    memcpy(ptp_frame, "FXP2", 4u);
    ptp_frame[4] = FX_PTP_VERSION;
    ptp_frame[6] = 10u; /* FX_Z63_PTP_DEBUG_BRIDGE */
    for (uint32_t i = 0u; i < 8u; ++i)
        ptp_frame[8u + i] = (uint8_t)(ptp_session >> (8u * i));
    fx_ptp_put32(ptp_frame + 16, 1u);
    fx_ptp_put32(ptp_frame + 20, 32u);
    memcpy(ptp_frame + 32, "FDBG", 4u);
    ptp_frame[36] = 2u;
    ptp_frame[38] = (uint8_t)FX_Z63_DEBUG_FS_LIST;
    fx_ptp_put32(ptp_frame + 40, 1u);
    fx_ptp_put32(ptp_frame + 44, 0u);
    fx_ptp_put32(ptp_frame + 52, 0u);
    fx_ptp_put32(ptp_frame + 28, fx_ptp_crc(ptp_frame, sizeof(ptp_frame)));
    assert(fx_ptp_submit(&state1.ptp, ptp_frame, sizeof(ptp_frame)) == FX_PTP_OK);
    dbg_req.bytes = 0u;
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_POLL;
    dbg_req.arg[3] = 0u;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u,
                                 &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    uint8_t ptp_reply[FX_PTP_FRAME];
    uint32_t ptp_reply_bytes = 0u;
    assert(fx_ptp_fetch(&state1.ptp, ptp_session, 1u, 0u, ptp_reply,
                        sizeof(ptp_reply), &ptp_reply_bytes) == FX_PTP_OK);
    assert(ptp_reply_bytes >= 64u && memcmp(ptp_reply, "FXP2", 4u) == 0);
    assert(fx_ptp_get32(ptp_reply + 24) == UINT32_C(0x80000000));
    assert(memcmp(ptp_reply + 32, "FDBR", 4u) == 0);
    assert(fx_ptp_get32(ptp_reply + 44) == 0u);
    /* A lock held by another task fails closed instead of spinning forever. */
    atomic_store_explicit(&state1.debug_lock, 1u, memory_order_release);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u,
                                 &dbg_cookie, &dbg_req, &dbg_rep) == FX_BUSY);
    atomic_store_explicit(&state1.debug_lock, 0u, memory_order_release);
    /* Card write stays tied to the gate feature and logs only on changes. */
    const uint32_t write_logs_before = count_write_enable_logs(&state1);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 0) == Z63_GATE_OK);
    assert(state1.debug.write_enabled == 0u);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 1) == Z63_GATE_OK);
    assert(state1.debug.write_enabled == 1u);
    const uint32_t write_logs_after = count_write_enable_logs(&state1);
    assert(write_logs_after == write_logs_before + 1u);
    assert(fx_z63_debug_write_arm(&state1, 1) == 1);
    assert(count_write_enable_logs(&state1) == write_logs_after);
    /* A PTP session change (including the first USB handshake) drops pending
     * jobs and aborted temp uploads, but keeps the menu's write consent. */
    fx_z63_debug_session_changed(&state1);
    assert(state1.debug.enabled == 1u && state1.debug.write_enabled == 1u);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_STATUS;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    FxZ63DebugBindingStatus bind_status;
    memcpy(&bind_status, dbg_rep.data, sizeof(bind_status));
    assert(bind_status.enable == 1u && bind_status.attached == 1u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 0u && state1.debug.enabled == 0u);
    assert(atomic_load(&state1.ptp.enabled) == 0u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    assert(state1.debug.write_enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 0) == Z63_GATE_OK);
    assert(state1.debug.write_enabled == 0u && state1.debug.enabled == 1u);
    fx_z63_debug_session_changed(&state1);
    assert(state1.debug.write_enabled == 0u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    assert(state1.debug.write_enabled == 0u);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_ENABLE;

    /* Plan A: the on-card WLM owner drives the same backend through
     * camera.debug.control. Every card command must return with both
     * debug_lock and debug_card_lock released: the CALL path holds
     * debug_lock, so a probe that re-takes it self-deadlocks the only
     * debug worker (the real-camera hang on the first FS_LIST). */
    {
        static uint8_t wlm_image[128];
        static FxPlatformOwner wlm_owner_rec;
        wlm_owner_rec.module_image = wlm_image;
        wlm_owner_rec.module_bytes = (uint32_t)sizeof(wlm_image);
        wlm_owner_rec.module_segment_count = 1u;
        wlm_owner_rec.module_entry_abi = FX_ABI;
        uint64_t wlm_cookie = 0u;
        static FxServiceRequest creq;
        static FxServiceReply crep;
        static FxZ63DebugControlCall call;
        /* The legacy owner is still attached: a second owner is refused BUSY. */
        assert(fx_z63_debug_control_resource(&state1, FX_RESOURCE_ATTACH, &wlm_owner_rec, 7u,
                                             &wlm_cookie, &creq, &crep) == FX_BUSY);
        assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u,
                                     &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
        assert(fx_z63_debug_control_resource(&state1, FX_RESOURCE_ATTACH, &wlm_owner_rec, 7u,
                                             &wlm_cookie, &creq, &crep) == FX_OK);
        assert(wlm_cookie == 7u && state1.debug.attached == 1u);
        assert(atomic_load(&state1.debug_lock) == 0u);
        const uint32_t card_commands[] = {
            FX_Z63_DEBUG_CONTROL_FS_LIST, FX_Z63_DEBUG_CONTROL_FS_STAT,
            FX_Z63_DEBUG_CONTROL_FS_READ_CHUNK, FX_Z63_DEBUG_CONTROL_FS_BACKUPS,
            FX_Z63_DEBUG_CONTROL_FS_AUDIT, FX_Z63_DEBUG_CONTROL_DIAG_READ,
        };
        for (size_t i = 0u; i < sizeof(card_commands) / sizeof(card_commands[0]); ++i) {
            memset(&call, 0, sizeof(call));
            call.command = card_commands[i];
            /* Empty relative name: the path validator answers before any card I/O. */
            call.bytes = 0u;
            creq.bytes = (uint32_t)sizeof(call);
            memcpy(creq.data, &call, sizeof(call));
            (void)fx_z63_debug_control_resource(&state1, FX_RESOURCE_CALL, &wlm_owner_rec, 7u,
                                              &wlm_cookie, &creq, &crep);
            assert(atomic_load(&state1.debug_lock) == 0u);
            assert(atomic_load(&state1.debug_card_lock) == 0u);
        }
        /* A card lock held by another task fails closed (BUSY), never spins. */
        atomic_store_explicit(&state1.debug_card_lock, 1u, memory_order_release);
        memset(&call, 0, sizeof(call));
        call.command = FX_Z63_DEBUG_CONTROL_FS_LIST;
        call.bytes = 0u;
        memcpy(creq.data, &call, sizeof(call));
        assert(fx_z63_debug_control_resource(&state1, FX_RESOURCE_CALL, &wlm_owner_rec, 7u,
                                             &wlm_cookie, &creq, &crep) == FX_OK);
        assert(crep.value[0] != FX_Z63_DEBUG_OK);
        atomic_store_explicit(&state1.debug_card_lock, 0u, memory_order_release);
        assert(atomic_load(&state1.debug_lock) == 0u);
        /* RAM-only commands still answer under the lock. */
        memset(&call, 0, sizeof(call));
        call.command = FX_Z63_DEBUG_CONTROL_STATUS;
        memcpy(creq.data, &call, sizeof(call));
        assert(fx_z63_debug_control_resource(&state1, FX_RESOURCE_CALL, &wlm_owner_rec, 7u,
                                             &wlm_cookie, &creq, &crep) == FX_OK);
        assert(crep.value[0] == FX_Z63_DEBUG_OK && crep.bytes == 56u);
        assert(fx_z63_debug_control_resource(&state1, FX_RESOURCE_DETACH, &wlm_owner_rec, 7u,
                                             &wlm_cookie, &creq, &crep) == FX_OK);
        assert(state1.debug.attached == 0u && wlm_cookie == 0u);
        assert(atomic_load(&state1.debug_lock) == 0u);

        /* With no owner attached a queued debug frame must not sit in the queue
         * forever: the settings worker tick drains it (production answers
         * UNSUPPORTED) so the USB side sees a reply instead of a dead endpoint. */
        assert(fx_z63_debug_arm(&state1) == 1);
        assert(atomic_load(&state1.ptp.enabled) == 1u);
        uint8_t orphan_frame[64];
        memset(orphan_frame, 0, sizeof(orphan_frame));
        memcpy(orphan_frame, "FXP2", 4u);
        orphan_frame[4] = FX_PTP_VERSION;
        orphan_frame[6] = 10u;
        uint8_t orphan_hello[64];
        assert(fx_ptp_hello(&state1.ptp, orphan_hello) == FX_PTP_OK);
        uint64_t orphan_session = 0u;
        for (uint32_t i = 0u; i < 8u; ++i)
            orphan_session |= (uint64_t)orphan_hello[8u + i] << (8u * i);
        for (uint32_t i = 0u; i < 8u; ++i)
            orphan_frame[8u + i] = (uint8_t)(orphan_session >> (8u * i));
        fx_ptp_put32(orphan_frame + 16, 1u);
        fx_ptp_put32(orphan_frame + 20, 32u);
        memcpy(orphan_frame + 32, "FDBG", 4u);
        orphan_frame[36] = 2u;
        orphan_frame[38] = (uint8_t)FX_Z63_DEBUG_STATUS;
        fx_ptp_put32(orphan_frame + 28, fx_ptp_crc(orphan_frame, sizeof(orphan_frame)));
        assert(fx_ptp_submit(&state1.ptp, orphan_frame, sizeof(orphan_frame)) == FX_PTP_OK);
        fx_z63_debug_orphan_poll(&state1);
        uint8_t orphan_reply[FX_PTP_FRAME];
        uint32_t orphan_bytes = 0u;
        assert(fx_ptp_fetch(&state1.ptp, orphan_session, 1u, 0u, orphan_reply,
                            sizeof(orphan_reply), &orphan_bytes) == FX_PTP_OK);
        /* The fixture ptp backend answers the frame; what matters is that the
         * queue is drained without an owner instead of staying BUSY forever. */
        assert(orphan_bytes == FX_PTP_HEADER + 32u);
        /* An attached owner keeps its frames: the tick must not steal them. */
        assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u,
                                    &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
        fx_ptp_put32(orphan_frame + 16, 2u);
        fx_ptp_put32(orphan_frame + 28, fx_ptp_crc(orphan_frame, sizeof(orphan_frame)));
        assert(fx_ptp_submit(&state1.ptp, orphan_frame, sizeof(orphan_frame)) == FX_PTP_OK);
        assert(state1.ptp.job == FX_PTP_QUEUED);
        fx_z63_debug_orphan_poll(&state1);
        assert(state1.ptp.job == FX_PTP_QUEUED);
        assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    }
    uint8_t debug_frame[96] = {0};
    uint8_t debug_reply[801] = {0};
    uint32_t debug_reply_bytes = sizeof(debug_reply);
    memcpy(debug_frame, "FDBG", 4u);
    debug_frame[4] = 2u;
    debug_frame[6] = FX_Z63_DEBUG_REMOTE_KEY;
    debug_put32(debug_frame + 8, 77u);
    debug_put32(debug_frame + 12, FX_Z63_DEBUG_KEY_OK);
    assert(fx_z63_debug_port_request(&state1, debug_frame, 32u,
                                     debug_reply, &debug_reply_bytes) == FX_PTP_OK);
    assert(debug_reply_bytes == 32u + 16u);
    assert(memcmp(debug_reply, "FDBR", 4u) == 0);
    assert(debug_reply[4] == 2u && debug_reply[12] == 0u);
    assert(g_debug_key_mask == (UINT32_C(1) << 16));
    atomic_store(&state1.worker_count, 1u);
    state1.workers = g_fake_workers;
    memset(debug_frame, 0, sizeof(debug_frame));
    memcpy(debug_frame, "FDBG", 4u);
    debug_frame[4] = 2u;
    debug_frame[6] = FX_Z63_DEBUG_REMOTE_TOGGLE;
    debug_put32(debug_frame + 8, 78u);
    debug_put32(debug_frame + 12, 0u);
    debug_put32(debug_frame + 24, 0u);
    debug_reply_bytes = sizeof(debug_reply);
    assert(fx_z63_debug_port_request(&state1, debug_frame, 32u,
                                     debug_reply, &debug_reply_bytes) == FX_PTP_OK);
    assert(debug_reply[12] == 0u && g_fake_runtime == 0u);
    memset(debug_frame, 0, sizeof(debug_frame));
    memcpy(debug_frame, "FDBG", 4u);
    debug_frame[4] = 2u;
    debug_frame[6] = FX_Z63_DEBUG_PROBE_WRITE;
    debug_put32(debug_frame + 8, 79u);
    debug_put32(debug_frame + 12, 8u);
    debug_put32(debug_frame + 24, 4u);
    debug_frame[32] = 0x11; debug_frame[33] = 0x22;
    debug_frame[34] = 0x33; debug_frame[35] = 0x44;
    debug_reply_bytes = sizeof(debug_reply);
    assert(fx_z63_debug_port_request(&state1, debug_frame, 36u,
                                     debug_reply, &debug_reply_bytes) == FX_PTP_OK);
    assert(debug_reply[12] == 0u && state1.debug.probe[8] == 0x11u);
    memset(debug_frame, 0, sizeof(debug_frame));
    memcpy(debug_frame, "FDBG", 4u);
    debug_frame[4] = 2u;
    debug_frame[6] = FX_Z63_DEBUG_PROBE_READ;
    debug_put32(debug_frame + 8, 80u);
    debug_put32(debug_frame + 12, 8u);
    debug_put32(debug_frame + 24, 4u);
    debug_reply_bytes = sizeof(debug_reply);
    assert(fx_z63_debug_port_request(&state1, debug_frame, 32u,
                                     debug_reply, &debug_reply_bytes) == FX_PTP_OK);
    assert(debug_reply[12] == 0u && debug_reply[32] == 0x11u &&
           debug_reply[35] == 0x44u);
    memset(g_fake_name, 0, sizeof(g_fake_name));
    memcpy(g_fake_name, "cfgmenu.evil", 12u);
    memset(debug_frame, 0, sizeof(debug_frame));
    memcpy(debug_frame, "FDBG", 4u);
    debug_frame[4] = 2u;
    debug_frame[6] = FX_Z63_DEBUG_REMOTE_TOGGLE;
    debug_put32(debug_frame + 8, 81u);
    debug_put32(debug_frame + 12, 0u);
    debug_put32(debug_frame + 24, 1u);
    debug_reply_bytes = sizeof(debug_reply);
    assert(fx_z63_debug_port_request(&state1, debug_frame, 32u,
                                     debug_reply, &debug_reply_bytes) == FX_PTP_OK);
    assert(debug_reply[12] == FX_Z63_DEBUG_DENIED && g_fake_runtime == 0u);
    memset(g_fake_name, 0, sizeof(g_fake_name));
    memcpy(g_fake_name, "cfgmenu", 7u);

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
    assert(fx_z63_item51_blacklevel_stills(&state1) == 0u);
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
    assert(g_fake_runtime == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 0u);
    assert(fx_z63_ptp_ready() == 0);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_POLL;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_CAPABILITY);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 43u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_CAPABILITY);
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
    fx_z63_menu_text(1, 3285, &txt, &txt_bytes);
    assert(u16_eq(txt, u"扩展功能"));
    fx_z63_menu_text(1, 3286, &txt, &txt_bytes);
    assert(u16_eq(txt, u"扩展功能 总开关: 关闭"));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(u16_eq(txt, u"状态: 已关闭 (默认模式)"));
    assert(fx_z63_menu_page(2u, 0x010au) == &g_video_page);
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);

    /* 3. Reboot with saved OFF state -> stays off, never opens ZH_CN.HIF. */
    init_stock_menu_fixture();
    static FxZ63PortState state2;
    memset(&state2, 0, sizeof(state2));
    g_port = &state2;
    fx_z63_ptp_init(&state2.ptp);
    fx_z63_debug_prepare(&state2);
    fx_z63_ptp_probe(&state2);
    uint32_t opens_before = g_hif_opens;
    assert(fx_z63_fenestra_gate_boot(&state2) == Z63_GATE_OK);
    assert(fx_z63_assets_font_boot(&state2) == Z63_FONT_ERR_NOT_ACTIVE);
    assert(g_hif_opens == opens_before);
    assert(state2.fenestra_master_on == 0u);
    assert(fx_z63_item51_master(&state2.item51) == 0);
    assert(state2.font_active == 0u);
    fx_z63_menu_install(&state2);
    setup_desc = (FxNativeDescriptor *)(uintptr_t)g_setup_page.descriptor;
    assert(setup_desc->count == 51u);

    /* 4. Turn ON then trigger Restore Factory -> resets saved settings & saves master OFF. */
    fen_menu = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7000u);
    assert(row_select_cb(fen_menu, 0u)(0) == 1u);
    assert(state2.fenestra_master_on == 1u);
    assert(state2.font_active == 1u);
    assert(setup_desc->count == 51u);
    atomic_store(&state2.nraw.tier, FX_Z63_NRAW_HIGH);
    state2.prores_grade = 3u;
    state2.record.cfg_lo = 0x1234u;
    assert(row_select_cb(fen_menu, 7u)(0) == 1u);
    assert(state2.fenestra_master_on == 0u);
    assert(fx_z63_item51_master(&state2.item51) == 0);
    assert(state2.font_active == 0u);
    assert(setup_desc->count == 51u);
    assert(atomic_load(&state2.nraw.tier) == (uint32_t)FX_Z63_NRAW_NONE);
    assert(state2.prores_grade == 0u);
    assert(state2.record.cfg_lo == 0u);

    /* 5. Direct Video page open before visiting Setup still installs menu & resolves row texts. */
    init_stock_menu_fixture();
    g_gate_cfg_present = 0;
    static FxZ63PortState state3;
    memset(&state3, 0, sizeof(state3));
    g_port = &state3;
    fx_z63_ptp_init(&state3.ptp);
    fx_z63_debug_prepare(&state3);
    fx_z63_ptp_probe(&state3);
    assert(fx_z63_fenestra_gate_boot(&state3) == Z63_GATE_OK);
    FxNativePage *direct_vid = fx_z63_menu_page(2u, 0x010au);
    assert(direct_vid == &g_video_page);
    fx_z63_menu_text(1, 3290, &txt, &txt_bytes);
    assert(txt_bytes == 0u);
    fx_z63_menu_text(1, 3292, &txt, &txt_bytes);
    assert(txt_bytes == 0u);

    /* 6. Legacy FXGT1 record migrates master and keeps all features enabled. */
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 16u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT1\0\0", 8u);
    uint32_t legacy_crc = fixture_crc32(g_gate_cfg, 12u);
    memcpy(g_gate_cfg + 12u, &legacy_crc, sizeof(legacy_crc));
    static FxZ63PortState legacy;
    memset(&legacy, 0, sizeof(legacy));
    g_port = &legacy;
    fx_z63_ptp_init(&legacy.ptp);
    fx_z63_debug_prepare(&legacy);
    fx_z63_ptp_probe(&legacy);
    assert(fx_z63_fenestra_gate_boot(&legacy) == Z63_GATE_OK);
    assert(legacy.fenestra_master_on == 0u);
    atomic_store(&legacy.app_ready, 1u);
    assert(fx_z63_fenestra_gate_set_master(&legacy, 1) == Z63_GATE_OK);
    assert(g_gate_open_flags == 0x301u);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "h265_quality") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "nraw_tier") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "desqueeze") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "debug_bridge") == 0);
    assert(!fx_z63_fenestra_gate_feature_enabled(&legacy, Z63_FEATURE_NRAW_OPENGATE));
    assert(g_gate_cfg_len == 24u && memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);

    /* 6a. Legacy FXGT3 combinations of debug/write bits never re-open the
     * merged Developer Mode or card write on upgrade; FXGT4 keeps both bits. */
    const uint32_t debug_bit = UINT32_C(1) << 21;
    const uint32_t write_bit = UINT32_C(1) << 30;
    const uint32_t old_masks[] = {
        0u, debug_bit, write_bit, debug_bit | write_bit,
    };
    for (uint32_t c = 0u; c < sizeof(old_masks) / sizeof(old_masks[0]); ++c) {
        g_gate_cfg_present = 1;
        g_gate_cfg_len = 24u;
        memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
        memcpy(g_gate_cfg, "FXGT3\0\0", 8u);
        uint32_t old_master = 1u;
        uint32_t old_mask = old_masks[c];
        uint32_t old_high = 0u;
        memcpy(g_gate_cfg + 8u, &old_master, sizeof(old_master));
        memcpy(g_gate_cfg + 12u, &old_mask, sizeof(old_mask));
        memcpy(g_gate_cfg + 16u, &old_high, sizeof(old_high));
        uint32_t old_crc = fixture_crc32(g_gate_cfg, 20u);
        memcpy(g_gate_cfg + 20u, &old_crc, sizeof(old_crc));
        static FxZ63PortState upgraded;
        memset(&upgraded, 0, sizeof(upgraded));
        g_port = &upgraded;
        fx_z63_ptp_init(&upgraded.ptp);
        fx_z63_debug_prepare(&upgraded);
        fx_z63_ptp_probe(&upgraded);
        assert(fx_z63_fenestra_gate_boot(&upgraded) == Z63_GATE_OK);
        /* Legacy upgrade must not write GATE.CFG during boot; defer until APP_READY. */
        assert(memcmp(g_gate_cfg, "FXGT3\0\0", 8u) == 0);
        assert(upgraded.fenestra_master_on == 1u);
        assert(!fx_z63_fenestra_gate_feature_enabled(&upgraded, Z63_FEATURE_DEBUG_BRIDGE));
        assert(!fx_z63_fenestra_gate_feature_enabled(&upgraded, Z63_FEATURE_CARD_WRITE));
        assert(upgraded.debug.enabled == 0u && upgraded.debug.write_enabled == 0u);
        assert(atomic_load(&upgraded.ptp.enabled) == 0u);
        /* Still deferred before APP_READY. */
        assert(fx_z63_fenestra_gate_persist_pending(&upgraded) == Z63_GATE_OK);
        assert(memcmp(g_gate_cfg, "FXGT3\0\0", 8u) == 0);
        /* Persists FXGT4 once APP_READY is set. */
        atomic_store(&upgraded.app_ready, 1u);
        assert(fx_z63_fenestra_gate_persist_pending(&upgraded) == Z63_GATE_OK);
        assert(memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);
    }
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 24u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT4\0\0", 8u);
    uint32_t dev_master = 1u;
    uint32_t dev_mask = debug_bit | write_bit;
    uint32_t dev_high = 0u;
    memcpy(g_gate_cfg + 8u, &dev_master, sizeof(dev_master));
    memcpy(g_gate_cfg + 12u, &dev_mask, sizeof(dev_mask));
    memcpy(g_gate_cfg + 16u, &dev_high, sizeof(dev_high));
    uint32_t dev_crc = fixture_crc32(g_gate_cfg, 20u);
    memcpy(g_gate_cfg + 20u, &dev_crc, sizeof(dev_crc));
    static FxZ63PortState devmode;
    memset(&devmode, 0, sizeof(devmode));
    g_port = &devmode;
    fx_z63_ptp_init(&devmode.ptp);
    fx_z63_debug_prepare(&devmode);
    fx_z63_ptp_probe(&devmode);
    assert(fx_z63_fenestra_gate_boot(&devmode) == Z63_GATE_OK);
    assert(devmode.fenestra_master_on == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&devmode, Z63_FEATURE_DEBUG_BRIDGE));
    assert(fx_z63_fenestra_gate_feature_enabled(&devmode, Z63_FEATURE_CARD_WRITE));
    assert(devmode.debug.enabled == 1u && devmode.debug.write_enabled == 1u);
    assert(atomic_load(&devmode.ptp.enabled) == 1u);
    assert(count_write_enable_logs(&devmode) == 1u);

    /* 6a-bis. The r5 camera run: GATE.CFG 0x402EC4E0 (zh_font bit 14 on),
     * the plugin attached but the HIF open failing with -4. Whatever the
     * boot path does with the failed arm, the persisted record must still
     * carry bit 14 so the next boot retries the font. */
    g_fixture_font_plugin = 1;
    g_fixture_font_fail = Z63_FONT_ERR_OPEN;
    g_fixture_font_timeout = 0;
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 24u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT4\0\0", 8u);
    uint32_t r5_master = 1u;
    uint32_t r5_mask = UINT32_C(0x402EC4E0);
    uint32_t r5_high = 0u;
    memcpy(g_gate_cfg + 8u, &r5_master, sizeof(r5_master));
    memcpy(g_gate_cfg + 12u, &r5_mask, sizeof(r5_mask));
    memcpy(g_gate_cfg + 16u, &r5_high, sizeof(r5_high));
    uint32_t r5_crc = fixture_crc32(g_gate_cfg, 20u);
    memcpy(g_gate_cfg + 20u, &r5_crc, sizeof(r5_crc));
    static FxZ63PortState r5cam;
    memset(&r5cam, 0, sizeof(r5cam));
    g_port = &r5cam;
    fx_z63_ptp_init(&r5cam.ptp);
    fx_z63_debug_prepare(&r5cam);
    fx_z63_ptp_probe(&r5cam);
    assert(fx_z63_fenestra_gate_boot(&r5cam) == Z63_GATE_OK);
    assert(r5cam.fenestra_master_on == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&r5cam, Z63_FEATURE_ZH_FONT));
    assert(r5cam.fenestra_adapter.font_armed == 0);
    /* DIAG can show that the card delivered bit 14 and the gate kept it. */
    assert(atomic_load(&r5cam.gate_load_rc) == 1u);
    assert(atomic_load(&r5cam.gate_en_mask_seen) == r5_mask);
    assert((uint32_t)r5cam.fenestra_adapter.gate.enabled_mask == r5_mask);
    /* The boot arm failed; its rollback reports "nothing to restore" and
     * overwrites font_last_result, so the gate error is the visible trace. */
    assert(r5cam.fenestra_adapter.last_result == Z63_GATE_ERR_ARM);
    assert((r5cam.fenestra_adapter.gate.failed_arm_mask &
            (UINT64_C(1) << (Z63_FEATURE_ZH_FONT - 1u))) != 0u);
    /* No card write before APP_READY. */
    assert(memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);
    assert(memcmp(g_gate_cfg + 12u, &r5_mask, sizeof(r5_mask)) == 0);
    atomic_store(&r5cam.app_ready, 1u);
    assert(fx_z63_fenestra_gate_persist_pending(&r5cam) == Z63_GATE_OK);
    /* Force a real save: the camera wrote GATE.CFG at 00:44:31 with the bit
     * gone while the host could not reproduce any Port path clearing it. */
    assert(z63_svc_gate_persist(&r5cam) == Z63_GATE_OK);
    /* The persisted record: master, mask, high, CRC. */
    assert(g_gate_cfg_len == 24u && memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);
    assert(memcmp(g_gate_cfg + 12u, &r5_mask, sizeof(r5_mask)) == 0);
    assert(memcmp(g_gate_cfg + 16u, &r5_high, sizeof(r5_high)) == 0);
    uint32_t r5_stored_crc = 0u;
    memcpy(&r5_stored_crc, g_gate_cfg + 20u, sizeof(r5_stored_crc));
    assert(fixture_crc32(g_gate_cfg, 20u) == r5_stored_crc);
    assert(fx_z63_fenestra_gate_feature_enabled(&r5cam, Z63_FEATURE_ZH_FONT));

    /* Even if the RAM bit disappears without a user action, a save must put
     * the delivered bit back so the next boot retries the font. */
    r5cam.fenestra_adapter.gate.enabled_mask &= ~(UINT64_C(1) << (Z63_FEATURE_ZH_FONT - 1u));
    assert(z63_svc_gate_persist(&r5cam) == Z63_GATE_OK);
    assert(g_gate_cfg_len == 24u && memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);
    assert(memcmp(g_gate_cfg + 12u, &r5_mask, sizeof(r5_mask)) == 0);
    r5cam.fenestra_adapter.gate.enabled_mask |= (UINT64_C(1) << (Z63_FEATURE_ZH_FONT - 1u));

    /* An explicit user OFF is the only thing allowed to persist bit 14 = 0. */
    assert(fx_z63_fenestra_gate_set_feature(&r5cam, Z63_FEATURE_ZH_FONT, 0) == Z63_GATE_OK);
    assert(!fx_z63_fenestra_gate_feature_enabled(&r5cam, Z63_FEATURE_ZH_FONT));
    uint32_t r5_mask_off = r5_mask & ~(UINT32_C(1) << (Z63_FEATURE_ZH_FONT - 1u));
    assert(g_gate_cfg_len == 24u);
    assert(memcmp(g_gate_cfg + 12u, &r5_mask_off, sizeof(r5_mask_off)) == 0);
    g_fixture_font_fail = 0;

    /* 6b. Persisted GATE.CFG stays authoritative over an older MODULES.CFG. */
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 16u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT1\0\0", 8u);
    legacy_crc = fixture_crc32(g_gate_cfg, 12u);
    memcpy(g_gate_cfg + 12u, &legacy_crc, sizeof(legacy_crc));
    memcpy(g_modules_cfg, "master=1\ndebug_bridge=1\n", 24u);
    g_modules_cfg_len = 24u;
    g_modules_cfg_present = 1;
    g_modules_cfg_opens = 0u;
    static FxZ63PortState precedence;
    memset(&precedence, 0, sizeof(precedence));
    g_port = &precedence;
    fx_z63_ptp_init(&precedence.ptp);
    fx_z63_debug_prepare(&precedence);
    fx_z63_ptp_probe(&precedence);
    assert(fx_z63_fenestra_gate_boot(&precedence) == Z63_GATE_OK);
    assert(precedence.fenestra_master_on == 0u);
    assert(g_modules_cfg_opens == 0u);
    g_modules_cfg_present = 0;

    /* 7. Persistence save/readback host negative cases and normal round trip. */
    init_stock_menu_fixture();
    reset_gate_faults();
    g_gate_cfg_present = 0;
    static FxZ63PortState state4;
    memset(&state4, 0, sizeof(state4));
    g_port = &state4;
    atomic_store(&state4.app_ready, 1u);
    fx_z63_ptp_init(&state4.ptp);
    fx_z63_debug_prepare(&state4);
    fx_z63_ptp_probe(&state4);
    assert(fx_z63_fenestra_gate_boot(&state4) == Z63_GATE_OK);
    atomic_store(&state4.app_ready, 1u);
    assert(fx_z63_fenestra_gate_set_feature(&state4, Z63_FEATURE_DEBUG_BRIDGE, 1) == Z63_GATE_OK);
    assert(state4.fenestra_adapter.gate.last_result == Z63_GATE_OK);
    assert(state4.fenestra_adapter.last_result == Z63_GATE_OK);
    const FxZ63SaveDiag *save_diag = fx_z63_fenestra_gate_save_diag();
    assert(save_diag->step == 0u && save_diag->rc == 0u &&
           save_diag->bytes == 24u && save_diag->age_ms == 100u);
    assert(g_gate_cfg_len == 24u);
    assert(memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);
    uint32_t saved_master = 0u;
    uint32_t saved_mask_lo = 0u;
    uint32_t saved_mask_hi = 0u;
    uint32_t saved_crc = 0u;
    memcpy(&saved_master, g_gate_cfg + 8u, sizeof(saved_master));
    memcpy(&saved_mask_lo, g_gate_cfg + 12u, sizeof(saved_mask_lo));
    memcpy(&saved_mask_hi, g_gate_cfg + 16u, sizeof(saved_mask_hi));
    memcpy(&saved_crc, g_gate_cfg + 20u, sizeof(saved_crc));
    assert(saved_master == 1u);
    uint64_t saved_mask = (uint64_t)saved_mask_lo |
                          ((uint64_t)saved_mask_hi << 32);
    assert(saved_mask == state4.fenestra_adapter.gate.enabled_mask);
    assert(saved_crc == fixture_crc32(g_gate_cfg, 20u));

    fx_z63_menu_install(&state4);
    fen_menu = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7000u);
    assert(fen_menu != 0);

    /* Short write fails even though RAM already reflects the requested state. */
    g_gate_write_short = 4u;
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_ERR_STORE);
    assert(state4.fenestra_master_on == 1u);
    assert(state4.fenestra_adapter.gate.last_result == Z63_GATE_ERR_STORE);
    assert(save_diag->step == 3u && save_diag->rc == 0u && save_diag->bytes == 20u);
    assert(g_gate_cfg_len == 20u);
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(u16_eq(txt, u"状态: 保存失败 s3 r00000000"));
    assert(row_select_cb(fen_menu, 0u)(0) == 0u);
    assert(state4.fenestra_adapter.gate.last_result == Z63_GATE_ERR_STORE);

    reset_gate_faults();
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
    assert(state4.fenestra_adapter.last_result == Z63_GATE_OK);
    assert(save_diag->step == 0u && save_diag->rc == 0u &&
           save_diag->bytes == 24u && save_diag->age_ms == 100u);

    /* Write call error must fail. */
    g_gate_write_error = 1u;
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_ERR_STORE);
    assert(save_diag->step == 3u && save_diag->rc == 1u && save_diag->bytes == 24u);
    reset_gate_faults();
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
    assert(save_diag->step == 0u && save_diag->bytes == 24u);

    /* Close error after a full write must fail. */
    g_gate_close_error = 1u;
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_ERR_STORE);
    assert(save_diag->step == 4u && save_diag->rc == 1u && save_diag->bytes == 24u);
    assert(g_gate_cfg_len == 24u);
    reset_gate_faults();
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
    assert(save_diag->step == 0u && save_diag->bytes == 24u);

    /* Open failure and aborted guard surface their precise step/code. */
    g_gate_open_error = -7;
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_ERR_STORE);
    assert(save_diag->step == 2u && save_diag->rc == (uint32_t)-7 && save_diag->bytes == 0u);
    reset_gate_faults();
    g_aborted = 1;
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) < 0);
    assert(save_diag->step == 1u && save_diag->rc == 0u && save_diag->bytes == 0u);
    g_aborted = 0;
    reset_gate_faults();
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
    assert(save_diag->step == 0u && save_diag->rc == 0u &&
           save_diag->bytes == 24u && save_diag->age_ms == 100u);

    /* Readback must match magic/version, master, mask and CRC byte for byte. */
    static const uint32_t mismatch_offsets[] = {0u, 4u, 8u, 12u, 16u, 20u, 23u};
    for (uint32_t i = 0u; i < sizeof(mismatch_offsets) / sizeof(mismatch_offsets[0]); ++i) {
        g_gate_read_mutate = (int32_t)mismatch_offsets[i];
        g_gate_read_xor = 1u;
        assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_ERR_STORE);
        assert(save_diag->step == 8u && save_diag->rc == 0u && save_diag->bytes == 24u);
        assert(state4.fenestra_adapter.last_result == Z63_GATE_ERR_STORE);
        reset_gate_faults();
        assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
        assert(save_diag->step == 0u);
    }

    /* Extra trailing data is not an exact 24-byte readback. */
    g_gate_read_extra = 1u;
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_ERR_STORE);
    assert(save_diag->step == 8u && save_diag->rc == 0u && save_diag->bytes == 25u);
    memset(g_fake_name, 0, sizeof(g_fake_name));
    memcpy(g_fake_name, "debug_bridge", 12u);
    g_fake_phase = 3u;
    g_fake_entered = 1u;
    state4.workers = g_fake_workers;
    atomic_store(&state4.worker_count, 1u);
    state4.debug.trigger_sequence = 5u;
    state4.debug.trigger_completed = 4u;
    state4.debug.trigger_result = 0u;
    reset_diag_faults();
    g_diag_cfg_present = 0;
    g_diag_cfg_len = 0u;
    g_diag_new_present = 0;
    g_diag_new_len = 0u;
    g_diag_new_open_flags = 0u;
    g_diag_new_open_attr = 0xFFu;
    g_diag_new_writes = 0u;
    g_diag_remove_calls = 0u;
    g_diag_rename_calls = 0u;
    g_diag_live_write_opens = 0u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_OK);
    assert(g_diag_cfg_present == 1 && g_diag_new_present == 0);
    assert(g_diag_new_open_flags == 0x302u && g_diag_new_open_attr == 0u);
    assert(g_diag_new_writes == 1u && g_diag_rename_calls == 1u);
    assert(g_diag_remove_calls == 1u);
    assert(g_diag_live_write_opens == 0u);
    assert_diag_contains(" debug_loaded=1 debug_phase=3 debug_entered=1 debug_attached=1 debug_enabled=1 fdbg_protocol=2 fdbg_job_sequence=5 fdbg_job_pending=0 fdbg_job_completed=4 fdbg_job_result=0 fdbg_job_ready=1 ");
    memset(g_fake_name, 0, sizeof(g_fake_name));
    memcpy(g_fake_name, "cfgmenu", 7u);
    assert_diag_contains("gate_save=8:00000000:25");
    assert_diag_contains("dehaze=disabled dehaze_preimage=unknown dehaze_provider=none dehaze_error=capability");
    /* LUT.CFG persistence moved to the plugin's card.config service; the
     * legacy Port writer is no longer driven by the video menu. */
    assert_diag_contains(" lut_save=0:00000000:0");
    reset_gate_faults();
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
    assert(save_diag->step == 0u && save_diag->rc == 0u &&
           save_diag->bytes == 24u && save_diag->age_ms == 100u);
    assert_diag_contains("gate_save=0:00000000:24");
    assert(state4.fenestra_adapter.gate.last_result == Z63_GATE_OK);
    assert(state4.fenestra_adapter.last_result == Z63_GATE_OK);
    assert(g_gate_cfg_len == 24u);
    assert(memcmp(g_gate_cfg, "FXGT4\0\0", 8u) == 0);
    memcpy(&saved_crc, g_gate_cfg + 20u, sizeof(saved_crc));
    assert(saved_crc == fixture_crc32(g_gate_cfg, 20u));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(!u16_eq(txt, u"状态: 保存失败"));

    /* APP_READY diagnostic export writes the photo route fields. */
    g_diag_cfg_len = 0u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_OK);
    assert(g_diag_cfg_len > 0u && g_diag_cfg_len < sizeof(g_diag_cfg));
    char diag[6144];
    memcpy(diag, g_diag_cfg, g_diag_cfg_len);
    diag[g_diag_cfg_len] = 0;
    assert(strstr(diag, "photo_preimage=") != 0);
    assert(strstr(diag, " sdr_effective_mode=") != 0);
    /* Record-only M1 colour probe: absent while stock, and the fixed-field
     * dump must still leave room for at least four debug log lines in the
     * 6144-byte DIAG.TXT buffer (the ring is truncated, fixed fields are not). */
    assert(strstr(diag, "gamut_probe=none") != 0);
    assert(strstr(diag, "tick=") != 0 && strstr(diag, "last_act=") != 0);
    assert(strstr(diag, "pkg=") != 0 && strstr(diag, "wt=") != 0);
    assert(g_diag_cfg_len + 384u < 6144u);
    /* 8. GATE.CFG is authoritative; MODULES.CFG is fallback only when GATE.CFG is absent. */
    init_stock_menu_fixture();
    reset_gate_faults();
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT2\0\0", 8u);
    uint32_t gate_master = 1u;
    uint32_t gate_mask = UINT32_C(1) << 4;
    memcpy(g_gate_cfg + 8u, &gate_master, sizeof(gate_master));
    memcpy(g_gate_cfg + 12u, &gate_mask, sizeof(gate_mask));
    uint32_t gate_crc = fixture_crc32(g_gate_cfg, 16u);
    memcpy(g_gate_cfg + 16u, &gate_crc, sizeof(gate_crc));
    g_gate_cfg_len = 20u;
    g_gate_cfg_present = 1;
    const char modules_off[] = "master=0\ngyro_gcsv=0\n";
    memcpy(g_modules_cfg, modules_off, sizeof(modules_off) - 1u);
    g_modules_cfg_len = (uint32_t)(sizeof(modules_off) - 1u);
    g_modules_cfg_present = 1;

    static FxZ63PortState state5;
    memset(&state5, 0, sizeof(state5));
    g_port = &state5;
    fx_z63_ptp_init(&state5.ptp);
    fx_z63_debug_prepare(&state5);
    fx_z63_ptp_probe(&state5);
    assert(fx_z63_fenestra_gate_boot(&state5) == Z63_GATE_OK);
    assert(state5.fenestra_master_on == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&state5, Z63_FEATURE_GYRO_GCSV) == 1);

    g_gate_cfg_present = 0;
    g_gate_cfg_len = 0u;
    const char modules_on[] = "master=1\ngyro_gcsv=1\n";
    memcpy(g_modules_cfg, modules_on, sizeof(modules_on) - 1u);
    g_modules_cfg_len = (uint32_t)(sizeof(modules_on) - 1u);
    g_modules_cfg_present = 1;
    static FxZ63PortState state6;
    memset(&state6, 0, sizeof(state6));
    g_port = &state6;
    fx_z63_ptp_init(&state6.ptp);
    fx_z63_debug_prepare(&state6);
    fx_z63_ptp_probe(&state6);
    assert(fx_z63_fenestra_gate_boot(&state6) == Z63_GATE_OK);
    assert(state6.fenestra_master_on == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&state6, Z63_FEATURE_GYRO_GCSV) == 1);

    /* 8b. A boot package that records its selection brings the gate up without
     * opening GATE.CFG; the file is compared afterwards and wins. */
    g_modules_cfg_present = 0;
    const uint64_t gyro = UINT64_C(1) << 4, other = UINT64_C(1) << 17;
    static const struct { uint32_t pkg_master, file_master; int present, toggle; } runs[] = {
        {1u, 1u, 1, 0}, {1u, 1u, 1, 1}, {1u, 0u, 1, 0}, {0u, 1u, 1, 0}, {1u, 1u, 0, 0},
    };
    for (uint32_t c = 0u; c < sizeof(runs) / sizeof(runs[0]); ++c) {
        const uint64_t pkg_mask = c ? (gyro | other) : gyro;
        const uint64_t file_mask = gyro;
        init_stock_menu_fixture();
        reset_gate_faults();
        put_gate_record(runs[c].file_master, file_mask);
        g_gate_cfg_present = runs[c].present;
        FxZ63BootPkgMeta pkg_meta = {0};
        pkg_meta.valid = 1u;
        pkg_meta.flags = FX_BPKG_FLAG_SELECTION |
                           (runs[c].pkg_master ? 0u : (uint32_t)FX_BPKG_FLAG_MASTER_OFF);
        pkg_meta.selection_mask = pkg_mask;
        fx_z63_boot_pkg_note_meta(&pkg_meta);
        static FxZ63PortState fast;
        memset(&fast, 0, sizeof(fast));
        g_port = &fast;
        fx_z63_ptp_init(&fast.ptp);
        fx_z63_debug_prepare(&fast);
        fx_z63_ptp_probe(&fast);
        g_gate_opens = 0u;
        assert(fx_z63_fenestra_gate_boot(&fast) == Z63_GATE_OK);
        assert(g_gate_opens == 0u);
        assert(fast.fenestra_master_on == runs[c].pkg_master);
        assert(fast.fenestra_adapter.gate.enabled_mask == pkg_mask);
        fx_z63_fenestra_gate_verify(&fast);
        assert(g_gate_opens == 0u); /* not before APP_READY */
        atomic_store(&fast.app_ready, 1u);
        fx_z63_fenestra_gate_verify(&fast);
        assert(g_gate_opens == (runs[c].pkg_master ? 0u : 1u)); /* nor before the menu */
        uint64_t want = file_mask;
        if (runs[c].toggle) {
            assert(fx_z63_fenestra_gate_set_feature(&fast, Z63_FEATURE_DESQUEEZE, 1) == Z63_GATE_OK);
            assert(gate_record_mask() == file_mask); /* the unread file is not overwritten */
            for (uint32_t i = 0u; i < fast.fenestra_adapter.gate.count; ++i)
                if (fast.fenestra_adapter.gate.entries[i].desc.id_code == Z63_FEATURE_DESQUEEZE)
                    want |= UINT64_C(1) << i;
        }
        if (!runs[c].present) want = pkg_mask;
        atomic_store(&fast.menu_retry_ticks, 256u);
        fx_z63_fenestra_gate_verify(&fast);
        assert(g_gate_opens == 1u);
        assert(fast.fenestra_adapter.gate.enabled_mask == want);
        assert(fast.fenestra_master_on == (runs[c].present ? runs[c].file_master : runs[c].pkg_master));
        assert((atomic_load(&fast.boot_files_pending) & 8u) != 0u);
        fx_z63_fenestra_gate_verify(&fast);
        assert(g_gate_opens == 1u); /* once */
        assert(fx_z63_fenestra_gate_persist_pending(&fast) == Z63_GATE_OK);
        if (runs[c].present) assert(g_gate_opens == (runs[c].toggle ? 2u : 1u)); /* unchanged: no rewrite */
        assert(gate_record_mask() == want);
    }
    fx_z63_boot_pkg_note_meta(&(FxZ63BootPkgMeta){0});

    /* 9. DIAG exposes module lifecycle, recording events, samples and file I/O results. */
    g_port = &state4;
    reset_gate_faults();
    atomic_store(&state4.worker_count, 1u);
    state4.workers = g_fake_workers;
    g_fake_workers[0] = g_fake_worker;
    memset(g_fake_name, 0, sizeof(g_fake_name));
    memcpy(g_fake_name, "gyro_gcsv.wlm", 14u);
    g_fake_phase = 3u;
    g_fake_entered = 1u;
    g_fake_runtime = 1u;
    atomic_store(&state4.gyro.video_start_events, 2u);
    atomic_store(&state4.gyro.video_end_events, 1u);
    atomic_store(&state4.gyro.samples, 123u);
    atomic_store(&state4.gyro.ring.dropped, 7u);
    atomic_store(&state4.gyro.clips_done, 1u);
    atomic_store(&state4.gyro.rows, 100u);
    atomic_store(&state4.gyro.recording, 0u);
    atomic_store(&state4.gyro.open_rc, 0u);
    atomic_store(&state4.gyro.write_rc, 0u);
    atomic_store(&state4.gyro.close_rc, 0u);
    atomic_store(&state4.gyro.last_result, 0u);
    atomic_store(&state4.gyro.path_captured, 1u);
    assert(fx_z63_fenestra_gate_set_feature(&state4, Z63_FEATURE_GYRO_GCSV, 1) == Z63_GATE_OK);
    assert_diag_contains("gyro_gate_enabled=1");
    assert_diag_contains("gyro_app_ready=0");
    assert_diag_contains("gyro_route_installed=0");
    assert_diag_contains("gyro_hook_armed=0");
    assert_diag_contains("gyro_module_loaded=1");
    assert_diag_contains("gyro_module_phase=3");
    assert_diag_contains("gyro_module_entered=1");
    assert_diag_contains("gyro_video_start_events=2");
    assert_diag_contains("gyro_video_end_events=1");
    assert_diag_contains("gyro_samples=123");
    assert_diag_contains("gyro_dropped=7");
    assert_diag_contains("gyro_clips_done=1");
    assert_diag_contains("gyro_rows=100");
    assert_diag_contains("gyro_recording=0");
    assert_diag_contains("gyro_open_rc=0");
    assert_diag_contains("gyro_write_rc=0");
    assert_diag_contains("gyro_close_rc=0");
    assert_diag_contains("gyro_commit_rc=0");
    assert_diag_contains("gyro_last_error=0");
    assert_diag_contains("gyro_path_captured=1");
    assert(fx_z63_fenestra_gate_set_feature(&state4, Z63_FEATURE_GYRO_GCSV, 0) == Z63_GATE_OK);

    /* 10. After APP_READY, a denied route patch must roll runtime state back
     * to unarmed/OFF while preserving the user's persisted enabled_mask bit. */
    atomic_store(&state4.gyro.app_ready, 1u);
    assert(fx_z63_fenestra_gate_set_feature(&state4, Z63_FEATURE_GYRO_GCSV, 1) == Z63_GATE_ERR_ARM);
    assert(fx_z63_fenestra_gate_feature_enabled(&state4, Z63_FEATURE_GYRO_GCSV) == 1);
    assert(fx_z63_fenestra_feature_allowed(&state4, "gyro_gcsv") == 0);
    assert(atomic_load(&state4.gyro.enabled) == 0u);
    assert(atomic_load(&state4.gyro.route_installed) == 0u);
    assert_diag_contains("gyro_gate_enabled=1");
    assert(fx_z63_fenestra_gate_set_feature(&state4, Z63_FEATURE_GYRO_GCSV, 0) == Z63_GATE_OK);
    assert_diag_contains("gyro_gate_enabled=0");
    assert_diag_contains("gyro_app_ready=1");
    assert_diag_contains("gyro_route_installed=0");
    assert_diag_contains("gyro_hook_armed=0");
    /* DIAG.TXT is replaced via DIAG.TXT.NEW: all 16 log slots fit, and every
     * write-path failure preserves the previous file and cleans the temp. */
    for (uint32_t i = 0u; i < FX_Z63_DEBUG_LOG_SLOTS; ++i) {
        char line[48];
        snprintf(line, sizeof(line),
                 "diag-capacity-line-%03u-XXXXXXXXXXXXXXXXXXXXXXXX", (unsigned)i);
        fx_z63_debug_log(&state4.debug, 1u, 700u + i, line);
    }
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_OK);
    assert(g_diag_cfg_len > 1024u && g_diag_cfg_present == 1 && g_diag_new_present == 0);
    assert(strstr((const char *)g_diag_cfg,
                  "diag-capacity-line-015-XXXXXXXXXXXXXXXXXXXXXXXX") != 0);
    assert(g_diag_new_open_flags == 0x302u && g_diag_new_open_attr == 0u);
    assert(g_diag_live_write_opens == 0u);

    uint8_t saved_diag[6144];
    uint32_t saved_diag_len = g_diag_cfg_len;
    memcpy(saved_diag, g_diag_cfg, saved_diag_len);
    uint32_t removes_before = g_diag_remove_calls;

    g_diag_new_open_error = -5;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_NOT_READY);
    assert(g_diag_cfg_present == 1 && g_diag_cfg_len == saved_diag_len &&
           memcmp(g_diag_cfg, saved_diag, saved_diag_len) == 0 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 1u);
    removes_before = g_diag_remove_calls;
    reset_diag_faults();

    g_diag_write_error = 7u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_NOT_READY);
    assert(g_diag_cfg_present == 1 && g_diag_cfg_len == saved_diag_len &&
           memcmp(g_diag_cfg, saved_diag, saved_diag_len) == 0 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 2u);
    removes_before = g_diag_remove_calls;
    reset_diag_faults();

    g_diag_write_short = 1u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_NOT_READY);
    assert(g_diag_cfg_present == 1 && g_diag_cfg_len == saved_diag_len &&
           memcmp(g_diag_cfg, saved_diag, saved_diag_len) == 0 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 2u);
    removes_before = g_diag_remove_calls;
    reset_diag_faults();

    g_diag_close_error = 1u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_NOT_READY);
    assert(g_diag_cfg_present == 1 && g_diag_cfg_len == saved_diag_len &&
           memcmp(g_diag_cfg, saved_diag, saved_diag_len) == 0 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 2u);
    removes_before = g_diag_remove_calls;
    reset_diag_faults();

    g_diag_new_read_extra = 1u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_NOT_READY);
    assert(g_diag_cfg_present == 1 && g_diag_cfg_len == saved_diag_len &&
           memcmp(g_diag_cfg, saved_diag, saved_diag_len) == 0 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 2u);
    removes_before = g_diag_remove_calls;
    reset_diag_faults();

    g_diag_remove_error = 3u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_NOT_READY);
    assert(g_diag_cfg_present == 1 && g_diag_cfg_len == saved_diag_len &&
           memcmp(g_diag_cfg, saved_diag, saved_diag_len) == 0 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 3u);
    removes_before = g_diag_remove_calls;
    reset_diag_faults();

    /* One transient rename failure is retried with the verified temp. */
    uint32_t renames_before = g_diag_rename_calls;
    g_diag_rename_failures = 1u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_OK);
    assert(g_diag_rename_calls == renames_before + 2u);
    assert(g_diag_cfg_present == 1 && g_diag_new_present == 0);
    assert(g_diag_remove_calls == removes_before + 2u);
    assert(g_diag_live_write_opens == 0u);

    /* Before the gate boots, attach keeps only an explicitly enabled bridge
     * and never enables one on its own. */
    static FxZ63PortState ungated;
    memset(&ungated, 0, sizeof(ungated));
    g_port = &ungated;
    fx_z63_ptp_init(&ungated.ptp);
    fx_z63_debug_prepare(&ungated);
    fx_z63_ptp_probe(&ungated);
    FxPlatformOwner ungated_owner = {0};
    uint64_t ungated_cookie = 0u;
    FxServiceRequest ungated_req = {0};
    FxServiceReply ungated_rep = {0};
    assert(fx_z63_debug_resource(&ungated, FX_RESOURCE_ATTACH, &ungated_owner, 11u,
                                 &ungated_cookie, &ungated_req, &ungated_rep) == FX_OK);
    assert(ungated.debug.attached == 1u && ungated.debug.enabled == 0u);
    assert(atomic_load(&ungated.ptp.enabled) == 0u);
    assert(fx_z63_debug_resource(&ungated, FX_RESOURCE_DETACH, &ungated_owner, 11u,
                                 &ungated_cookie, &ungated_req, &ungated_rep) == FX_OK);
    ungated.debug.enabled = 1u;
    assert(fx_z63_debug_resource(&ungated, FX_RESOURCE_ATTACH, &ungated_owner, 12u,
                                 &ungated_cookie, &ungated_req, &ungated_rep) == FX_OK);
    assert(ungated.debug.attached == 1u && ungated.debug.enabled == 1u);
    assert(atomic_load(&ungated.ptp.enabled) == 0u);

    /* ---- z63.menu v2: plugin self-declared rows (no Port catalog change) ---- */
    {
        /* The menu lives on state1; the earlier ungated block moved the port. */
        g_port = &state1;
        /* The fixture left Setup on the stock descriptor; put the installed menu back. */
        g_setup_page.descriptor = atomic_load(&state1.menu);
        setup_desc = (FxNativeDescriptor *)(uintptr_t)g_setup_page.descriptor;
        assert(setup_desc->count == 51u);
        /* Plugin rows live behind the master switch like every other feature. */
        if (!atomic_load(&state1.fenestra_master_on))
            assert(fx_z63_fenestra_gate_set_master(&state1, 1) == Z63_GATE_OK);
        /* z63.menu is gated behind cfgmenu, exactly like v1. */
        if (!fx_z63_fenestra_feature_allowed(&state1, "cfgmenu"))
            assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CFGMENU, 1) == Z63_GATE_OK);
        const FxPlatform *platform = fx_z63_sdk_platform();
        const FxNamedBinding *menu_binding = find_binding(platform, FX_Z63_MENU_BINDING);
        const FxNamedBinding *gate_binding = find_binding(platform, FX_Z63_GATE_BINDING);
        FxPlatformOwner plugin = {0};
        plugin.owner = 77u;
        atomic_store(&plugin.phase, FX_OWNER_RUNNING);
        uint64_t cookie = 0u;
        FxServiceRequest req;
        FxServiceReply rep;
        assert(menu_binding && gate_binding);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     menu_binding, &plugin, 5u, &cookie, 0, 0) == FX_OK);

        /* PLACE_INFO answers the Port's fixed list; nothing else is accepted. */
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_PLACE_INFO;
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        assert((uint32_t)rep.value[0] == 0x3fffeu); /* places 1..17 */

        /* Build a toggle row by value: UTF-16LE, NUL terminated, zero padded. */
        FxZ63Menu2Row row;
        memset(&row, 0, sizeof(row));
        row.size = (uint32_t)sizeof(row);
        row.version = FX_Z63_MENU2_VERSION;
        strcpy(row.id, "demo.toggle");
        /* The host fixture HIF carries one glyph only, so a row that must be
         * accepted uses ASCII; the missing-glyph case is checked below. */
        memcpy(row.title_zh, u"Demo switch", sizeof(u"Demo switch"));
        memcpy(row.title_en, u"Demo switch", sizeof(u"Demo switch"));
        memcpy(row.help_en, u"Fixture row, no camera action", sizeof(u"Fixture row, no camera action"));
        row.place = FX_Z63_MENU_PLACE_CAT_SYSTEM;
        row.control = FX_Z63_MENU2_CONTROL_TOGGLE;
        row.visible = 1u;
        row.enabled = 1u;

        /* Wrong size / version / place are refused and register nothing. */
        {
            FxZ63Menu2Row bad = row;
            bad.size -= 4u;
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
            req.bytes = sizeof(bad);
            memcpy(req.data, &bad, sizeof(bad));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
            bad = row;
            bad.version = 99u;
            memcpy(req.data, &bad, sizeof(bad));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
            bad = row;
            bad.place = 0x7000u; /* a raw page id is not a place */
            memcpy(req.data, &bad, sizeof(bad));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
            bad = row;
            strcpy(bad.id, "debug_bridge"); /* may not shadow a Port feature */
            memcpy(req.data, &bad, sizeof(bad));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_STATE);
            /* A glyph the live font cannot render is refused, not shown as a box. */
            bad = row;
            memcpy(bad.title_zh, u"\u6f14\u793a\u5f00\u5173", sizeof(u"\u6f14\u793a\u5f00\u5173"));
            memcpy(req.data, &bad, sizeof(bad));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
            /* Over-long text is refused, not truncated. */
            bad = row;
            memcpy(bad.title_en, u"This title is far too long for a row", 76u);
            memcpy(req.data, &bad, sizeof(bad));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
            assert(state1.menu2.slots[0].in_use == 0u);
        }

        /* Register through the wire; the reply carries the row token. */
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
        req.bytes = (uint32_t)sizeof(row);
        memcpy(req.data, &row, sizeof(row));
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        uint32_t toggle_handle = (uint32_t)rep.value[0];
        assert(toggle_handle == 1u);

        /* Duplicate id is a state error, not a second row. */
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_STATE);

        /* The row appears under its declared category; no Port feature rows exist. */
        FxNativeMenu *sys_menu2 = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7017u);
        assert(sys_menu2 && sys_menu2->descriptor.count == 1u); /* only the plugin row */
        assert(category_row(sys_menu2, u"Demo switch: \u5173\u95ed") == 0u);
        fx_z63_menu_text(1, 3670u, &txt, &txt_bytes);
        assert(u16_eq(txt, u"Demo switch: \u5173\u95ed"));

        /* Pressing it queues one event the plugin reads back over the wire. */
        sys_menu2->page.selected = 0u;
        sys_menu2->page.tail = 0u;
        assert(row_select_cb(sys_menu2, 0u)(0) == 1u);
        assert(category_row(sys_menu2, u"Demo switch: \u5f00\u542f") == 0u);
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT;
        req.bytes = 8u;
        memcpy(req.data, &toggle_handle, 4u);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        assert(rep.bytes == sizeof(FxZ63Menu2Event));
        {
            FxZ63Menu2Event event;
            memcpy(&event, rep.data, sizeof(event));
            assert(event.handle == toggle_handle && event.event == FX_Z63_MENU2_CONTROL_TOGGLE &&
                   event.value == 1u);
        }
        /* Queue drains to FX_EMPTY. */
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_EMPTY);

        /* A native Setup row (place 6) shows in the camera Setup menu. */
        FxZ63Menu2Row status = row;
        strcpy(status.id, "demo.status");
        memset(status.title_zh, 0, sizeof(status.title_zh));
        memcpy(status.title_zh, u"Demo status", sizeof(u"Demo status"));
        memset(status.title_en, 0, sizeof(status.title_en));
        memcpy(status.title_en, u"Demo status", sizeof(u"Demo status"));
        status.place = FX_Z63_MENU_PLACE_NATIVE_SETUP;
        status.control = FX_Z63_MENU2_CONTROL_STATUS;
        /* A status row carries exactly one text, refreshed via UPDATE. */
        status.option_count = 1u;
        memcpy(status.options[0], u"idle", sizeof(u"idle"));
        /* Without that text the row is refused. */
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
        req.bytes = (uint32_t)sizeof(status);
        {
            FxZ63Menu2Row bare = status;
            bare.option_count = 0u;
            memset(req.data, 0, sizeof(req.data));
            memcpy(req.data, &bare, sizeof(bare));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
        }
        memcpy(req.data, &status, sizeof(status));
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        uint32_t status_handle = (uint32_t)rep.value[0];
        assert(status_handle == 2u);
        assert(z63_menu2_text(1, 3676, &txt, &txt_bytes) &&
               category_row_text_is(txt, u"Demo status: idle"));
        /* 1 Fenestra + 50 stock + 1 plugin row (no hardcoded Port catalog rows) */
        assert(setup_desc->count == 52u);
        assert(sys_menu2->descriptor.count == 1u); /* Setup row is not in the category */

        /* z63.gate resolves the string id to the v2 code and reads the row. */
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_GATE_LOOKUP;
        req.bytes = 32u;
        strcpy((char *)req.data, "demo.toggle");
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     gate_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        assert((uint32_t)rep.value[0] == Z63_FEATURE_CATALOG_COUNT + 1u);
        {
            FxZ63GateRequest gate_request = {(uint32_t)rep.value[0], 0u};
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_GATE_GET;
            req.bytes = sizeof(gate_request);
            memcpy(req.data, &gate_request, sizeof(gate_request));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         gate_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            assert((uint32_t)rep.value[0] == 1u);
            /* Catalog ids still resolve to their catalog code. */
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_GATE_LOOKUP;
            req.bytes = 32u;
            strcpy((char *)req.data, "debug_bridge");
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         gate_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            assert((uint32_t)rep.value[0] == Z63_FEATURE_DEBUG_BRIDGE);
            /* A hidden feature has no code, so an old module shows no row. */
            memset(req.data, 0, sizeof(req.data));
            strcpy((char *)req.data, "paired_hdr");
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         gate_binding, &plugin, 5u, &cookie, &req, &rep) == FX_CAPABILITY);
        }

        /* Master off hides plugin rows; master on brings them back. */
        assert(fx_z63_fenestra_gate_set_master(&state1, 0) == Z63_GATE_OK);
        assert(fx_z63_menu_page(2u, 0x7017u) == 0);
        /* Only the plugin row leaves; no Port catalog rows remain. */
        assert(setup_desc->count == 51u);
        assert(fx_z63_fenestra_gate_set_master(&state1, 1) == Z63_GATE_OK);
        sys_menu2 = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7017u);
        assert(sys_menu2 && sys_menu2->descriptor.count == 1u);
        assert(setup_desc->count == 52u);

        /* Unregister: the row disappears and its text IDs answer empty. */
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UNREGISTER;
        req.bytes = 8u;
        memcpy(req.data, &toggle_handle, 4u);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        assert(fx_z63_menu_page(2u, 0x7017u) == 0);
        assert(category_row(sys_menu2, u"Demo switch") == 0xffffffffu);
        fx_z63_menu_text(1, 3670u, &txt, &txt_bytes);
        assert(txt_bytes == 0u && txt[0] == 0u);
        /* Stale handle. */
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_STALE);

        /* Slot reuse never leaks the old text: a new row in slot 0 is its own. */
        FxZ63Menu2Row fresh = row;
        strcpy(fresh.id, "demo.fresh");
        memset(fresh.title_zh, 0, sizeof(fresh.title_zh));
        memcpy(fresh.title_zh, u"Fresh row", sizeof(u"Fresh row"));
        memset(fresh.title_en, 0, sizeof(fresh.title_en));
        memcpy(fresh.title_en, u"Fresh row", sizeof(u"Fresh row"));
        memset(&req, 0, sizeof(req));
        req.operation = FX_RESOURCE_CALL;
        req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
        req.bytes = (uint32_t)sizeof(fresh);
        memcpy(req.data, &fresh, sizeof(fresh));
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                     menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
        assert((uint32_t)rep.value[0] == toggle_handle);
        sys_menu2 = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7017u);
        assert(sys_menu2 && category_row(sys_menu2, u"Fresh row: \u5173\u95ed") == 0u);
        assert(category_row(sys_menu2, u"Demo switch") == 0xffffffffu);

        /* The EL0 side of the ABI: the SDK inline helpers must encode the
         * sub-operation the Port decodes. A v1 op number would be refused
         * on the 488-byte row. One plugin registers two rows through them. */
        {
            FxServiceExchange exchange;
            FxServiceModule api;
            memset(&exchange, 0, sizeof(exchange));
            memset(&api, 0, sizeof(api));
            api.service_abi = FX_SERVICE_ABI;
            api.exchange = &exchange;
            FxSdkClient client = {0u, 0u};
            FxServiceReply reply;
            g_sdk_platform = platform; g_sdk_owner = &plugin; g_sdk_cookie = &cookie;
            g_sdk_exchange = &exchange; g_sdk_client = &client; g_sdk_api = &api; g_sdk_reply = &reply;
            FxZ63Menu2Row sdk_row[2];
            uint32_t sdk_handle[2] = {0u, 0u};
            uint32_t page_row[2] = {0xffffffffu, 0xffffffffu};
            /* One round trip as the scheduler performs it: dispatch the
             * pending request to the Port, stamp the reply with the request
             * sequence and the Port's own result, then let the client take it. */
            for (uint32_t i = 0u; i < 2u; ++i) {
                sdk_row[i] = row;
                strcpy(sdk_row[i].id, i ? "demo.sdk.two" : "demo.sdk.one");
                memset(sdk_row[i].title_zh, 0, sizeof(sdk_row[i].title_zh));
                memcpy(sdk_row[i].title_zh, i ? u"Sdk row two" : u"Sdk row one", sizeof(u"Sdk row two"));
                memset(sdk_row[i].title_en, 0, sizeof(sdk_row[i].title_en));
                memcpy(sdk_row[i].title_en, i ? u"Sdk row two" : u"Sdk row one", sizeof(u"Sdk row two"));
                assert(fx_sdk_z63_menu2_register(&client, &api, cookie, &sdk_row[i]) == FX_OK);
                assert(exchange.request.arg[2] == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER);
                assert(exchange.request.arg[0] == FX_BIND_CALL && exchange.request.arg[1] == cookie);
                assert(exchange.request.bytes == (uint32_t)sizeof(FxZ63Menu2Row));
                assert(sdk_round_trip(menu_binding) == FX_OK);
                assert(fx_sdk_z63_menu2_take_register(&reply, &sdk_handle[i]) == FX_OK);
                assert(client.pending == 0u);
            }
            /* Two distinct handles for one plugin; both rows are on the page. */
            assert(sdk_handle[0] && sdk_handle[1] && sdk_handle[0] != sdk_handle[1]);
            sys_menu2 = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7017u);
            page_row[0] = category_row(sys_menu2, u"Sdk row one");
            page_row[1] = category_row(sys_menu2, u"Sdk row two");
            assert(page_row[0] != 0xffffffffu && page_row[1] != 0xffffffffu && page_row[0] != page_row[1]);
            assert(sys_menu2->descriptor.count == 3u);
            /* Both rows resolve through gate LOOKUP to distinct codes. */
            uint32_t code[2] = {0u, 0u};
            for (uint32_t i = 0u; i < 2u; ++i) {
                assert(fx_sdk_z63_gate_lookup(&client, &api, cookie, sdk_row[i].id) == FX_OK);
                assert(exchange.request.arg[2] == FX_Z63_GATE_LOOKUP);
                assert(sdk_round_trip(gate_binding) == FX_OK);
                assert(fx_sdk_z63_gate_take_lookup(&reply, &code[i]) == FX_OK);
            }
            assert(code[0] != code[1]);
            /* Press the second row through the menu; that handle gets exactly
             * one event and the first handle none. */
            sys_menu2->page.selected = 0u;
            sys_menu2->page.tail = page_row[1];
            assert(row_select_cb(sys_menu2, page_row[1])(0) == 1u);
            FxZ63Menu2Event event;
            assert(fx_sdk_z63_menu2_event(&client, &api, cookie, sdk_handle[1]) == FX_OK);
            assert(sdk_round_trip(menu_binding) == FX_OK);
            assert(fx_sdk_z63_menu2_take_event(&reply, &event) == FX_OK);
            assert(event.handle == sdk_handle[1] && event.value == 1u);
            assert(fx_sdk_z63_menu2_event(&client, &api, cookie, sdk_handle[0]) == FX_OK);
            /* An empty queue answers FX_EMPTY, like v1 DISPATCH. */
            assert(sdk_round_trip(menu_binding) == FX_EMPTY);
            assert(fx_sdk_z63_menu2_take_event(&reply, &event) == FX_EMPTY);
            /* Unregister both through the same path; the rows are gone. */
            for (uint32_t i = 0u; i < 2u; ++i) {
                assert(fx_sdk_z63_menu2_unregister(&client, &api, cookie, sdk_handle[i]) == FX_OK);
                assert(sdk_round_trip(menu_binding) == FX_OK);
                assert(reply.result == FX_OK);
            }
            sys_menu2 = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7017u);
            assert(category_row(sys_menu2, u"Sdk row one") == 0xffffffffu);
            assert(category_row(sys_menu2, u"Sdk row two") == 0xffffffffu);
        }

        /* A SUBPAGE row opens a Port-owned page with the plugin's own rows;
         * when the plugin is gone the page refuses to open. */
        {
            FxZ63Menu2Row entry = row;
            strcpy(entry.id, "demo.page");
            memset(entry.title_zh, 0, sizeof(entry.title_zh));
            memcpy(entry.title_zh, u"Demo page", sizeof(u"Demo page"));
            memset(entry.title_en, 0, sizeof(entry.title_en));
            memcpy(entry.title_en, u"Demo page", sizeof(u"Demo page"));
            entry.control = FX_Z63_MENU2_CONTROL_SUBPAGE;
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
            req.bytes = (uint32_t)sizeof(entry);
            memcpy(req.data, &entry, sizeof(entry));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            FxZ63Menu2Row inner = row;
            strcpy(inner.id, "demo.inner");
            memset(inner.title_zh, 0, sizeof(inner.title_zh));
            memcpy(inner.title_zh, u"Inner row", sizeof(u"Inner row"));
            memset(inner.title_en, 0, sizeof(inner.title_en));
            memcpy(inner.title_en, u"Inner row", sizeof(u"Inner row"));
            inner.place = FX_Z63_MENU_PLACE_OWN_PAGE;
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
            req.bytes = (uint32_t)sizeof(inner);
            memcpy(req.data, &inner, sizeof(inner));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            uint32_t inner_handle = (uint32_t)rep.value[0];
            /* The own page is not reachable until a SUBPAGE row is pressed. */
            assert(fx_z63_menu_page(2u, 0x701du) == 0);
            sys_menu2 = (FxNativeMenu *)fx_z63_menu_page(2u, 0x7017u);
            uint32_t page_row = category_row(sys_menu2, u"Demo page");
            assert(page_row == 1u);
            sys_menu2->page.selected = 0u;
            sys_menu2->page.tail = page_row;
            assert(row_select_cb(sys_menu2, page_row)(0) == 1u);
            assert(state1.menu2.own_page_owner == plugin.owner);
            FxNativeMenu *own = (FxNativeMenu *)fx_z63_menu_page(2u, 0x701du);
            assert(own && own->descriptor.count == 1u);
            assert(category_row(own, u"Inner row") == 0u);
            own->page.selected = 0u;
            own->page.tail = 0u;
            assert(row_select_cb(own, 0u)(0) == 1u);
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT;
            req.bytes = 8u;
            memcpy(req.data, &inner_handle, 4u);
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            assert(rep.bytes == sizeof(FxZ63Menu2Event));
            /* The plugin vanishes while its page is open: the page closes. */
            assert(fx_z63_fenestra_gate_set_master(&state1, 0) == Z63_GATE_OK);
            assert(fx_z63_menu_page(2u, 0x701du) == 0);
            assert(fx_z63_fenestra_gate_set_master(&state1, 1) == Z63_GATE_OK);
        }

        /* Generic native-page declaration: a plugin names the stock Video
         * file type page and the Port lists its rows from that place, with
         * no per-feature Port enum. The pressed option is delivered by
         * value and shown at once; the row leaves with the plugin. */
        {
            FxZ63Menu2Row grade = {0};
            uint32_t grade_handle = 0u;
            FxZ63Menu2Slot *rows[Z63_MENU2_ROWS];
            grade.size = (uint32_t)sizeof(grade);
            grade.version = FX_Z63_MENU2_VERSION;
            strcpy(grade.id, "prorctl.grade");
            grade.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE;
            grade.control = FX_Z63_MENU2_CONTROL_CHOICE;
            grade.order = 40;
            memcpy(grade.title_zh, u"ProRes", sizeof(u"ProRes"));
            memcpy(grade.title_en, u"ProRes", sizeof(u"ProRes"));
            memcpy(grade.options[0], u"HQ", sizeof(u"HQ"));
            memcpy(grade.options[1], u"422", sizeof(u"422"));
            memcpy(grade.options[2], u"LT", sizeof(u"LT"));
            memcpy(grade.options[3], u"Proxy", sizeof(u"Proxy"));
            grade.option_count = 4u;
            grade.value = 0u;
            grade.visible = 1u;
            grade.enabled = 1u;
            assert(z63_menu2_place_rows(&state1, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                        rows, Z63_MENU2_ROWS) == 0u);
            /* An option label past the Port's 12-unit limit is refused, so a
             * plugin cannot silently lose its stock-page rows. */
            {
                FxZ63Menu2Row long_option = grade;
                memcpy(long_option.options[3], u"ProRes 422 Proxy", 34u);
                memset(&req, 0, sizeof(req));
                req.operation = FX_RESOURCE_CALL;
                req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
                req.bytes = sizeof(long_option);
                memcpy(req.data, &long_option, sizeof(long_option));
                assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                             menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_ARGUMENT);
            }
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
            req.bytes = sizeof(grade);
            memcpy(req.data, &grade, sizeof(grade));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            grade_handle = (uint32_t)rep.value[0];
            assert(grade_handle);
            /* The place never reaches an Extensions category page. */
            assert(z63_menu2_category(&state1, 2u, rows, Z63_MENU2_ROWS) == 0u);
            assert(z63_menu2_place_rows(&state1, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                        rows, Z63_MENU2_ROWS) == 1u);
            FxZ63Menu2Slot *slot = rows[0];
            assert(slot == z63_menu2_slot(&state1, grade_handle));
            /* Pressing option 2 (LT) queues an explicit value, not a rotation. */
            assert(z63_menu2_select_value(slot, 2u) == 1u);
            assert(slot->value == 2u);
            assert(z63_menu2_select_value(slot, 4u) == 0u); /* out of range */
            /* Rapid second press coalesces to the latest choice (1) instead
             * of replaying the stale intermediate choice (2). */
            assert(z63_menu2_select_value(slot, 1u) == 1u);
            assert(slot->value == 1u);
            assert(slot->event_count == 1u);
            FxZ63Menu2Event ev;
            assert(z63_menu2_next_event(&state1, grade_handle, &ev) == FX_OK);
            assert(ev.event == FX_Z63_MENU2_CONTROL_CHOICE && ev.value == 1u);
            assert(z63_menu2_next_event(&state1, grade_handle, &ev) == FX_EMPTY);
            /* Master off hides the row: the camera serves its stock page. */
            assert(fx_z63_fenestra_gate_set_master(&state1, 0) == Z63_GATE_OK);
            assert(z63_menu2_place_rows(&state1, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                        rows, Z63_MENU2_ROWS) == 0u);
            assert(z63_menu2_select_value(slot, 1u) == 0u);
            assert(fx_z63_fenestra_gate_set_master(&state1, 1) == Z63_GATE_OK);
            assert(z63_menu2_unregister(&state1, grade_handle) == FX_OK);
            assert(z63_menu2_place_rows(&state1, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                        rows, Z63_MENU2_ROWS) == 0u);
        }

        /* Rejection ring buffer records bad declarations and video-color diag
         * stores the plugin's step/service/error snapshot. */
        {
            FxZ63Menu2Rej rej[16];
            uint32_t rn = z63_menu2_rej_copy(rej, 16u);
            assert(rn >= 1u);
            FxZ63Menu2Row tone = {0};
            FxZ63Menu2Row assist = {0};
            FxZ63Menu2Slot *rows[Z63_MENU2_ROWS];
            tone.size = (uint32_t)sizeof(tone);
            tone.version = FX_Z63_MENU2_VERSION;
            strcpy(tone.id, "demo.log");
            tone.place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE;
            tone.control = FX_Z63_MENU2_CONTROL_CHOICE;
            tone.order = 10;
            memcpy(tone.title_zh, u"Log", sizeof(u"Log"));
            memcpy(tone.title_en, u"Log", sizeof(u"Log"));
            memcpy(tone.options[0], u"N-Log", sizeof(u"N-Log"));
            memcpy(tone.options[1], u"S-Log3", sizeof(u"S-Log3"));
            memcpy(tone.options[2], u"Log3G10", sizeof(u"Log3G10"));
            tone.option_count = 3u;
            tone.value = 0u;
            tone.visible = 1u;
            tone.enabled = 1u;
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
            req.bytes = (uint32_t)sizeof(tone);
            memcpy(req.data, &tone, sizeof(tone));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            assert(z63_menu2_place_rows(&state1, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,
                                        rows, Z63_MENU2_ROWS) == 1u);
            assert(z63_menu2_category(&state1, 4u, rows, Z63_MENU2_ROWS) == 2u); /* unchanged */

            assist = tone;
            strcpy(assist.id, "demo.va");
            assist.place = FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST;
            assist.option_count = 4u;
            memset(assist.options, 0, sizeof(assist.options));
            memcpy(assist.options[0], u"Off", sizeof(u"Off"));
            memcpy(assist.options[1], u"Mon", sizeof(u"Mon"));
            memcpy(assist.options[2], u"Rec", sizeof(u"Rec"));
            memcpy(assist.options[3], u"Both", sizeof(u"Both"));
            memset(&req, 0, sizeof(req));
            req.operation = FX_RESOURCE_CALL;
            req.arg[2] = FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER;
            req.bytes = (uint32_t)sizeof(assist);
            memcpy(req.data, &assist, sizeof(assist));
            assert(platform->io.resource(platform->io.context, FX_RESOURCE_CALL,
                                         menu_binding, &plugin, 5u, &cookie, &req, &rep) == FX_OK);
            assert(z63_menu2_place_rows(&state1, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,
                                        rows, Z63_MENU2_ROWS) == 1u);
        }

        /* Detach (or panic) releases every row the plugin declared. */
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_DETACH,
                                     menu_binding, &plugin, 5u, &cookie, 0, 0) == FX_OK);
        assert(fx_z63_menu_page(2u, 0x7017u) == 0);
        assert(setup_desc->count == 51u);
        assert(state1.menu2.slots[0].in_use == 0u && state1.menu2.slots[1].in_use == 0u);
        fx_z63_menu_text(1, 3670u, &txt, &txt_bytes);
        assert(txt_bytes == 0u);
    }
    printf("ALL C2.01 PORT FENESTRA GATE INTEGRATION TESTS PASSED!\n");
    return 0;
}
