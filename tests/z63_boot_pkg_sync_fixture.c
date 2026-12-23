#include "boot_package_sync.h"
#include "boot_package_cache.h"
#include "catalog.h"
#include "sdk.h"
#include "fenestra_boot_package.h"
#include "fenestra_port_card_shim.h"
#include "fenestra_memory.h"
#include "fenestra_services.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char name[48];
    uint8_t *data;
    uint32_t len;
    int used;
} VFile;

enum { MAX_VFILES = 48, MAX_FDS = 8 };

static VFile g_files[MAX_VFILES];
static int g_fd_file[MAX_FDS];
static uint32_t g_fd_pos[MAX_FDS];
static int g_fd_write[MAX_FDS];
static int g_dir_open;
static uint32_t g_dir_idx;
static uint64_t g_clock_ms;
static int g_aborted;
static int g_mounted = 1;
static int g_record_busy;
static uint32_t g_total_writes, g_total_bytes_written, g_total_renames;
static int g_abort_on_write_n = -1;
static uint32_t g_writes_this_run;
static uint8_t g_identity[32];
static FxPlatform g_platform;
static FxZ63PortState g_port;

static int eq_ci(const char *a, const char *b) {
    for (uint32_t i = 0u; i < 64u; ++i) {
        char ca = fx_port_ascii_lower(a[i]);
        char cb = fx_port_ascii_lower(b[i]);
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
    return 0;
}
static const char *base_name(const char *path) {
    const char *p = path;
    for (const char *s = path; *s; ++s)
        if (*s == '\\' || *s == '/') p = s + 1;
    /* A package in the other plugin folder is a file of its own. */
    if (p - path >= 8 && !memcmp(p - 8, "PLUGINS\\", 8u) && !memcmp(p, "BOOTPKG", 7u)) return p - 8;
    return p;
}
static VFile *find_file(const char *path) {
    const char *bn = base_name(path);
    for (int i = 0; i < MAX_VFILES; ++i)
        if (g_files[i].used && eq_ci(g_files[i].name, bn)) return &g_files[i];
    return NULL;
}
static VFile *put_file(const char *name, const uint8_t *data, uint32_t len) {
    VFile *f = find_file(name);
    if (!f) {
        for (int i = 0; i < MAX_VFILES; ++i) if (!g_files[i].used) { f = &g_files[i]; break; }
    }
    assert(f);
    free(f->data);
    f->data = len ? (uint8_t *)malloc(len) : NULL;
    if (len && data) memcpy(f->data, data, len);
    f->len = len;
    strncpy(f->name, base_name(name), sizeof(f->name) - 1u);
    f->used = 1;
    return f;
}
static void del_file(const char *name) {
    VFile *f = find_file(name);
    if (f) { free(f->data); memset(f, 0, sizeof(*f)); }
}

/* Stubs required by port/catalog/sync */
const FxPlatform *fx_z63_sdk_platform(void) { return &g_platform; }
int fx_card_port_boot_aborted(void) { return g_aborted; }
int fx_card_port_card_mounted(void) { return g_mounted; }
int fx_z63_port_media_removed(void) { return 0; }
int fx_z63_item51_record_busy(void) { return g_record_busy; }
uint64_t fx_card_boot_clock_ms(void *ctx) { (void)ctx; return g_clock_ms; }
void *fx_card_boot_allocate(void *ctx, uint32_t bytes) { (void)ctx; return malloc(bytes ? bytes : 1u); }
void fx_card_boot_release(void *ctx, void *p) { (void)ctx; free(p); }
FxZ63PortState *fx_z63_port_state(void) { return &g_port; }

int32_t fx_card_boot_open(void *ctx, const char *path, uint32_t mode) {
    (void)ctx; (void)mode;
    VFile *f = find_file(path);
    if (!f) return -1;
    for (int i = 0; i < MAX_FDS; ++i) {
        if (g_fd_file[i] < 0) {
            g_fd_file[i] = (int)(f - g_files);
            g_fd_pos[i] = 0u;
            g_fd_write[i] = 0;
            return i;
        }
    }
    return -1;
}
uint32_t fx_card_boot_read_native(void *ctx, int32_t fd, void *buf, uint32_t want, uint32_t *got) {
    (void)ctx;
    *got = 0u;
    if (fd < 0 || fd >= MAX_FDS || g_fd_file[fd] < 0) return 1u;
    VFile *f = &g_files[g_fd_file[fd]];
    uint32_t avail = f->len > g_fd_pos[fd] ? f->len - g_fd_pos[fd] : 0u;
    uint32_t take = want < avail ? want : avail;
    if (take) memcpy(buf, f->data + g_fd_pos[fd], take);
    g_fd_pos[fd] += take;
    *got = take;
    return 0u;
}
uint32_t fx_card_boot_close(void *ctx, int32_t fd) {
    (void)ctx;
    if (fd < 0 || fd >= MAX_FDS || g_fd_file[fd] < 0) return 1u;
    g_fd_file[fd] = -1;
    g_fd_write[fd] = 0;
    return 0u;
}
int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attr) {
    (void)flags; (void)attr;
    VFile *f = put_file(path, NULL, 0u);
    for (int i = 0; i < MAX_FDS; ++i) {
        if (g_fd_file[i] < 0) {
            g_fd_file[i] = (int)(f - g_files);
            g_fd_pos[i] = 0u;
            g_fd_write[i] = 1;
            return i;
        }
    }
    return -1;
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *src, uint32_t len, uint32_t *written, void *arg) {
    (void)arg;
    *written = 0u;
    if (fd < 0 || fd >= MAX_FDS || g_fd_file[fd] < 0 || !g_fd_write[fd]) return 1u;
    ++g_total_writes;
    ++g_writes_this_run;
    if (g_abort_on_write_n >= 0 && (int)g_writes_this_run >= g_abort_on_write_n) {
        g_aborted = 1;
        return 0x80000001u;
    }
    VFile *f = &g_files[g_fd_file[fd]];
    f->data = (uint8_t *)realloc(f->data, f->len + len);
    memcpy(f->data + f->len, src, len);
    f->len += len;
    *written = len;
    g_total_bytes_written += len;
    return 0u;
}
uint32_t fx_z63_journal_native_remove(const char *path) {
    if (!find_file(path)) return 0x80000010u;
    del_file(path);
    return 0u;
}
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to) {
    VFile *f = find_file(from);
    if (!f || find_file(to)) return 1u;
    strncpy(f->name, base_name(to), sizeof(f->name) - 1u);
    ++g_total_renames;
    return 0u;
}
uint32_t fx_z63_directory_open(const char *path, int32_t *dir) {
    (void)path;
    if (g_dir_open) return 1u;
    g_dir_open = 1;
    g_dir_idx = 0u;
    *dir = 1;
    return 0u;
}
uint32_t fx_z63_directory_next(int32_t dir, void *entry) {
    (void)dir;
    uint8_t *raw = (uint8_t *)entry;
    memset(raw, 0, 0x220u);
    while (g_dir_idx < MAX_VFILES) {
        VFile *f = &g_files[g_dir_idx++];
        if (!f->used || strchr(f->name, '\\')) continue;
        size_t n = strlen(f->name);
        for (size_t i = 0u; i < n; ++i) {
            raw[14u + 2u * i] = (uint8_t)f->name[i];
            raw[15u + 2u * i] = 0u;
        }
        uint64_t sz = f->len;
        for (uint32_t i = 0u; i < 8u; ++i) raw[0x218u + i] = (uint8_t)(sz >> (8u * i));
        return 0u;
    }
    return 0x80000030u;
}
uint32_t fx_z63_directory_close(int32_t dir) { (void)dir; g_dir_open = 0; return 0u; }

/* Unused stubs required when linking src/module_manager.c for fx_module_index_*. */
FxResult fx_platform_init(FxPlatformOwner *o, const FxPlatform *p, uint32_t owner, uint32_t gen, uint32_t caps) {
    (void)o; (void)p; (void)owner; (void)gen; (void)caps; return FX_CAPABILITY;
}
FxResult fx_platform_dispatch(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a) {
    (void)o; (void)q; (void)a; return FX_CAPABILITY;
}
FxResult fx_ui_poll_message(FxPlatformOwner *o, void *m, uint32_t cap, uint32_t *bytes) {
    (void)o; (void)m; (void)cap; if (bytes) *bytes = 0u; return FX_EMPTY;
}

static uint8_t g_wlm_tpl[16384];
static uint32_t g_wlm_tpl_len;

static uint64_t cat_bit(uint32_t code) {
    size_t n = 0u;
    const z63_extension_desc_t *c = z63_feature_catalog(&n);
    for (size_t i = 0u; i < n; ++i)
        if (c[i].id_code == code) return UINT64_C(1) << i;
    assert(0);
    return 0u;
}

static void make_fake_wlm(const char *name, uint8_t tag, uint32_t size) {
    (void)tag; (void)size;
    put_file(name, g_wlm_tpl, g_wlm_tpl_len);
}

static void reset_fs(void) {
    for (int i = 0; i < MAX_VFILES; ++i) { free(g_files[i].data); memset(&g_files[i], 0, sizeof(g_files[i])); }
    for (int i = 0; i < MAX_FDS; ++i) g_fd_file[i] = -1;
    g_dir_open = 0; g_dir_idx = 0u; g_clock_ms = 1000u; g_aborted = 0; g_mounted = 1; g_record_busy = 0;
    g_total_writes = g_total_bytes_written = g_total_renames = 0u;
    g_abort_on_write_n = -1; g_writes_this_run = 0u;
    memset(&g_port, 0, sizeof(g_port));
    FxZ63BootPkgMeta z = {0};
    fx_z63_boot_pkg_note_meta(&z);
    fx_z63_boot_pkg_menu_cache_clear();
    fx_z63_boot_pkg_sync_note(0u, 0u, 0u, 0u);
}

static void seed_menu_cache_23(void) {
    static const struct { const char *mod; const char *fid; uint32_t flags; uint32_t place; } k_m[23] = {
        {"afoverly", "af_subject_overlay",       FX_BPKG_MENU_FLAG_HAS_MENU, 3u},
        {"aimodels", "org.m6ga.ai_model_switch", FX_BPKG_MENU_FLAG_HAS_MENU, 3u},
        {"blklvl",   "org.m6ga.blacklevel",      FX_BPKG_MENU_FLAG_HAS_MENU, 12u},
        {"cfgmenu",  "org.m6ga.cfgmenu",         FX_BPKG_MENU_FLAG_HAS_MENU | FX_BPKG_MENU_FLAG_ALWAYS_KEEP, 6u},
        {"dbgbrdg",  "org.m6ga.debug_bridge",    0u, 0u},
        {"desq",     "org.m6ga.desqueeze",       FX_BPKG_MENU_FLAG_HAS_MENU, 2u},
        {"falsecol", "false_color",              FX_BPKG_MENU_FLAG_HAS_MENU, 2u},
        {"gyroside", "org.m6ga.gyro_sidecar",    FX_BPKG_MENU_FLAG_HAS_MENU, 4u},
        {"h265q",    "org.m6ga.h265_quality",    FX_BPKG_MENU_FLAG_HAS_MENU, 8u},
        {"nlog_nr",  "org.m6ga.nlog_nr",         FX_BPKG_MENU_FLAG_HAS_MENU, 2u},
        {"nrawtier", "org.m6ga.nraw_tier",       FX_BPKG_MENU_FLAG_HAS_MENU, 7u},
        {"opengate", "org.m6ga.opengate",        FX_BPKG_MENU_FLAG_HAS_MENU, 9u},
        {"pairedhd", "paired_hdr",               FX_BPKG_MENU_FLAG_HAS_MENU, 1u},
        {"photenh",  "org.m6ga.photo_enhance",   FX_BPKG_MENU_FLAG_HAS_MENU, 1u},
        {"photopre", "photo_presets",            FX_BPKG_MENU_FLAG_HAS_MENU, 1u},
        {"prorctl",  "org.m6ga.prores_ctrl",     FX_BPKG_MENU_FLAG_HAS_MENU, 9u},
        {"pxshift",  "org.m6ga.pixel_shift",     FX_BPKG_MENU_FLAG_HAS_MENU, 1u},
        {"r3d_ne",   "org.m6ga.r3d_ne",          FX_BPKG_MENU_FLAG_HAS_MENU, 9u},
        {"rawprec",  "org.m6ga.raw_precapture",  FX_BPKG_MENU_FLAG_HAS_MENU, 1u},
        {"rawquali", "raw_quality",              FX_BPKG_MENU_FLAG_HAS_MENU, 1u},
        {"videocol", "org.m6ga.video_color_lut", FX_BPKG_MENU_FLAG_HAS_MENU, 10u},
        {"wavshut",  "wav_shutter",              FX_BPKG_MENU_FLAG_HAS_MENU, 13u},
        {"zhfont",   "org.m6ga.zh_font",         FX_BPKG_MENU_FLAG_HAS_MENU, 4u},
    };
    FxBootMenuCacheEntry ents[23];
    memset(ents, 0, sizeof(ents));
    for (uint32_t i = 0u; i < 23u; ++i) {
        strncpy(ents[i].mod_id, k_m[i].mod, FX_BPKG_MENU_MOD_BYTES - 1u);
        strncpy(ents[i].feature_id, k_m[i].fid, FX_BPKG_MENU_FID_BYTES - 1u);
        ents[i].flags = k_m[i].flags;
        ents[i].place = k_m[i].place;
        ents[i].order = (int32_t)((i + 1u) * 10u);
        if (k_m[i].flags & FX_BPKG_MENU_FLAG_HAS_MENU) {
            snprintf(ents[i].row_id, FX_BPKG_MENU_ROW_BYTES, "%s.gate", k_m[i].mod);
            ents[i].title_zh[0] = (uint16_t)('A' + i);
            ents[i].title_en[0] = (uint16_t)('A' + i);
        }
    }
    uint8_t blob[FX_BPKG_MENU_HEADER_BYTES + 23u * FX_BPKG_MENU_ENTRY_BYTES];
    uint32_t bytes = 0u;
    assert(fx_boot_menu_cache_encode(ents, 23u, blob, (uint32_t)sizeof(blob), &bytes) == FX_OK);
    fx_z63_boot_pkg_menu_cache_set(blob, bytes);
}

static void seed_all_23(void) {
    static const char *const names[23] = {
        "afoverly.wlm","aimodels.wlm","blklvl.wlm","cfgmenu.wlm","dbgbrdg.wlm",
        "desq.wlm","falsecol.wlm","gyroside.wlm","h265q.wlm","nlog_nr.wlm",
        "nrawtier.wlm","opengate.wlm","pairedhd.wlm","photenh.wlm","photopre.wlm",
        "prorctl.wlm","pxshift.wlm","r3d_ne.wlm","rawprec.wlm","rawquali.wlm",
        "videocol.wlm","wavshut.wlm","zhfont.wlm",
    };
    for (uint32_t i = 0u; i < 23u; ++i)
        make_fake_wlm(names[i], (uint8_t)(i + 1u), 4800u + i * 257u);
    seed_menu_cache_23();
}

#define RETIRED ((uint32_t)(sizeof(retired) / sizeof(retired[0])))
static void run_tests(void) {
    for (uint32_t i = 0u; i < 32u; ++i) { g_identity[i] = g_wlm_tpl[24u + i]; g_platform.module_identity[i] = g_identity[i]; }
    reset_fs();
    seed_all_23();

    /* 1. Selector policy uses catalog bit positions, not id_code - 1. */
    uint64_t only_font = cat_bit(Z63_FEATURE_ZH_FONT);
    assert(fx_z63_boot_pkg_should_include("zhfont", 1, only_font) == 1);
    assert(fx_z63_boot_pkg_should_include("blklvl", 1, only_font) == 0);
    assert(fx_z63_boot_pkg_should_include("opengate", 1, only_font) == 0);
    /* Retired: an old card may still carry the plugins and their saved bits. */
    static const char *const retired[] = {"blklvl", "desq", "h265q", "nlog_nr", "opengate", "prorctl", "rawprec"};
    for (uint32_t i = 0u; i < RETIRED; ++i)
        assert(fx_z63_boot_pkg_should_include(retired[i], 1, UINT64_MAX) == 0);
    assert(fx_z63_boot_pkg_should_include("videocol", 1, only_font) == 0);
    assert(fx_z63_boot_pkg_should_include("cfgmenu", 0, 0u) == 1);
    assert(fx_z63_boot_pkg_should_include("zhfont", 0, only_font) == 0);
    assert(fx_z63_boot_pkg_should_include("custommod", 1, 0u) == 1);
    assert(fx_z63_boot_pkg_should_include("falsecol", 1, 0u) == 0); /* excluded when off; kept in FXMC01 cache */
    assert(fx_z63_boot_pkg_should_include("videocol", 1, 0u) == 0);
    assert(fx_z63_boot_pkg_should_include("videocol", 1, cat_bit(Z63_FEATURE_VIDEO_COLOR_LUT)) == 1);

    /* A hidden catalog entry without a provider has no switch the user could turn on: its plugin stays. */
    {
        FxBootMenuCacheEntry one = {.mod_id = "batguard", .feature_id = "org.m6ga.battery_guard"};
        uint8_t blob[FX_BPKG_MENU_HEADER_BYTES + FX_BPKG_MENU_ENTRY_BYTES];
        uint32_t bytes = 0u;
        assert(fx_boot_menu_cache_encode(&one, 1u, blob, (uint32_t)sizeof(blob), &bytes) == FX_OK);
        fx_z63_boot_pkg_menu_cache_set(blob, bytes);
        assert(fx_z63_boot_pkg_should_include("batguard", 1, 0u) == 1);
        assert(fx_z63_boot_pkg_should_include("batguard", 0, 0u) == 0);
        seed_menu_cache_23();
    }
    assert(fx_z63_boot_pkg_should_include("pairedhd", 1, 0u) == 0);

    /* Plugins copied by hand, no menu cache: all stay, or their switches would go. */
    fx_z63_boot_pkg_menu_cache_clear();
    assert(fx_z63_boot_pkg_should_include("photo_tools", 1, 0u) == 1);
    assert(fx_z63_boot_pkg_should_include("custommod", 1, 0u) == 1);
    assert(fx_z63_boot_pkg_should_include("custommod", 0, 0u) == 0);
    assert(fx_z63_boot_pkg_should_include("cfgmenu", 0, 0u) == 1);
    seed_menu_cache_23();

    /* 2. APP_READY guard: zero writes before APP_READY. */
    FxModuleInventory inv = {0};
    FxZ63BootPkgHolder *h = NULL;
    assert(fx_z63_catalog_collect_pkg(&inv, &h) == FX_OK);
    assert(!h);
    fx_modules_destroy(&inv);
    atomic_store(&g_port.fenestra_master_on, 1u);
    g_port.fenestra_adapter.gate.enabled_mask = only_font;
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(g_total_writes == 0u && find_file("BOOTPKG.BIN") == NULL);

    /* 3. First-time generation: zhfont-only (+ always_keep cfgmenu = 2 entries),
     * while FXMC01 menu cache preserves all 23 on-card plugin declarations. */
    atomic_store(&g_port.app_ready, 1u);
    fx_z63_boot_pkg_sync_poll(&g_port);
    FxZ63BootPkgSyncStats ss;
    fx_z63_boot_pkg_sync_stats(&ss);
    assert(ss.status == FX_Z63_BPKG_SYNC_OK);
    assert(ss.peak_bytes < 20480u);
    VFile *bin = find_file("BOOTPKG.BIN");
    assert(bin && !find_file("BOOTPKG.NEW"));
    FxBootPackage parsed;
    assert(fx_boot_package_parse(&parsed, bin->data, bin->len, g_identity) == FX_OK);
    assert(parsed.count == 2u && strcmp(parsed.entries[0].name, "cfgmenu") == 0);
    assert(parsed.source_count == 23u && parsed.selection_mask == only_font);
    uint32_t mc_bytes = 0u, mc_count = 0u;
    const uint8_t *mc_raw = fx_boot_package_menu_data(&parsed, &mc_bytes);
    assert(mc_raw && fx_boot_menu_cache_parse(mc_raw, mc_bytes, 0, 0u, &mc_count) == FX_OK);
    assert(mc_count == 23u);
    uint32_t font_only_bytes = ss.bytes, font_only_writes = ss.writes;
    printf("FONT_ONLY entries=%u menu_cache=%u pkg_bytes=%u writes=%u bytes_written=%u peak=%u\n",
           parsed.count, mc_count, bin->len, font_only_writes, font_only_bytes, ss.peak_bytes);

    /* 4. Unchanged skip: zero writes when selection and card match. */
    uint32_t prev_w = g_total_writes;
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    fx_z63_boot_pkg_sync_stats(&ss);
    assert(ss.status == FX_Z63_BPKG_SYNC_SKIPPED && g_total_writes == prev_w);

    /* 5. Debounce coalesces rapid toggles, then rebuilds all but
     * the retired plugins and preserves .BAK. */
    uint64_t all_mask = UINT64_C(0x1ffffffff);
    g_port.fenestra_adapter.gate.enabled_mask = only_font | cat_bit(Z63_FEATURE_FALSE_COLOR);
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 1000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(g_total_writes == prev_w); /* still debouncing */
    g_port.fenestra_adapter.gate.enabled_mask = all_mask;
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 3500u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    fx_z63_boot_pkg_sync_stats(&ss);
    assert(ss.status == FX_Z63_BPKG_SYNC_OK);
    bin = find_file("BOOTPKG.BIN");
    VFile *bak = find_file("BOOTPKG.BAK");
    assert(bin && bak);
    assert(fx_boot_package_parse(&parsed, bin->data, bin->len, g_identity) == FX_OK);
    uint32_t bin_count = parsed.count;
    assert(bin_count == 23u - RETIRED && strcmp(parsed.entries[0].name, "cfgmenu") == 0);
    assert(fx_boot_package_parse(&parsed, bak->data, bak->len, g_identity) == FX_OK);
    assert(parsed.count == 2u);
    printf("ALL entries=%u pkg_bytes=%u writes=%u bytes_written=%u peak=%u\n",
           bin_count, bin->len, ss.writes, ss.bytes, ss.peak_bytes);

    /* 6. Mid-build abort (simulated power cut/shutdown) preserves live BOOTPKG.BIN and deletes .NEW. */
    uint32_t good_len = bin->len;
    g_port.fenestra_adapter.gate.enabled_mask = only_font;
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 5000u;
    g_writes_this_run = 0u;
    g_abort_on_write_n = 2;
    fx_z63_boot_pkg_sync_poll(&g_port);
    fx_z63_boot_pkg_sync_stats(&ss);
    assert(ss.status == FX_Z63_BPKG_SYNC_ABORTED);
    assert(!find_file("BOOTPKG.NEW"));
    bin = find_file("BOOTPKG.BIN");
    assert(bin && bin->len == good_len);
    g_aborted = 0; g_abort_on_write_n = -1;

    /* 7. Corrupt BOOTPKG.BIN falls back cleanly to valid BOOTPKG.BAK. */
    bin->data[bin->len - 1u] ^= 0x5au;
    put_file("BOOTPKG.NEW", (const uint8_t *)"partial", 7u);
    assert(fx_z63_catalog_collect_pkg(&inv, &h) == FX_OK);
    assert(h != NULL);
    FxZ63BootPkgMeta meta;
    fx_z63_boot_pkg_get_meta(&meta);
    assert(meta.valid == 1u && meta.from_bak == 1u && meta.entry_count == 2u && meta.dir_has_new == 1u);
    fx_z63_boot_pkg_release(h);
    fx_modules_destroy(&inv);

    /* 8. After APP_READY sync cleans up leftover BOOTPKG.NEW and promotes new BOOTPKG.BIN. */
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(!find_file("BOOTPKG.NEW"));
    fx_z63_boot_pkg_sync_stats(&ss);
    assert(ss.status == FX_Z63_BPKG_SYNC_OK);
    assert(fx_z63_catalog_collect_pkg(&inv, &h) == FX_OK && h != NULL);
    fx_z63_boot_pkg_get_meta(&meta);
    assert(meta.valid == 1u && meta.from_bak == 0u && meta.entry_count == 2u);
    fx_z63_boot_pkg_release(h);
    fx_modules_destroy(&inv);

    /* 9. Removing a plugin (.wlm) from the card drops its entry from rebuilt FXMC01. */
    del_file("photopre.wlm");
    g_port.fenestra_adapter.gate.enabled_mask = only_font | cat_bit(Z63_FEATURE_FALSE_COLOR);
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    fx_z63_boot_pkg_sync_stats(&ss);
    assert(ss.status == FX_Z63_BPKG_SYNC_OK);
    bin = find_file("BOOTPKG.BIN");
    assert(fx_boot_package_parse(&parsed, bin->data, bin->len, g_identity) == FX_OK);
    mc_raw = fx_boot_package_menu_data(&parsed, &mc_bytes);
    assert(mc_raw && fx_boot_menu_cache_parse(mc_raw, mc_bytes, 0, 0u, &mc_count) == FX_OK);
    assert(mc_count == 22u);
    assert(!fx_boot_menu_cache_lookup_mod(mc_raw, mc_bytes, "photopre", NULL, NULL));

    /* 10. Same selection, new bytes: a plain notify skips, a refresh rebuilds. */
    VFile *mod = find_file("falsecol.wlm");
    assert(mod && !fx_z63_boot_pkg_sync_waiting());
    fx_z63_boot_pkg_sync_refresh(&g_port);
    assert(fx_z63_boot_pkg_sync_waiting());
    const uint32_t before = g_writes_this_run;
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(!fx_z63_boot_pkg_sync_waiting() && g_writes_this_run > before);
    const uint32_t rebuilt = g_writes_this_run;
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(g_writes_this_run == rebuilt);

    /* After a restart only the package itself tells that it is up to date. Its
     * menu cache is no reason to write it again. */
    fx_z63_boot_pkg_get_meta(&meta);
    assert(meta.valid && (meta.flags & (uint32_t)FX_BPKG_FLAG_MENU_CACHE) != 0u);
    meta.selection_mask = g_port.fenestra_adapter.gate.enabled_mask = only_font;
    fx_z63_boot_pkg_note_meta(&meta);
    fx_z63_boot_pkg_sync_notify(&g_port);
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(!fx_z63_boot_pkg_sync_waiting() && g_writes_this_run == rebuilt);

    /* 11. A package in the folder without plugins must not be found any more. */
    put_file("PLUGINS\\BOOTPKG.BIN", (const uint8_t *)"older", 5u);
    put_file("PLUGINS\\BOOTPKG.BAK", (const uint8_t *)"oldest", 6u);
    fx_z63_boot_pkg_sync_refresh(&g_port);
    g_clock_ms += 5000u;
    fx_z63_boot_pkg_sync_poll(&g_port);
    assert(!find_file("PLUGINS\\BOOTPKG.BIN") && find_file("BOOTPKG.BIN"));
    assert(find_file("PLUGINS\\BOOTPKG.BAK")->len == 5u);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *fp = fopen(argv[1], "rb");
    assert(fp);
    g_wlm_tpl_len = (uint32_t)fread(g_wlm_tpl, 1u, sizeof(g_wlm_tpl), fp);
    fclose(fp);
    assert(g_wlm_tpl_len > 256u);
    run_tests();
    return 0;
}
