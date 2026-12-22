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
#include "log_interlock.h"
#include "af_overlay_menu.h"
#include "photo_menu.h"
#include "card_boot_native.h"
#include "fenestra_resident.h"
#include "save_diag.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "video_native_menu.h"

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
static uint32_t g_gate_read_extra;
static int32_t g_gate_read_mutate = -1;
static uint8_t g_gate_read_xor;
static uint8_t g_modules_cfg[FX_Z63_CFG_MAX_BYTES];
static uint32_t g_modules_cfg_len;
static int g_modules_cfg_present;
static uint32_t g_modules_cfg_pos;
static uint32_t g_modules_cfg_opens;
static uint32_t g_modules_write_short;
static uint32_t g_modules_write_error;
static uint32_t g_modules_close_error;
static uint8_t g_diag_cfg[4096];
static uint32_t g_diag_cfg_len;
static uint32_t g_diag_cfg_pos;
static int g_diag_cfg_present;
static uint8_t g_diag_new[4096];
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
int fx_card_port_attachment_ready(void) { return 1; }
FxResult fx_resident_start(FxResident **out, const FxPlatform *platform,
                           const FxDiscoveredModule *entry, uint32_t owner,
                           uint32_t generation, const FxModuleDirectory *io,
                           FxResidentHost host) {
    (void)platform; (void)entry; (void)owner; (void)generation; (void)io; (void)host;
    if (out) *out = 0;
    return FX_CAPABILITY;
}
const char *fx_resident_identity(const FxResident *resident) { (void)resident; return 0; }
uint32_t fx_resident_phase(const FxResident *resident) { (void)resident; return 0u; }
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
    if (key == FX_Z63_LOG_FILE_TYPE_KEY) {
        if (g_r3d_native_get_fail) return 0u;
        *out = fx_test_z63_file_type;
        return 1u;
    }
    if (key == FX_Z63_NLOG_NR_LEVEL_KEY) { *out = g_video_settings[0]; return 1u; }
    if (key == FX_Z63_VIEW_ASSIST_KEY) { *out = g_video_settings[1]; return 1u; }
    if (key == FX_Z63_PRO_RES_TONE_KEY) { *out = g_tone_prores; return 1u; }
    if (key == FX_Z63_NLOG_NR_TONE_H265) { *out = g_tone_h265; return 1u; }
    return 0u;
}
uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value) {
    if (key == FX_Z63_LOG_FILE_TYPE_KEY) {
        if (g_r3d_native_set_fail) return 0u;
        fx_test_z63_file_type = value;
        return 1u;
    }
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
    if (strcmp(path, "A:\\FENESTRA\\DIAG.TXT.NEW") == 0) {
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
    if (fd == 22 && g_modules_close_error != 0u)
        return g_modules_close_error;
    if (fd == 24 && g_diag_close_error != 0u)
        return g_diag_close_error;
    return 0u;
}

uint32_t fx_z63_journal_native_remove(const char *path) {
    if (!path) return 1u;
    if (strcmp(path, "A:\\FENESTRA\\DIAG.TXT.NEW") == 0) {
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
    if (strcmp(from, "A:\\FENESTRA\\DIAG.TXT.NEW") != 0 ||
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
    if (path && strcmp(path, "A:\\FENESTRA\\MODULES.CFG") == 0) {
        if (g_modules_cfg_present && (flags & 0x200u) == 0u) return -1;
        g_modules_cfg_len = 0u;
        g_modules_cfg_pos = 0u;
        return 22;
    }
    if (path && strcmp(path, "A:\\FENESTRA\\DIAG.TXT") == 0) {
        /* DIAG.TXT is never rewritten in place: the dump uses DIAG.TXT.NEW. */
        ++g_diag_live_write_opens;
        return -1;
    }
    if (path && strcmp(path, "A:\\FENESTRA\\DIAG.TXT.NEW") == 0) {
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
    if (fd == 22) {
        if (!data || bytes > sizeof(g_modules_cfg)) return 1u;
        uint32_t stored = bytes > g_modules_write_short ? bytes - g_modules_write_short : 0u;
        if (stored) memcpy(g_modules_cfg, data, stored);
        g_modules_cfg_len = stored;
        g_modules_cfg_pos = 0u;
        g_modules_cfg_present = 1;
        if (done) *done = stored;
        return g_modules_write_error;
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
FxResult fx_z63_startup_after_app_ready(FxZ63PortState *p) { (void)p; return FX_OK; }
void fx_z63_startup_settings_start(FxZ63PortState *p) { (void)p; }
void fx_z63_startup_stop(FxZ63PortState *p) { (void)p; }
void fx_z63_record_session_init(FxZ63RecordSession *r) { memset(r, 0, sizeof(*r)); }
void fx_z63_nraw_init(FxZ63Nraw *n) { memset(n, 0, sizeof(*n)); }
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
uint32_t fx_z63_pc_hsfc(void) { return 1u; }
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

static uint32_t category_row(FxNativeMenu *menu, const uint16_t *needle) {
    for (uint32_t i = 0u; i < menu->descriptor.count; ++i) {
        const uint16_t *text = 0;
        uint32_t bytes = 0u;
        fx_z63_menu_text(1, (int32_t)menu->rows[i].word[0], &text, &bytes);
        if (u16_contains(text, needle)) return i;
    }
    return 0xffffffffu;
}

static const uint16_t *category_help(FxNativeMenu *menu, const uint16_t *needle) {
    static const uint16_t empty[] = u"";
    uint32_t row = category_row(menu, needle);
    if (row == 0xffffffffu) return empty;
    const uint16_t *text = 0;
    uint32_t bytes = 0u;
    fx_z63_menu_text(1, (int32_t)menu->rows[row].word[1], &text, &bytes);
    return bytes ? text : empty;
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
    assert(v.desc.count == 14 && v.tail[1] == 2 && v.callbacks[0] == 100 && v.callbacks[4] == 5);
    assert(v.rows[5].word[0] == 3305 && v.rows[7].word[6] == 104);
    for (unsigned i = 4; i <= 6; i++) {
        assert(video_grade(v.rows[i].word[6]) == (int)i - 3);
        assert(v.events[i] == (uintptr_t)v.actions);
        assert((v.rows[i].word[4] & UINT32_C(0x0d)) == UINT32_C(0x0d));
        assert((v.rows[i].word[4] & UINT32_C(0x2210)) == 0u);
    }
    assert(v.rows[13].word[6] == R3D_NE_FILE);
    assert(v.events[13] == (uintptr_t)v.actions);
    assert((v.rows[13].word[4] & UINT32_C(0x0d)) == UINT32_C(0x0d));
    for (unsigned i = 0; i < 14; i++) assert(v.rows[i].word[6] != 11837u);
    assert(v.actions[6].callback == 0x403c2c5c && v.actions[6].next == 0x117);
    assert(v.actions[11].callback == 0x403c2c5c && v.actions[11].next == 0x117);
    assert(v.actions[9].condition == 0x403c2d14 && v.actions[15].event == 0x3f2);
    assert(ev[6].next == 0x713 && cb[0] == 1 && stock.d.count == 10);
    video_bind_moves(&v, 0, 123);
    for (unsigned i = 0; i < 14; ++i) {
        const FxNativeEvent *e = (const FxNativeEvent *)v.events[i];
        assert(e[2].callback == 123 && e[12].callback == 123);
        assert(e[6].next == ((i >= 3 && i <= 6) || i == 13 ? 0x117u : 0x713u));
        assert(video_help_id(v.rows[i].word[6], 3469) == ((i >= 4 && i <= 6) ? 3465u+i : 0u));
    }
    assert(ev[2].callback == 0x40590464 && !video_help_id(PR_HQ, 3469));
    ev[2].callback = 0x40590d74;
    ev[12].callback = 0x40590f50;
    p.identity = 0x1170002u;
    stock.d.count = 9;
    ev[5] = ev[6] = ev[11] = (FxNativeEvent){0x2b8, 0x40590fc0, 0, 0x714};
    video_build(&v, &p, 101, 102, 3342);
    assert(v.events[0] == events[0] && v.events[4] == (uintptr_t)v.actions);
    assert(v.actions[5].callback == 102 && v.actions[6].callback == 102 && v.actions[11].callback == 102);
    assert(v.rows[9].word[0] == 3343 && v.rows[12].word[0] == 3344 && v.rows[12].word[6] == HV_LOG3);
    video_bind_moves(&v, 1, 124);
    assert(v.actions[2].callback == 124 && v.actions[12].callback == 124);
    assert(v.events[0] == events[0] && ev[2].callback == 0x40590d74);
    for (unsigned i = 9; i < 13; ++i)
        assert(video_help_id(v.rows[i].word[6], 3469) == 3472u + (i - 9u) % 2u);
    for (unsigned i = 9; i < 13; ++i)
        assert((v.rows[i].word[4] & UINT32_C(0x0d)) == 0u);
    assert(strcmp(video_tone_badge(0u, 0, 0u), "SDR") == 0);
    assert(strcmp(video_tone_badge(1u, 0, 0u), "SDR") == 0);
    assert(strcmp(video_tone_badge(2u, 0, 0u), "N-Log") == 0);
    assert(strcmp(video_tone_badge(2u, 1, 0u), "N-Log") == 0);
    assert(strcmp(video_tone_badge(2u, 1, 1u), "S-Log3") == 0);
    assert(strcmp(video_tone_badge(2u, 1, 2u), "Log3G10") == 0);
    assert(strcmp(video_tone_badge(2u, 0, 1u), "N-Log") == 0);
    assert(video_admit(PR_STD, 10, 1, 1, 0) && video_admit(HV10, 12, 1, 0, 0));
    assert(!video_admit(PR_STD, 10, 1, 0, 0) && !video_admit(PR_STD, 10, 1, 1, 1));
    assert(!video_admit(PR_HQ, 9, 0, 1, 0) && !video_admit(HV10, 10, 1, 1, 0));
    assert(!video_admit(0x3184, 9, 1, 1, 0) && !video_admit(11837, 4, 1, 1, 0));
    /* RAW file types keep only stock rows: N-RAW 0/1, ProRes RAW 2/3. */
    assert(video_admit(NRAW_FILE, 0, 1, 1, 0) && video_admit(NRAW_FILE, 1, 1, 1, 0));
    assert(video_admit(PRORES_RAW_FILE, 2, 1, 1, 0) &&
           video_admit(PRORES_RAW_FILE, 3, 1, 1, 0));
    assert(!video_admit(NRAW_FILE, 2, 1, 1, 0) && !video_admit(NRAW_FILE, 9, 1, 1, 0));
    assert(!video_admit(PRORES_RAW_FILE, 0, 1, 1, 0) &&
           !video_admit(PRORES_RAW_FILE, 10, 1, 1, 0));
    assert(!video_admit(NRAW_FILE, 0, 1, 1, 1));
    assert(video_admit(R3D_NE_FILE, 0, 1, 0, 0) &&
           !video_admit(R3D_NE_FILE, 1, 1, 0, 0) &&
           !video_admit(R3D_NE_FILE, 0, 1, 0, 1));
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
    char text[4097];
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

static int modules_cfg_contains(const char *needle) {
    char text[FX_Z63_CFG_MAX_BYTES + 1u];
    uint32_t start = g_modules_cfg_len > FX_Z63_MODULES_CFG_HEADER_BYTES ? FX_Z63_MODULES_CFG_HEADER_BYTES : g_modules_cfg_len;
    uint32_t n = g_modules_cfg_len <= FX_Z63_CFG_MAX_BYTES ? g_modules_cfg_len - start : FX_Z63_CFG_MAX_BYTES - start;
    memcpy(text, g_modules_cfg + start, n);
    text[n] = 0;
    return strstr(text, needle) != 0;
}

static uint32_t modules_cfg_lines(void) {
    uint32_t n = 0u;
    for (uint32_t i = FX_Z63_MODULES_CFG_HEADER_BYTES; i < g_modules_cfg_len; ++i)
        if (g_modules_cfg[i] == '\n') ++n;
    return n;
}

static void set_modules_body(const char *body) {
    uint32_t n = (uint32_t)strlen(body);
    assert(FX_Z63_MODULES_CFG_HEADER_BYTES + n <= sizeof(g_modules_cfg));
    uint32_t lines = 0u;
    for (uint32_t i = 0u; i < n; ++i)
        if (body[i] == '\n') ++lines;
    memset(g_modules_cfg, 0, sizeof(g_modules_cfg));
    memcpy(g_modules_cfg, FX_Z63_MODULES_CFG_MAGIC, 4u);
    uint32_t version = FX_Z63_MODULES_CFG_VERSION;
    uint32_t bytes = n;
    memcpy(g_modules_cfg + 4u, &version, 4u);
    memcpy(g_modules_cfg + 8u, &lines, 4u);
    memcpy(g_modules_cfg + 12u, &bytes, 4u);
    memcpy(g_modules_cfg + FX_Z63_MODULES_CFG_HEADER_BYTES, body, n);
    uint32_t crc = fixture_crc32(g_modules_cfg, 16u);
    /* fixture_crc32 is one-shot; chain the body CRC manually. */
    uint32_t state = ~crc;
    for (uint32_t i = 0u; i < n; ++i) {
        state ^= (uint8_t)body[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(state & 1u));
            state = (state >> 1u) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    crc = ~state;
    memcpy(g_modules_cfg + 16u, &crc, 4u);
    g_modules_cfg_len = FX_Z63_MODULES_CFG_HEADER_BYTES + n;
    g_modules_cfg_pos = 0u;
    g_modules_cfg_present = 1;
}

static void set_gate_cfg_valid(uint32_t master, uint32_t mask) {
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 20u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT2\0\0", 8u);
    memcpy(g_gate_cfg + 8u, &master, sizeof(master));
    memcpy(g_gate_cfg + 12u, &mask, sizeof(mask));
    uint32_t crc = fixture_crc32(g_gate_cfg, 16u);
    memcpy(g_gate_cfg + 16u, &crc, sizeof(crc));
}

static void reset_modules_faults(void) {
    g_modules_write_short = 0u;
    g_modules_write_error = 0u;
    g_modules_close_error = 0u;
    reset_gate_faults();
}

static void modules_fixture_boot(FxZ63PortState *state) {
    memset(state, 0, sizeof(*state));
    r3d_fixture_init();
    g_port = state;
    g_mounted = 1;
    g_aborted = 0;
    init_stock_menu_fixture();
    fx_z63_ptp_init(&state->ptp);
    fx_z63_debug_prepare(state);
    fx_z63_ptp_probe(state);
    assert(fx_z63_fenestra_gate_boot(state) == Z63_GATE_OK);
}

static int modules_cfg_only_main(void) {
    FxZ63PortState state;
    const FxZ63SaveDiag *diag = fx_z63_fenestra_gate_save_diag();
    reset_modules_faults();
    reset_gate_faults();

    /* 1. Empty MODULES.CFG is ignored; with no GATE.CFG the adapter defaults apply
     * and the first save writes the complete catalog keyed by module id. */
    g_gate_cfg_present = 0;
    set_modules_body("");
    modules_fixture_boot(&state);
    assert(state.fenestra_master_on == 1u);
    assert(modules_cfg_contains("master=1\n"));
    assert(modules_cfg_contains("h265_quality=1\n"));
    assert(modules_cfg_contains("nraw_opengate=0\n"));
    assert(modules_cfg_contains("photo_enhance=0\n"));
    assert(modules_cfg_contains("card_write=0\n"));
    assert(modules_cfg_lines() == Z63_FEATURE_CATALOG_COUNT + 1u);
    assert(diag->step == 0u && diag->rc == 0u && diag->bytes == 24u);

    /* 2. Garbage or unknown-only MODULES.CFG fails closed to GATE.CFG. */
    reset_modules_faults();
    set_gate_cfg_valid(0u, 0u);
    set_modules_body("garbage\nunknown_module=1\n");
    modules_fixture_boot(&state);
    assert(state.fenestra_master_on == 0u);
    assert(modules_cfg_contains("master=0\n"));
    assert(modules_cfg_contains("h265_quality=0\n"));

    /* 3. Corrupt MODULES.CFG with no GATE.CFG falls back to adapter defaults. */
    reset_modules_faults();
    g_gate_cfg_present = 0;
    set_modules_body("garbage\n");
    modules_fixture_boot(&state);
    assert(state.fenestra_master_on == 1u);

    /* 4. MODULES.CFG without an explicit master line must not enable the master. */
    reset_modules_faults();
    g_gate_cfg_present = 0;
    set_modules_body("h265_quality=1\n");
    modules_fixture_boot(&state);
    assert(state.fenestra_master_on == 0u);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state, Z63_FEATURE_H265_QUALITY));
    assert(modules_cfg_contains("master=0\n"));
    assert(modules_cfg_contains("h265_quality=1\n"));

    /* 5. Valid keyed file loads exact feature bits and round-trips toggles. */
    reset_modules_faults();
    g_gate_cfg_present = 0;
    set_modules_body("master=1\ndesqueeze=1\nh265_quality=0\n");
    modules_fixture_boot(&state);
    assert(state.fenestra_master_on == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&state, Z63_FEATURE_DESQUEEZE) == 1);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state, Z63_FEATURE_H265_QUALITY));
    assert(!fx_z63_fenestra_gate_feature_enabled(&state, Z63_FEATURE_NRAW_TIER));
    assert(!fx_z63_fenestra_gate_feature_enabled(&state, Z63_FEATURE_PHOTO_ENHANCE));
    assert(fx_z63_fenestra_gate_set_feature(&state, Z63_FEATURE_H265_QUALITY, 1) == Z63_GATE_OK);
    assert(modules_cfg_contains("h265_quality=1\n"));
    assert(modules_cfg_contains("desqueeze=1\n"));
    assert(fx_z63_fenestra_gate_set_master(&state, 0) == Z63_GATE_OK);
    assert(modules_cfg_contains("master=0\n"));
    assert(modules_cfg_contains("desqueeze=1\n"));
    assert(modules_cfg_lines() == Z63_FEATURE_CATALOG_COUNT + 1u);

    /* 6. A corrupted MODULES.CFG body fails its CRC and rejects the whole file. */
    reset_modules_faults();
    set_gate_cfg_valid(0u, 0u);
    set_modules_body("master=1\ndesqueeze=1\n");
    g_modules_cfg[FX_Z63_MODULES_CFG_HEADER_BYTES + 7u] ^= 1u;
    modules_fixture_boot(&state);
    assert(state.fenestra_master_on == 0u);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state, Z63_FEATURE_DESQUEEZE));

    /* 7. A failed MODULES.CFG write fails the save even when GATE.CFG succeeded. */
    reset_modules_faults();
    g_modules_write_error = 1u;
    assert(fx_z63_fenestra_gate_set_master(&state, 1) == Z63_GATE_ERR_STORE);
    assert(state.fenestra_adapter.last_result == Z63_GATE_ERR_STORE);
    assert(diag->step == 3u && diag->rc == 1u);
    reset_modules_faults();
    assert(fx_z63_fenestra_gate_set_master(&state, 1) == Z63_GATE_OK);
    assert(modules_cfg_contains("master=1\n"));
    assert(diag->step == 0u && diag->bytes == 24u);
    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
    g_gate_cfg_present = 0;
    g_port = 0;
    return 0;
}

int main(void) {
    (void)modules_cfg_only_main();
#ifdef FX_TEST_MODULES_CFG_ONLY
    return 0;
#endif
    native_video_test();
    r3d_fixture_init();
    init_stock_menu_fixture();
    static FxZ63PortState state1;
    memset(&state1, 0, sizeof(state1));
    /* A suspended bridge owner must keep its lock without stalling shutdown. */
    atomic_store(&state1.debug_lock, 1u);
    fx_z63_debug_shutdown(&state1);
    assert(atomic_load(&state1.debug_lock) == 1u);
    atomic_store(&state1.debug_lock, 0u);
    fx_z63_item51_init(&state1.item51);
    g_port = &state1;
    fx_test_z63_file_type = FX_Z63_LOG_FILE_H265_10;
    g_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    g_tone_prores = FX_Z63_LOG_TONE_NLOG;
    g_gate_cfg_present = 0;
    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
    g_hif_opens = 0u;
    /* Port attach probes PTP before the gate boots, so the saved debug bridge arms. */
    fx_z63_ptp_init(&state1.ptp);
    fx_z63_debug_prepare(&state1);
    fx_z63_ptp_probe(&state1);

    /* 1. First boot defaults master ON, enables ZH_CN.HIF, projects Setup rows. */
    assert(fx_z63_fenestra_gate_boot(&state1) == Z63_GATE_OK);
    /* No saved config yet: keep loading known modules on the first boot. */
    assert(fx_z63_fenestra_gate_module_eligible(&state1, Z63_FEATURE_COMPOSE) == 1);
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
    /* Bug C: first boot arms the debug bridge and opens the PTP endpoint. */
    assert(fx_z63_fenestra_feature_allowed(&state1, "debug_bridge") == 1);
    assert(state1.debug.enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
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
    assert(fen_desc->count == 8u); /* Switch, Status, Thermal, 4 categories, Restore */
    const uint16_t *txt = 0;
    uint32_t txt_bytes = 0u;
    FxNativeRow *fen_rows = (FxNativeRow *)(uintptr_t)fen_desc->rows;
    assert(fen_rows[2].word[6] == 0x7ff9u && fen_rows[2].word[0] == 3480u);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_THERMAL_STOP));
    fx_z63_menu_text(1, (int32_t)fen_rows[2].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"高码率温控: 原厂默认"));
    FxNativeMenu *thermal_menu = (FxNativeMenu *)fen_page;
    assert(row_select_cb(thermal_menu, 2u)(0) == 1u);
    fx_z63_menu_text(1, (int32_t)fen_rows[2].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"高码率温控: 仅预警"));
    assert(fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_THERMAL_STOP) == 1);
    assert(fx_z63_item51_thermal_policy(&state1) == FX_Z63_THERMAL_POLICY_WARN_ONLY);
    assert(row_select_cb(thermal_menu, 2u)(0) == 1u);
    fx_z63_menu_text(1, (int32_t)fen_rows[2].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"高码率温控: 安全停录"));
    assert(fx_z63_item51_thermal_policy(&state1) == FX_Z63_THERMAL_POLICY_SAFE_STOP);
    assert(row_select_cb(thermal_menu, 2u)(0) == 1u);
    fx_z63_menu_text(1, (int32_t)fen_rows[2].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"高码率温控: 原厂默认"));
    assert(fx_z63_item51_thermal_policy(&state1) == FX_Z63_THERMAL_POLICY_STOCK);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_THERMAL_STOP));
    fx_z63_menu_text(1, 3474, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    fx_z63_menu_text(1, 3481, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    fx_z63_menu_text(1, 3669, &txt, &txt_bytes);
    assert(u16_eq(txt, u"R3D NE"));
    fx_z63_menu_text(1, 3480, &txt, &txt_bytes);
    assert(u16_eq(txt, u"高码率温控: 原厂默认"));
    fx_z63_menu_text(9, 3480, &txt, &txt_bytes);
    assert(u16_eq(txt, u"高码率温控: 原厂默认"));
    fx_z63_menu_text(1, (int32_t)fen_rows[3].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"照片功能 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[4].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"视频功能 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[5].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"对焦与模型 >"));
    fx_z63_menu_text(1, (int32_t)fen_rows[6].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"系统与调试 >"));
    static const uint16_t *const main_help[] = {
        u"关闭会隐藏扩展并恢复原厂行为", u"显示启用数量、失败项和字体状态",
        u"高码率温控：原厂、预警或停录",
        u"管理RAW预存、照片画幅和曝光增强", u"管理视频编码、Log、LUT与反挤压",
        u"管理AF主体识别与AI模型切换", u"管理快门声、调试桥与中文字体",
        u"关闭全部扩展并恢复默认设置",
    };
    for (uint32_t i = 0u; i < sizeof(main_help) / sizeof(main_help[0]); ++i) {
        fx_z63_menu_text(1, (int32_t)fen_rows[i].word[1], &txt, &txt_bytes);
        assert(txt_bytes && u16_eq(txt, main_help[i]));
    }

    FxNativePage *photo_page = fx_z63_menu_page(2u, 0x7014u);
    FxNativePage *video_cat_page = fx_z63_menu_page(2u, 0x7015u);
    FxNativePage *focus_page = fx_z63_menu_page(2u, 0x7016u);
    FxNativePage *system_page = fx_z63_menu_page(2u, 0x7017u);
    assert(photo_page && photo_page != &g_setup_page);
    assert(video_cat_page && video_cat_page != &g_setup_page);
    assert(focus_page && focus_page != &g_setup_page);
    assert(system_page && system_page != &g_setup_page);
    /* V4 keeps dedicated submenu entries off the category switch pages.
     * Dehaze is a visible default-off switch; no C2.01 Haze kernel is linked,
     * so enabling it fails closed and the switch stays off. */
    /* 3 photo switches plus the opt-in photo waveform settings subpage. */
    assert(((FxNativeDescriptor *)(uintptr_t)photo_page->descriptor)->count == 4u);
    assert(category_row((FxNativeMenu *)photo_page, u"去雾") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)photo_page, u"波形图设置") != 0xffffffffu);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_DEHAZE));
    FxNativePage *wf_page = fx_z63_menu_page(2u, 0x701Du);
    assert(wf_page && ((FxNativeDescriptor *)(uintptr_t)wf_page->descriptor)->count == 4u);
    assert(fx_z63_photo_waveform_get_mode(&state1) == PWF_MODE_OFF);
    assert(atomic_load(&fx_z63_wf_armed) == 0u);
    FxNativeMenu *wf_menu = (FxNativeMenu *)wf_page;
    assert(row_select_cb(wf_menu, 0u)(0) == 1u);
    assert(fx_z63_photo_waveform_get_mode(&state1) == PWF_MODE_LUMA);
    assert(atomic_load(&fx_z63_wf_armed) == 1u);
    assert(row_select_cb(wf_menu, 1u)(0) == 1u);
    assert(fx_z63_photo_waveform_get_size(&state1) == PWF_SIZE_LARGE);
    assert(row_select_cb(wf_menu, 2u)(0) == 1u);
    assert(fx_z63_photo_waveform_get_position(&state1) == PWF_POS_BOTTOM_LEFT);
    assert(row_select_cb(wf_menu, 3u)(0) == 1u);
    assert(fx_z63_photo_waveform_get_transparency(&state1) == 3u);
    /* Cycle back to OFF and verify hook disarms cleanly. */
    assert(row_select_cb(wf_menu, 0u)(0) == 1u);
    assert(row_select_cb(wf_menu, 0u)(0) == 1u);
    assert(row_select_cb(wf_menu, 0u)(0) == 1u);
    assert(fx_z63_photo_waveform_get_mode(&state1) == PWF_MODE_OFF);
    assert(atomic_load(&fx_z63_wf_armed) == 0u);
    /* Restore defaults for downstream checks. */
    fx_z63_photo_waveform_stop(&state1);
    /* main's 12 video rows plus the visible N-RAW Open Gate switch. */
    assert(((FxNativeDescriptor *)(uintptr_t)video_cat_page->descriptor)->count == 13u);
    FxNativeMenu *video_cat = (FxNativeMenu *)video_cat_page;
    uint32_t og_row = category_row(video_cat, u"N-RAW Open Gate");
    assert(og_row != 0xffffffffu);
    assert(row_select_cb(video_cat, og_row)(0) == 1u);
    assert(fx_z63_item51_opengate_available(&state1, 6u));
    assert(row_select_cb(video_cat, og_row)(0) == 1u);
    assert(!fx_z63_item51_opengate_available(&state1, 6u));
    assert(((FxNativeDescriptor *)(uintptr_t)focus_page->descriptor)->count == 2u);
    /* Battery guard, config menu, debug bridge, safe format, 2 stock rows. */
    assert(((FxNativeDescriptor *)(uintptr_t)system_page->descriptor)->count == 7u);
    assert(category_row((FxNativeMenu *)system_page, u"格卡保护") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)photo_page, u"RAW 画质") == 0xffffffffu);
    assert(category_row((FxNativeMenu *)photo_page, u"像素位移合成") == 0xffffffffu);
    assert(category_row((FxNativeMenu *)photo_page, u"高速连拍 RAW") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)photo_page, u"照片画幅与格式") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)video_cat_page, u"R3D NE 录制") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)video_cat_page, u"H.265 码率") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)video_cat_page, u"自定义 3D LUT") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)focus_page, u"单点 AF 主体叠加") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)system_page, u"自定义快门声") == 0xffffffffu);
    assert(category_row((FxNativeMenu *)system_page, u"只读调试桥") != 0xffffffffu);
    {
        FxNativeMenu *sys_menu = (FxNativeMenu *)system_page;
        assert(category_row(sys_menu, u"卡写入 Card write") != 0xffffffffu);
        uint32_t dbg_row = category_row(sys_menu, u"只读调试桥");
        assert(dbg_row != 0xffffffffu);
        /* Menu toggle OFF revokes; ON opens ptp.enabled without the module UI. */
        assert(row_select_cb(sys_menu, dbg_row)(0) == 1u);
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        assert(row_select_cb(sys_menu, dbg_row)(0) == 1u);
        assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
        /* Fail closed when the PTP preimage is not ready: arm refused + rolled back. */
        assert(row_select_cb(sys_menu, dbg_row)(0) == 1u);
        atomic_store(&state1.ptp_ready, 0u);
        assert(row_select_cb(sys_menu, dbg_row)(0) == 0u);
        assert(!fx_z63_fenestra_feature_allowed(&state1, "debug_bridge"));
        assert(state1.debug.enabled == 0u && atomic_load(&state1.ptp.enabled) == 0u);
        atomic_store(&state1.ptp_ready, 1u);
        assert(row_select_cb(sys_menu, dbg_row)(0) == 1u);
        assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
    }
    assert(category_row((FxNativeMenu *)focus_page, u"AI 对焦模型") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)system_page, u"只读调试桥") != 0xffffffffu);
    assert(category_row((FxNativeMenu *)system_page, u"MiSans 中文字体") != 0xffffffffu);
    struct { FxNativePage *page; const uint16_t *label; const uint16_t *help; } help_rows[] = {
    { photo_page, u"高速连拍 RAW", u"C15-C120高速连拍可选RAW/JPEG" },
        { photo_page, u"照片画幅与格式", u"当前仍用原厂画幅和格式，不新增" },
        { video_cat_page, u"H.265 码率", u"码率越低文件越小，按需选档" },
        { video_cat_page, u"N-RAW 画质", u"N-RAW录制档位越高码流越大" },
        { video_cat_page, u"ProRes 422 档位",
          u"ProRes 422录制可选HQ/422/LT/Proxy" },
        { video_cat_page, u"N-Log 高 ISO 降噪", u"高感光度拍摄时选择降噪档位" },
        { video_cat_page, u"Log 格式", u"录制视频可选N-Log/S-Log3/Log3G10" },
        { video_cat_page, u"Log 监看辅助", u"Log拍摄时屏幕按正常色彩监看" },
        { video_cat_page, u"变形反挤压监看", u"变形镜头时按倍率还原屏幕监看" },
        { video_cat_page, u"自定义 3D LUT", u"用卡上LUT给视频监看或录制套色" },
        { focus_page, u"AI 对焦模型", u"对焦时可切原厂或鸟类AI模型" },
        { system_page, u"只读调试桥", u"USB/PTP调试桥；卡写入单独开关" },
        { system_page, u"卡写入 Card write", u"仅允许写入卡上FENESTRA目录" },
        { system_page, u"MiSans 中文字体", u"菜单用MiSans显示，关闭恢复原厂" },
    };
    for (uint32_t i = 0u; i < sizeof(help_rows) / sizeof(help_rows[0]); ++i)
        assert(u16_eq(category_help((FxNativeMenu *)help_rows[i].page,
                                    help_rows[i].label), help_rows[i].help));
    assert(fx_z63_menu_page(2u, FX_Z63_PHOTO_SDR_PAGE) == 0);

    FxNativeDescriptor *setup_desc = (FxNativeDescriptor *)(uintptr_t)g_setup_page.descriptor;
    assert(setup_desc->count == 51u); /* 1 Fenestra + 50 stock; unready Setup rows hidden */
    assert(fx_z63_menu_font(1, 3285) == Z63_FONT_FID_ZH_CN);

    fx_z63_menu_text(1, 3286, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Fenestra 总开关: 开启"));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    /* safe_format, dehaze, and the R3D NE row are visible default-off switches. */
    assert(u16_eq(txt, u"状态: 已启用 11/25 已存0m"));
    /* Dehaze has no C2.01 Haze kernel: enabling fails closed and stays off. */
    assert(z63_fenestra_adapter_set_feature(&state1.fenestra_adapter,
                                             Z63_FEATURE_DEHAZE, 1) == Z63_GATE_ERR_ARM);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_DEHAZE));
    fx_z63_menu_text(1, 3288, &txt, &txt_bytes);
    assert(u16_eq(txt, u"恢复默认设置"));
    fx_z63_menu_text(1, (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE, &txt, &txt_bytes);
    assert(u16_eq(txt, u"单点 AF 主体叠加: 关闭"));
    fx_z63_menu_text(1, 3338, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 格式: Log3G10"));
    fx_z63_menu_text(1, 3339, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 格式"));
    fx_z63_menu_text(1, 3340, &txt, &txt_bytes);
    assert(u16_eq(txt, u"高 ISO 降噪"));
    fx_z63_menu_text(1, 3341, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 监看辅助"));
    const uint16_t *help[] = {u"画质与文件大小均衡。", u"码率较低，文件较小。", u"低码率，适合代理剪辑。",
                              u"后期调色时选用 S-Log3。", u"后期调色时选用 Log3G10。"};
    for (int i = 0; i < 5; ++i) {
        fx_z63_menu_text(1, 3469 + i, &txt, &txt_bytes);
        assert(txt_bytes && u16_eq(txt, help[i]));
    }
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
    assert(vid_desc->count == FX_Z63_VIDEO_STOCK_ROWS + 2u);
    const FxNativeRow *vrows = (const FxNativeRow *)(uintptr_t)vid_desc->rows;
    assert(vrows[9].word[0] == 3291u && vrows[10].word[0] == 3290u &&
           vrows[11].word[0] == 3292u);
    for (uint32_t r = 9u; r <= 11u; ++r) {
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
    assert(u16_eq(txt, u"变形反挤压: 1.50倍"));
    assert(fx_z63_menu_font(1, (int32_t)vrows[11].word[0]) == Z63_FONT_FID_ZH_CN);
    assert(!fx_z63_menu_page(2u, 0x7007u) && !fx_z63_menu_page(2u, 0x700au));
    fx_z63_menu_text(1, 3305, &txt, &txt_bytes);
    assert(u16_eq(txt, u"ProRes 422 LT 10位 (MOV)"));
    fx_z63_menu_text(1, 3344, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log3G10"));
    /* Log labels follow the codec-specific tone interlock. */
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log3G10"));
    g_tone_h265 = FX_Z63_LOG_TONE_LOG3G10;
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log3G10"));
    g_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    assert(fx_z63_item51_select_log_type(&state1, FX_Z63_LOG_SLOG3));
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"S-Log3"));
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"S-Log3"));
    g_tone_prores = FX_Z63_LOG_TONE_SDR;
    g_tone_h265 = FX_Z63_LOG_TONE_HLG;
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    assert(fx_z63_item51_select_log_type(&state1, FX_Z63_LOG_LOG3G10));
    g_tone_prores = g_tone_h265 = FX_Z63_LOG_TONE_NLOG;
    atomic_store(&state1.item51.master, FX_Z63_MASTER_OFF);
    fx_z63_menu_text(1, 0x30fc, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    atomic_store(&state1.item51.master, FX_Z63_MASTER_ON);
    assert(fx_z63_item51_select_log_type(&state1, FX_Z63_LOG_NLOG));
    fx_z63_menu_text(1, 0x30ff, &txt, &txt_bytes);
    assert(u16_eq(txt, u"stock"));
    assert(fx_z63_item51_select_log_type(&state1, FX_Z63_LOG_LOG3G10));
    g_tone_prores = g_tone_h265 = 0u;
    FxNativePage *h265_opt_page = fx_z63_menu_page(2u, 0x7004u);
    assert(h265_opt_page != 0);
    fx_z63_menu_text(1, 3298, &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 100%"));
    g_setup_page.descriptor = saved_setup_desc;

    /* LUT pages live under 0x117 only. */
    FxNativePage *lut_page = fx_z63_menu_page(2u, 0x7019u);
    FxNativePage *lut_settings = fx_z63_menu_page(2u, 0x701bu);
    assert(lut_page && lut_settings);
    assert(!fx_z63_menu_page(2u, 0x701au) && !fx_z63_menu_page(2u, 0x701cu));
    FxNativeDescriptor *lut_desc = (FxNativeDescriptor *)(uintptr_t)lut_page->descriptor;
    FxNativeDescriptor *lut_set_desc = (FxNativeDescriptor *)(uintptr_t)lut_settings->descriptor;
    assert(lut_desc->count == 8u && lut_set_desc->count == 8u);
    const FxNativeRow *lut_rows = (const FxNativeRow *)(uintptr_t)lut_desc->rows;
    const FxNativeRow *lut_set_rows = (const FxNativeRow *)(uintptr_t)lut_set_desc->rows;
    for (uint32_t i = 0u; i < 4u; ++i) {
        assert(lut_rows[1u + i].word[0] == 3485u + i);
        assert(lut_rows[1u + i].word[6] == 0x7e71u + i);
    }
    assert(lut_rows[0].word[0] == 3484u && lut_rows[0].word[6] == 0x7e70u);
    assert(lut_rows[5].word[6] == 0x7e7au && lut_rows[6].word[6] == 0x7e7bu);
    assert(lut_rows[7].word[0] == 3489u && lut_rows[7].word[6] == 0x7e79u);
    assert(lut_set_rows[5].word[6] == 0x7e85u);
    assert(lut_set_rows[6].word[6] == 0x7e86u &&
           lut_set_rows[7].word[6] == 0x7e87u);
    FxNativePage *va_page = fx_z63_menu_page(2u, 0x700bu);
    assert(va_page != 0);
    FxNativeDescriptor *va_desc = (FxNativeDescriptor *)(uintptr_t)va_page->descriptor;
    assert(va_desc->count == 4u);
    const FxNativeRow *va_rows = (const FxNativeRow *)(uintptr_t)va_desc->rows;
    assert(va_rows[0].word[6] == 0x7e50u && va_rows[1].word[6] == 0x7e51u &&
           va_rows[2].word[6] == 0x7e52u && va_rows[3].word[6] == 0x7e53u);
    assert(va_rows[0].word[0] == 3497u && va_rows[3].word[0] == 3500u);
    const uint16_t *lut_a = 0;
    const uint16_t *lut_b = 0;
    uint32_t dyn_bytes = 0u;
    assert(fx_z63_lut3d_error() == FX_Z63_LUT3D_ERR_INPUT);
    fx_z63_menu_text(1, 3482, &txt, &txt_bytes);
    assert(u16_eq(txt, u"! 本模式 LUT 文件夹为空 (NLOG/SLOG3/LOG3G10): 关闭"));
    lut_a = txt;
    fx_z63_menu_text(1, 3483, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 还原 LUT"));
    fx_z63_menu_text(1, 3485, &txt, &txt_bytes);
    lut_b = txt;
    assert(lut_a != lut_b);
    fx_z63_menu_text(1, 3486, &txt, &dyn_bytes);
    assert(lut_a != lut_b);
    static const char last_name[] = "abcdefghijklmnopqrstuvwxyz.cube";
    memcpy(state1.item51.lut3d_name[3], last_name, sizeof(last_name));
    atomic_store(&state1.item51.lut3d_name_count, FX_Z63_LUT3D_SLOTS);
    fx_z63_menu_text(1, 3488, &txt, &dyn_bytes);
    assert(u16_eq(txt, u"abcdefghijklmnopqrstuvwxyz.cube"));
    assert(u16_eq(lut_b, u"LUT 1"));
    atomic_store(&state1.item51.lut3d_name_count, 0u);
    fx_z63_menu_text(1, 3491, &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 100%"));
    fx_z63_menu_text(1, 3496, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Log 直通 LUT"));
    fx_z63_menu_text(1, 3497, &txt, &txt_bytes);
    assert(u16_eq(txt, u"关闭"));
    fx_z63_menu_text(1, 3500, &txt, &txt_bytes);
    assert(u16_eq(txt, u"✓ 监看+烧录"));
    FxNativeMenu *va_menu = (FxNativeMenu *)va_page;
    uint32_t route = 99u;
    assert(row_select_cb(va_menu, 0u)(0) == 1u);
    assert(fx_z63_item51_lut3d_route(&state1, &route) == 1 &&
           route == FX_Z63_VA_MODE_OFF);
    assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(row_select_cb(va_menu, 1u)(0) == 1u);
    assert(fx_z63_item51_lut3d_route(&state1, &route) == 1 &&
           route == FX_Z63_VA_MODE_MONITOR);
    assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(row_select_cb(va_menu, 2u)(0) == 1u);
    assert(fx_z63_item51_lut3d_route(&state1, &route) == 1 &&
           route == FX_Z63_VA_MODE_BURN);
    assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    assert(row_select_cb(va_menu, 3u)(0) == 1u);
    assert(fx_z63_item51_lut3d_route(&state1, &route) == 1 &&
           route == FX_Z63_VA_MODE_BOTH);
    assert(g_video_settings[1] == FX_Z63_VIEW_ASSIST_ON);
    /* Per-feature switches: H.265 off hides its native row/option page and hook. */
    FxNativePage *video_page = fx_z63_menu_page(2u, 0x10au);
    assert(video_page && video_page != &g_video_page);
    FxNativeDescriptor *video_desc = (FxNativeDescriptor *)(uintptr_t)video_page->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_STOCK_ROWS + 2u);
    FxNativeRow *video_rows = (FxNativeRow *)(uintptr_t)video_desc->rows;
    assert(video_rows[9].word[6] == 0x7f40u);
    assert(video_rows[10].word[6] == 0x7f41u);
    assert(video_rows[11].word[6] == 0x7f42u);
    assert(video_rows[12].word[0] == g_video_rows[10].word[0]);
    FxNativeMenu *video_cat_menu = (FxNativeMenu *)video_cat_page;
    uint32_t h265_row = category_row(video_cat_menu, u"H.265 码率");
    assert(h265_row != 0xffffffffu);

    /* Video interlock: visible ProRes/Log toggles, default-off R3D NE and LUT,
     * and SDK bindings that follow the same gate. */
    {
        uint32_t prores_row = category_row(video_cat_menu, u"ProRes 422 档位");
        uint32_t log_row = category_row(video_cat_menu, u"Log 格式");
        uint32_t r3d_row = category_row(video_cat_menu, u"R3D NE 录制");
        assert(prores_row != 0xffffffffu && log_row != 0xffffffffu);
        assert(category_row(video_cat_menu, u"Log 监看辅助") != 0xffffffffu);
        assert(r3d_row != 0xffffffffu);
        assert(category_row(video_cat_menu, u"Log/View Assist") == 0xffffffffu);
        fx_z63_menu_text(1, (int32_t)video_cat_menu->rows[r3d_row].word[0],
                         &txt, &txt_bytes);
        assert(u16_eq(txt, u"R3D NE 录制: 关闭"));
        assert(row_select_cb(video_cat_menu, r3d_row)(0) == 1u);
        assert(atomic_load(&state1.r3d_pending) == 1u);
        assert(atomic_load(&state1.r3d_written) == 0u);
        assert(fx_z63_fenestra_feature_allowed(&state1, "r3d_ne") == 1);
        assert(z63_fenestra_adapter_feature_enabled(&state1.fenestra_adapter,
                                                    Z63_FEATURE_R3D_NE) == 1);
        fx_z63_menu_text(1, (int32_t)video_cat_menu->rows[r3d_row].word[0],
                         &txt, &txt_bytes);
        assert(u16_eq(txt, u"R3D NE 录制: 开启"));
        assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_VIDEO_COLOR_LUT, 1) ==
               Z63_GATE_OK);
        assert(fx_z63_fenestra_feature_allowed(&state1, "video_color_lut") == 1);
        assert(z63_fenestra_adapter_feature_enabled(&state1.fenestra_adapter,
                                                    Z63_FEATURE_VIDEO_COLOR_LUT) == 1);
        assert(row_select_cb(video_cat_menu, r3d_row)(0) == 1u);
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

        fx_z63_menu_text(1, (int32_t)video_cat_menu->rows[prores_row].word[0],
                         &txt, &txt_bytes);
        assert(u16_eq(txt, u"ProRes 422 档位: 开启"));
        uint32_t restores = g_prores_restore_calls;
        assert(row_select_cb(video_cat_menu, prores_row)(0) == 1u);
        assert(fx_z63_fenestra_feature_allowed(&state1, "prores_ctrl") == 0);
        assert(g_prores_restore_calls > restores);
        fx_z63_menu_text(1, (int32_t)video_cat_menu->rows[prores_row].word[0],
                         &txt, &txt_bytes);
        assert(u16_eq(txt, u"ProRes 422 档位: 关闭"));
        assert(row_select_cb(video_cat_menu, prores_row)(0) == 1u);
        assert(fx_z63_fenestra_feature_allowed(&state1, "prores_ctrl") == 1);

        uint32_t item_value = 0u;
        assert(fx_z63_item51_log_type(&state1, &item_value) == 1 &&
               item_value == FX_Z63_LOG_LOG3G10);
        assert(row_select_cb(video_cat_menu, log_row)(0) == 1u);
        assert(fx_z63_fenestra_feature_allowed(&state1, "item51.log_type") == 0);
        assert(fx_z63_item51_log_type(&state1, &item_value) == 0);
        assert(row_select_cb(video_cat_menu, log_row)(0) == 1u);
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
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     color, &owner, 1u, &cookie, 0, 0) == FX_CAPABILITY);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     desq, &owner, 1u, &cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     prores, &owner, 1u, &cookie, 0, 0) == FX_OK);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     session, &owner, 1u, &cookie, 0, 0) == FX_OK);
        assert(row_select_cb(video_cat_menu, prores_row)(0) == 1u);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     prores, &owner, 2u, &cookie, 0, 0) == FX_CAPABILITY);
        assert(platform->io.resource(platform->io.context, FX_RESOURCE_ATTACH,
                                     session, &owner, 2u, &cookie, 0, 0) == FX_CAPABILITY);
        assert(row_select_cb(video_cat_menu, prores_row)(0) == 1u);
    }
    assert(row_select_cb(video_cat_menu, h265_row)(0) == 1u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "h265_quality") == 0);
    assert(fx_z63_item51_select_h265(&state1, Z63_H265_TIER_60) == 0);
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    video_desc = (FxNativeDescriptor *)(uintptr_t)fx_z63_menu_page(2u, 0x10au)->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_STOCK_ROWS + 1u);
    video_rows = (FxNativeRow *)(uintptr_t)video_desc->rows;
    assert(video_rows[9].word[6] == 0x7f40u);
    assert(video_rows[10].word[6] == 0x7f42u);
    fx_z63_menu_text(1, (int32_t)video_cat_menu->rows[h265_row].word[0], &txt, &txt_bytes);
    assert(u16_eq(txt, u"H.265 码率: 关闭"));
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
    assert(row_select_cb(video_cat_menu, h265_row)(0) == 1u);
    assert(fx_z63_fenestra_feature_allowed(&state1, "h265_quality") == 1);
    assert(fx_z63_item51_select_h265(&state1, Z63_H265_TIER_60) == 1);
    assert(fx_z63_menu_page(2u, 0x7004u) != 0);
    video_desc = (FxNativeDescriptor *)(uintptr_t)fx_z63_menu_page(2u, 0x10au)->descriptor;
    assert(video_desc->count == FX_Z63_VIDEO_STOCK_ROWS + 2u);

    /* Disabling all video features removes those rows and restores stock video page. */
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_H265_QUALITY, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NRAW_TIER, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_DESQUEEZE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_PRO_RES_CTRL, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_LOG_TYPE, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_NLOG_NR, 0) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_3D_LUT, 0) == Z63_GATE_OK);
    assert(fx_z63_menu_page(2u, 0x10au) == fx_z63_page_original(2u, 0x10au));
    assert(fx_z63_menu_page(2u, 0x7004u) == 0);
    assert(fx_z63_menu_page(2u, 0x7005u) == 0);
    assert(fx_z63_menu_page(2u, 0x7006u) == 0);
    assert(fx_z63_menu_page(2u, 0x7007u) == 0);
    assert(fx_z63_menu_page(2u, 0x7009u) == 0);
    assert(fx_z63_menu_page(2u, 0x700au) == 0);
    assert(fx_z63_menu_page(2u, 0x7019u) == 0);
    assert(fx_z63_menu_page(2u, 0x701au) == 0);
    assert(fx_z63_menu_page(2u, 0x701bu) == 0);
    assert(fx_z63_menu_page(2u, 0x701cu) == 0);
    FxNativeDescriptor *va_off_desc = (FxNativeDescriptor *)(uintptr_t)
        fx_z63_menu_page(2u, 0x700bu)->descriptor;
    assert(va_off_desc->count == 4u);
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
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_3D_LUT, 1) == Z63_GATE_OK);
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
    assert(!fx_z63_fenestra_feature_allowed(&state1, "black_level"));
    assert(((const FxNativeRow *)(uintptr_t)
                ((const FxNativeDescriptor *)(uintptr_t)
                    fx_z63_menu_page(2u, 0x193u)->descriptor)->rows)[29].word[0] ==
           UINT32_C(0x448));
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_BLACKLEVEL, 1) ==
           Z63_GATE_OK);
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

    assert(fx_z63_fenestra_feature_allowed(&state1, "nraw_tier") == 1);
    FxServiceRequest asset_req = {.operation = FX_RESOURCE_CALL, .arg = {0u, 0u, Z63_ASSETS_GET, Z63_ASSETS_FONT}};
    FxServiceReply asset_rep = {0};
    assert(fx_z63_assets_resource(FX_RESOURCE_CALL, &asset_req, &asset_rep) == FX_OK);

    /* Debug bridge and PTP were armed at first boot. C2.01 has no module UI:
     * the binding attach must keep the gate-armed bridge instead of clearing it. */
    assert(state1.debug.enabled == 1u && atomic_load(&state1.ptp.enabled) == 1u);
    assert(state1.debug.write_enabled == 0u);
    assert(!fx_z63_fenestra_gate_feature_enabled(&state1, Z63_FEATURE_CARD_WRITE));
    FxPlatformOwner dbg_owner = {0};
    uint64_t dbg_cookie = 0u;
    FxServiceRequest dbg_req = {0};
    FxServiceReply dbg_rep = {0};
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    assert(state1.debug.write_enabled == 0u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_ENABLE;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    assert(fx_z63_ptp_ready() == 1);
    /* Card write is a separate menu switch: attach keeps it only while ON. */
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 1) == Z63_GATE_OK);
    assert(state1.debug.write_enabled == 1u);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_STATUS;
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_CALL, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    FxZ63DebugBindingStatus bind_status;
    memcpy(&bind_status, dbg_rep.data, sizeof(bind_status));
    assert(bind_status.enable == 1u && bind_status.attached == 1u);
    atomic_store(&state1.debug_lock, 1u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, 0, 0) == FX_BUSY);
    atomic_store(&state1.debug_lock, 0u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, 0, 0) == FX_OK);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_PANIC, &dbg_owner, 42u, &dbg_cookie, 0, 0) == FX_OK);
    assert(state1.debug.attached == 0u && state1.debug.enabled == 0u);
    assert(atomic_load(&state1.ptp.enabled) == 0u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    assert(state1.debug.write_enabled == 1u);
    assert(atomic_load(&state1.ptp.enabled) == 1u);
    assert(fx_z63_fenestra_gate_set_feature(&state1, Z63_FEATURE_CARD_WRITE, 0) == Z63_GATE_OK);
    assert(state1.debug.write_enabled == 0u && state1.debug.enabled == 1u);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_DETACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(fx_z63_debug_resource(&state1, FX_RESOURCE_ATTACH, &dbg_owner, 42u, &dbg_cookie, &dbg_req, &dbg_rep) == FX_OK);
    assert(state1.debug.attached == 1u && state1.debug.enabled == 1u);
    assert(state1.debug.write_enabled == 0u);
    dbg_req.arg[2] = FX_Z63_DEBUG_BIND_ENABLE;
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
    fx_z63_menu_text(1, 3286, &txt, &txt_bytes);
    assert(u16_eq(txt, u"Fenestra 总开关: 关闭"));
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
    assert(setup_desc->count == 51u);
    atomic_store(&state2.nraw.tier, FX_Z63_NRAW_HIGH);
    state2.prores_grade = 3u;
    state2.record.cfg_lo = 0x1234u;
    assert(row_select_cb(fen_menu, 7u)(0) == 1u);
    assert(state2.fenestra_master_on == 0u);
    assert(fx_z63_item51_master(&state2.item51) == 0);
    assert(fx_z63_item51_desq_ratio(&state2) == FX_Z63_DESQ_OFF);
    assert(state2.font_active == 0u);
    assert(setup_desc->count == 51u);
    assert(atomic_load(&state2.nraw.tier) == (uint32_t)FX_Z63_NRAW_NONE);
    assert(state2.prores_grade == 0u);
    assert(state2.record.cfg_lo == 0u);

    /* 5. Queries must not install a menu. After attach, Video works without visiting Setup. */
    init_stock_menu_fixture();
    g_gate_cfg_present = 0;
    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
    static FxZ63PortState state3;
    memset(&state3, 0, sizeof(state3));
    g_port = &state3;
    fx_z63_ptp_init(&state3.ptp);
    fx_z63_debug_prepare(&state3);
    fx_z63_ptp_probe(&state3);
    assert(fx_z63_fenestra_gate_boot(&state3) == Z63_GATE_OK);
    assert(fx_z63_menu_page(2u, 0x010au) == &g_video_page);
    assert(!atomic_load(&state3.menu));
    fx_z63_menu_install(&state3);
    assert(atomic_load(&state3.menu));
    FxNativePage *direct_vid = fx_z63_menu_page(2u, 0x010au);
    assert(direct_vid && direct_vid != &g_video_page);
    fx_z63_menu_text(1, 3291, &txt, &txt_bytes);
    assert(u16_eq(txt, u"N-RAW 画质: 高画质"));
    fx_z63_menu_text(1, 3290, &txt, &txt_bytes);
    assert(u16_eq(txt, u"H.265 码率: 100%"));
    fx_z63_menu_text(1, 3292, &txt, &txt_bytes);
    assert(u16_eq(txt, u"变形反挤压: 关闭"));

    /* 6. Legacy FXGT1 record migrates master and keeps all features enabled. */
    g_gate_cfg_present = 1;
    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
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
    assert(fx_z63_fenestra_gate_module_eligible(&legacy, Z63_FEATURE_COMPOSE) == 0);
    assert(fx_z63_fenestra_gate_set_master(&legacy, 1) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_module_eligible(&legacy, Z63_FEATURE_COMPOSE) == 1);
    assert(g_gate_open_flags == 0x301u);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "h265_quality") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "nraw_tier") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "desqueeze") == 1);
    assert(fx_z63_fenestra_feature_allowed(&legacy, "debug_bridge") == 1);
    assert(!fx_z63_fenestra_gate_feature_enabled(&legacy, Z63_FEATURE_NRAW_OPENGATE));
    assert(g_gate_cfg_len == 24u && memcmp(g_gate_cfg, "FXGT3\0\0", 8u) == 0);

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

    /* 6b. An explicit saved gate config filters closed modules; corrupt configs
     * fail closed and never put unknown or disabled packages on the allowlist. */
    size_t catalog_count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&catalog_count);
    uint32_t compose_mask = 0u;
    for (size_t i = 0u; i < catalog_count; ++i)
        if (catalog[i].id_code == Z63_FEATURE_COMPOSE) compose_mask = UINT32_C(1) << i;
    assert(compose_mask != 0u);
    g_gate_cfg_present = 1;
    g_gate_cfg_len = 20u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT2\0\0", 8u);
    uint32_t enabled_master = 1u;
    memcpy(g_gate_cfg + 8u, &enabled_master, sizeof(enabled_master));
    memcpy(g_gate_cfg + 12u, &compose_mask, sizeof(compose_mask));
    uint32_t compose_crc = fixture_crc32(g_gate_cfg, 16u);
    memcpy(g_gate_cfg + 16u, &compose_crc, sizeof(compose_crc));
    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
    static FxZ63PortState masked;
    memset(&masked, 0, sizeof(masked));
    g_port = &masked;
    fx_z63_ptp_init(&masked.ptp);
    fx_z63_debug_prepare(&masked);
    fx_z63_ptp_probe(&masked);
    assert(fx_z63_fenestra_gate_boot(&masked) == Z63_GATE_OK);
    assert(fx_z63_fenestra_gate_module_eligible(&masked, Z63_FEATURE_COMPOSE) == 1);
    assert(fx_z63_fenestra_gate_module_eligible(&masked, Z63_FEATURE_CFGMENU) == 0);
    assert(fx_z63_fenestra_gate_module_eligible(&masked, Z63_FEATURE_R3D_NE) == 0);

    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
    g_gate_cfg_len = 20u;
    memset(g_gate_cfg, 0, sizeof(g_gate_cfg));
    memcpy(g_gate_cfg, "FXGT2\0\0", 8u);
    memcpy(g_gate_cfg + 8u, &enabled_master, sizeof(enabled_master));
    memcpy(g_gate_cfg + 12u, &compose_mask, sizeof(compose_mask));
    memcpy(g_gate_cfg + 16u, &compose_crc, sizeof(compose_crc));
    g_gate_cfg[16] ^= 1u;
    static FxZ63PortState corrupt;
    memset(&corrupt, 0, sizeof(corrupt));
    g_port = &corrupt;
    fx_z63_ptp_init(&corrupt.ptp);
    fx_z63_debug_prepare(&corrupt);
    fx_z63_ptp_probe(&corrupt);
    assert(fx_z63_fenestra_gate_boot(&corrupt) == Z63_GATE_OK);
    assert(corrupt.fenestra_adapter.gate.last_result == Z63_GATE_ERR_STATE);
    assert(fx_z63_fenestra_gate_module_eligible(&corrupt, Z63_FEATURE_COMPOSE) == 0);

    /* 7. Persistence save/readback host negative cases and normal round trip. */
    init_stock_menu_fixture();
    reset_gate_faults();
    g_gate_cfg_present = 0;
    g_modules_cfg_present = 0;
    g_modules_cfg_len = 0u;
    static FxZ63PortState state4;
    memset(&state4, 0, sizeof(state4));
    g_port = &state4;
    fx_z63_ptp_init(&state4.ptp);
    fx_z63_debug_prepare(&state4);
    fx_z63_ptp_probe(&state4);
    assert(fx_z63_fenestra_gate_boot(&state4) == Z63_GATE_OK);
    assert(state4.fenestra_adapter.gate.last_result == Z63_GATE_OK);
    assert(state4.fenestra_adapter.last_result == Z63_GATE_OK);
    const FxZ63SaveDiag *save_diag = fx_z63_fenestra_gate_save_diag();
    assert(save_diag->step == 0u && save_diag->rc == 0u &&
           save_diag->bytes == 24u && save_diag->age_ms == 100u);
    assert(g_gate_cfg_len == 24u);
    assert(memcmp(g_gate_cfg, "FXGT3\0\0", 8u) == 0);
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
    assert_diag_contains(" lut_save=2:FFFFFFFF:0");
    reset_gate_faults();
    assert(fx_z63_fenestra_gate_set_master(&state4, 1) == Z63_GATE_OK);
    assert(save_diag->step == 0u && save_diag->rc == 0u &&
           save_diag->bytes == 24u && save_diag->age_ms == 100u);
    assert_diag_contains("gate_save=0:00000000:24");
    assert(state4.fenestra_adapter.gate.last_result == Z63_GATE_OK);
    assert(state4.fenestra_adapter.last_result == Z63_GATE_OK);
    assert(g_gate_cfg_len == 24u);
    assert(memcmp(g_gate_cfg, "FXGT3\0\0", 8u) == 0);
    memcpy(&saved_crc, g_gate_cfg + 20u, sizeof(saved_crc));
    assert(saved_crc == fixture_crc32(g_gate_cfg, 20u));
    fx_z63_menu_text(1, 3287, &txt, &txt_bytes);
    assert(!u16_eq(txt, u"状态: 保存失败"));

    /* APP_READY diagnostic export writes the photo route fields. */
    g_diag_cfg_len = 0u;
    assert(fx_z63_diag_dump_now(&state4) == FX_Z63_DEBUG_OK);
    assert(g_diag_cfg_len > 0u && g_diag_cfg_len < sizeof(g_diag_cfg));
    char diag[4096];
    memcpy(diag, g_diag_cfg, g_diag_cfg_len);
    diag[g_diag_cfg_len] = 0;
    assert(strstr(diag, "photo_preimage=") != 0);
    assert(strstr(diag, " sdr_effective_mode=") != 0);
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
    set_modules_body("master=0\ngyro_gcsv=0\n");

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
    set_modules_body("master=1\ngyro_gcsv=1\n");
    static FxZ63PortState state6;
    memset(&state6, 0, sizeof(state6));
    g_port = &state6;
    fx_z63_ptp_init(&state6.ptp);
    fx_z63_debug_prepare(&state6);
    fx_z63_ptp_probe(&state6);
    assert(fx_z63_fenestra_gate_boot(&state6) == Z63_GATE_OK);
    assert(state6.fenestra_master_on == 1u);
    assert(fx_z63_fenestra_gate_feature_enabled(&state6, Z63_FEATURE_GYRO_GCSV) == 1);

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

    /* 10. After APP_READY, a denied route patch must roll the feature back to OFF. */
    atomic_store(&state4.gyro.app_ready, 1u);
    assert(fx_z63_fenestra_gate_set_feature(&state4, Z63_FEATURE_GYRO_GCSV, 1) == Z63_GATE_ERR_ARM);
    assert(fx_z63_fenestra_gate_feature_enabled(&state4, Z63_FEATURE_GYRO_GCSV) == 0);
    assert(atomic_load(&state4.gyro.enabled) == 0u);
    assert(atomic_load(&state4.gyro.route_installed) == 0u);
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

    uint8_t saved_diag[4096];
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

    printf("ALL C2.01 PORT FENESTRA GATE INTEGRATION TESTS PASSED!\n");
    return 0;
}
