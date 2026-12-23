#include "boot_package_sync.h"
#include "fenestra_weak.h"
#include "boot_package_cache.h"
#if !FX_Z63_DEV_DIAG
#define fx_z63_boot_pkg_sync_note(st, w, b, p) ((void)(st), (void)(w), (void)(b), (void)(p))
#endif
#include "sdk.h"
#include "storage_paths.h"
#include "../../card_boot_native.h"
#include "fenestra_boot_package.h"
#include "fenestra_port_card_shim.h"
#include "fenestra_memory.h"
#include "fenestra_services.h"
#include "save_diag.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern int fx_z63_item51_record_busy(void);
extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_remove(const char *);
extern uint32_t fx_z63_pixel_card_rename(const char *, const char *);

#if !defined(__aarch64__)
FX_WEAK_DEF(uint64_t, fx_card_boot_clock_ms, (void *ctx)) { (void)ctx; return 0u; }
FX_WEAK_DEF(int, fx_z63_item51_record_busy, (void)) { return 0; }
#endif

enum {
    SYNC_DEBOUNCE_MS = 3000u,
    SYNC_RETRY_BACKOFF_MS = 10000u,
    SYNC_MAX_RETRIES = 2u,
    SYNC_SCRATCH_BYTES = 4096u,
};

static int str_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    for (uint32_t i = 0u; i < 64u; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static uint64_t feature_bit(uint32_t feature_code) {
    size_t count = 0u;
    const z63_extension_desc_t *cat = z63_feature_catalog(&count);
    if (!cat) return 0u;
    for (size_t i = 0u; i < count && i < 64u; ++i) {
        if (cat[i].id_code != feature_code) continue;
        /* Hidden and without a provider: there is no switch for this plugin. */
        if ((cat[i].flags & Z63_EXT_FLAG_HIDDEN) != 0u && !cat[i].provider) return 0u;
        return UINT64_C(1) << i;
    }
    return 0u;
}

/* Feature-to-module mapping comes from the verified FXMC01 menu cache embedded
 * in BOOTPKG.BIN (built from plugin manifests). No hardcoded mod map lives in
 * the Port, so card short names (e.g. videocol) never drift. Only the PC tools
 * write that cache. A plugin that is not in it stays packed even when it is
 * switched off: its menu entry, and with it the switch, may exist only while it
 * runs. */
int fx_z63_boot_pkg_should_include(const char *id, int master_on, uint64_t enabled_mask) {
    if (!id || !id[0]) return 0;
    uint32_t mbytes = 0u;
    const uint8_t *mraw = fx_z63_boot_pkg_menu_cache_get(&mbytes);
    char feature_id[FX_BPKG_MENU_FID_BYTES] = {0};
    uint32_t mflags = 0u;
    int cached = (mraw && mbytes)
        ? fx_boot_menu_cache_lookup_mod(mraw, mbytes, id, feature_id, &mflags)
        : 0;
    if (cached && (mflags & (uint32_t)FX_BPKG_MENU_FLAG_ALWAYS_KEEP) != 0u)
        return 1;
    /* The settings menu is the way back in: it stays with or without a cache. */
    if (str_eq(id, "cfgmenu")) return 1;
    if (!master_on) return 0;
    if (cached && feature_id[0]) {
        uint32_t code = z63_feature_code_for_manifest_id(feature_id);
        if (code == Z63_FEATURE_RETIRED_30) return 0; /* an old plugin file */
        if (code) {
            uint64_t bit = feature_bit(code);
            if (!bit) return 1;
            return (enabled_mask & bit) != 0u ? 1 : 0;
        }
    }
    return 1; /* uncached or unmapped plugin: safe default is to keep included */
}

static _Atomic uint32_t s_dirty;
static _Atomic uint32_t s_dirty_gen;
static _Atomic uint64_t s_last_notify_ms;
static uint32_t s_built_gen;
static uint32_t s_retries;
static uint64_t s_retry_after_ms;
static uint32_t s_clean_valid;
static uint32_t s_clean_flags;
static uint64_t s_clean_mask;
static uint32_t s_clean_sources;
/* A module file changed on the card: neither fast skip in run_sync may answer. */
static uint32_t s_refresh;

void fx_z63_boot_pkg_sync_notify(const FxZ63PortState *port) {
    (void)port;
    atomic_store_explicit(&s_last_notify_ms, fx_card_boot_clock_ms(0), memory_order_release);
    atomic_fetch_add_explicit(&s_dirty_gen, 1u, memory_order_release);
    atomic_store_explicit(&s_dirty, 1u, memory_order_release);
}

void fx_z63_boot_pkg_sync_refresh(const FxZ63PortState *port) {
    s_refresh = 1u;
    s_retries = 0u;
    s_retry_after_ms = 0u;
    fx_z63_boot_pkg_sync_notify(port);
}

int fx_z63_boot_pkg_sync_waiting(void) {
    return atomic_load_explicit(&s_dirty, memory_order_acquire) && s_retries < SYNC_MAX_RETRIES;
}

static int sync_aborted_for(const FxZ63PortState *port) {
    FX_WEAK_DECL(void, fx_z63_startup_diag, (FxZ63StartupDiag *));
    if (!port) return 1;
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire)) return 1;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_startup_diag)) {
        FxZ63StartupDiag sd;
        fx_z63_startup_diag(&sd);
        if (!sd.bg_done) return 1;
    }
    if (fx_card_port_boot_aborted()) return 1;
    if (!fx_card_port_card_mounted()) return 1;
    if (fx_z63_port_media_removed()) return 1;
    if (atomic_load_explicit(&port->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP) return 1;
    if (fx_z63_item51_record_busy()) return 1;
    return 0;
}

typedef struct {
    char id[FX_MODULE_ID_BYTES];
    char file[FX_MODULE_FILE_BYTES];
    uint8_t disabled;
    uint8_t conflict;
} SyncDirMod;

typedef struct {
    const FxZ63PortState *port;
    uint32_t phase;
    uint32_t count;
    const SyncDirMod *mods; /* selected subset */
    int32_t src_fd;
    int32_t out_fd;
    int32_t ver_fd;
    char new_path[64];
    char bin_path[64];
    char bak_path[64];
} SyncCtx;

static void build_dir_path(uint32_t phase, const char *name, char out[64]) {
    memset(out, 0, 64u);
    if (phase == 0u) {
        static const char pfx[] = FX_Z63_PLUGIN_PREFIX;
        memcpy(out, pfx, sizeof(pfx) - 1u);
        for (uint32_t i = 0u; name[i] && FX_Z63_NAME_OFFSET + i < 63u; ++i)
            out[FX_Z63_NAME_OFFSET + i] = name[i];
    } else {
        static const char pfx[] = FX_Z63_PLUGIN_FALLBACK_PREFIX;
        memcpy(out, pfx, sizeof(pfx) - 1u);
        for (uint32_t i = 0u; name[i] && FX_Z63_FALLBACK_NAME_OFFSET + i < 63u; ++i)
            out[FX_Z63_FALLBACK_NAME_OFFSET + i] = name[i];
    }
}

static int sync_cb_aborted(void *c) {
    return sync_aborted_for(((SyncCtx *)c)->port);
}
static FxResult sync_cb_src_open(void *c, uint32_t i) {
    SyncCtx *s = (SyncCtx *)c;
    char path[64];
    build_dir_path(s->phase, s->mods[i].file, path);
    s->src_fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    return s->src_fd >= 0 ? FX_OK : FX_IO;
}
static FxResult sync_cb_src_read(void *c, uint32_t i, uint8_t *dst, uint32_t want, uint32_t *got) {
    (void)i;
    SyncCtx *s = (SyncCtx *)c;
    *got = 0u;
    if (s->src_fd < 0) return FX_IO;
    uint32_t actual = 0u;
    uint32_t rc = fx_card_boot_read_native(0, s->src_fd, dst, want, &actual);
    if (rc != 0u || actual > want) return FX_IO;
    *got = actual;
    return FX_OK;
}
static FxResult sync_cb_src_close(void *c, uint32_t i) {
    (void)i;
    SyncCtx *s = (SyncCtx *)c;
    if (s->src_fd < 0) return FX_OK;
    uint32_t rc = fx_card_boot_close(0, s->src_fd);
    s->src_fd = -1;
    return rc == 0u ? FX_OK : FX_CLOSE;
}
static FxResult sync_cb_out_open(void *c) {
    SyncCtx *s = (SyncCtx *)c;
    (void)fx_z63_journal_native_remove(s->new_path);
    s->out_fd = fx_z63_journal_native_open(s->new_path, 0x302u, FX_Z63_WRITE_ATTR);
    return s->out_fd >= 0 ? FX_OK : FX_IO;
}
static FxResult sync_cb_out_write(void *c, const uint8_t *src, uint32_t len) {
    SyncCtx *s = (SyncCtx *)c;
    if (s->out_fd < 0) return FX_IO;
    uint32_t done = 0u;
    while (done < len) {
        if (sync_aborted_for(s->port)) return FX_INTERRUPTED;
        uint32_t wrote = 0u;
        uint32_t rc = fx_z63_journal_native_write(s->out_fd, src + done, len - done, &wrote, 0);
        if (rc != 0u || wrote == 0u || wrote > len - done) return FX_IO;
        done += wrote;
    }
    return FX_OK;
}
static FxResult sync_cb_out_close(void *c) {
    SyncCtx *s = (SyncCtx *)c;
    if (s->out_fd < 0) return FX_OK;
    uint32_t rc = fx_card_boot_close(0, s->out_fd);
    s->out_fd = -1;
    return rc == 0u ? FX_OK : FX_CLOSE;
}
static FxResult sync_cb_ver_open(void *c) {
    SyncCtx *s = (SyncCtx *)c;
    s->ver_fd = fx_card_boot_open(0, s->new_path, FX_TEXT_READ);
    return s->ver_fd >= 0 ? FX_OK : FX_IO;
}
static FxResult sync_cb_ver_read(void *c, uint8_t *dst, uint32_t want, uint32_t *got) {
    SyncCtx *s = (SyncCtx *)c;
    *got = 0u;
    if (s->ver_fd < 0) return FX_IO;
    uint32_t actual = 0u;
    uint32_t rc = fx_card_boot_read_native(0, s->ver_fd, dst, want, &actual);
    if (rc != 0u || actual > want) return FX_IO;
    *got = actual;
    return FX_OK;
}
static FxResult sync_cb_ver_close(void *c) {
    SyncCtx *s = (SyncCtx *)c;
    if (s->ver_fd < 0) return FX_OK;
    uint32_t rc = fx_card_boot_close(0, s->ver_fd);
    s->ver_fd = -1;
    return rc == 0u ? FX_OK : FX_CLOSE;
}

static int priority_rank(const char *id) {
    if (str_eq(id, "rawprec") || str_eq(id, "raw_precapture")) return 0;
    if (str_eq(id, "cfgmenu")) return 1;
    if (str_eq(id, "dbgbrdg") || str_eq(id, "debug_bridge")) return 2;
    return 10;
}

static int mod_less(const SyncDirMod *a, const SyncDirMod *b) {
    int ra = priority_rank(a->id), rb = priority_rank(b->id);
    if (ra != rb) return ra < rb;
    for (uint32_t i = 0u; i < FX_MODULE_ID_BYTES; ++i) {
        if (a->id[i] != b->id[i]) return (uint8_t)a->id[i] < (uint8_t)b->id[i];
        if (!a->id[i]) break;
    }
    return 0;
}

static FxResult enumerate_mods(uint32_t phase, SyncDirMod *mods, uint32_t cap,
                               uint32_t *total_out, uint32_t *enabled_out, int *has_bin_out) {
    *total_out = 0u;
    *enabled_out = 0u;
    *has_bin_out = 0;
    const char *dir = (phase == 0u) ? FX_Z63_PLUGIN_DIR : FX_Z63_PLUGIN_FALLBACK_DIR;
    int32_t dfd = -1;
    if (fx_z63_directory_open(dir, &dfd) != 0u || dfd < 0) return FX_IO;
    uint32_t count = 0u;
    FxResult res = FX_OK;
    for (uint32_t attempt = 0u; attempt < 65536u; ++attempt) {
        uint8_t raw[0x220] __attribute__((aligned(8))) = {0};
        uint32_t st = fx_z63_directory_next(dfd, raw);
        if (st == UINT32_C(0x80000030)) break;
        if (st != 0u) { res = FX_IO; break; }
        fx_port_translate_module_dirent(raw);
        uint8_t attr = raw[0x20e];
        if (attr & 0x18u) continue;
        char name[FX_MODULE_FILE_BYTES] = {0};
        int long_name = raw[14] || raw[15];
        uint32_t limit = long_name ? sizeof(name) : 13u;
        uint32_t n = 0u;
        for (uint32_t i = 0u; i < limit; ++i) {
            uint32_t ch = long_name ? ((uint32_t)raw[14u + 2u * i] | ((uint32_t)raw[15u + 2u * i] << 8)) : raw[i];
            if (!ch) break;
            if (ch > 127u) { n = 0u; break; }
            name[n++] = fx_port_ascii_lower((char)ch);
        }
        if (!n || (name[0] == '.' && name[1] == '_')) continue;
        if (str_eq(name, "bootpkg.bin")) { *has_bin_out = 1; continue; }
        uint32_t disabled = (n > 9u && !memcmp(name + n - 9u, ".disabled", 9u));
        uint32_t end = n - (disabled ? 9u : 0u);
        if (end < 5u || memcmp(name + end - 4u, ".wlm", 4u)) continue;
        if (!fx_service_name(name, FX_MODULE_FILE_BYTES, 1)) continue;
        uint32_t id_len = end - 4u;
        if (id_len >= FX_MODULE_ID_BYTES) continue;
        char id[FX_MODULE_ID_BYTES] = {0};
        memcpy(id, name, id_len);
        if (!fx_service_name(id, FX_MODULE_ID_BYTES, 0)) continue;
        int dup = 0;
        for (uint32_t i = 0u; i < count; ++i) {
            if (!memcmp(mods[i].id, id, FX_MODULE_ID_BYTES)) {
                mods[i].conflict = 1u;
                dup = 1;
                break;
            }
        }
        if (dup) continue;
        if (count >= cap) { res = FX_BUDGET; break; }
        SyncDirMod *m = &mods[count++];
        memset(m, 0, sizeof(*m));
        memcpy(m->id, id, sizeof(m->id));
        memcpy(m->file, name, sizeof(m->file));
        m->disabled = (uint8_t)(disabled ? 1u : 0u);
    }
    (void)fx_z63_directory_close(dfd);
    if (res != FX_OK) return res;
    uint32_t en = 0u;
    for (uint32_t i = 0u; i < count; ++i)
        if (!mods[i].disabled && !mods[i].conflict) ++en;
    *total_out = count;
    *enabled_out = en;
    return FX_OK;
}

/* The boot path looks in both plugin folders, and the PC tools may have put a
 * package into the one that holds no plugins. Found first, it would keep
 * starting its old plugins whatever is written here. It stays as a .BAK that
 * nothing reads. */
static void retire_other_package(uint32_t phase) {
    char bin[64], bak[64];
    build_dir_path(phase ? 0u : 1u, "BOOTPKG.BIN", bin);
    const int32_t fd = fx_card_boot_open(0, bin, FX_TEXT_READ);
    if (fd < 0) return;
    if (fx_card_boot_close(0, fd) != 0u) return;
    build_dir_path(phase ? 0u : 1u, "BOOTPKG.BAK", bak);
    (void)fx_z63_journal_native_remove(bak);
    (void)fx_z63_pixel_card_rename(bin, bak);
}

static void run_sync(FxZ63PortState *port) {
    if (sync_aborted_for(port)) return;
    FxZ63BootPkgMeta meta;
    fx_z63_boot_pkg_get_meta(&meta);
    const int master_on = atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire) != 0;
    const uint64_t enabled_mask = port->fenestra_adapter.gate.enabled_mask;
    const uint32_t want_flags = (uint32_t)FX_BPKG_FLAG_SELECTION |
                                (master_on ? 0u : (uint32_t)FX_BPKG_FLAG_MASTER_OFF);
    const uint32_t gen = atomic_load_explicit(&s_dirty_gen, memory_order_acquire);

    /* Remove any orphaned temp file from an interrupted prior write. */
    if (meta.dir_has_new) {
        char new_p[64];
        build_dir_path(meta.dir_phase, "BOOTPKG.NEW", new_p);
        (void)fx_z63_journal_native_remove(new_p);
        meta.dir_has_new = 0u;
        fx_z63_boot_pkg_note_meta(&meta);
    }

    /* Fast skip when already synchronized to this exact selection and module count. */
    if (!s_refresh && s_clean_valid && s_clean_flags == want_flags && s_clean_mask == enabled_mask &&
        s_clean_sources == meta.dir_mod_count) {
        s_built_gen = gen;
        atomic_store_explicit(&s_dirty, 0u, memory_order_release);
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_SKIPPED, 0u, 0u, 0u);
        return;
    }
    if (!s_refresh && meta.valid && !meta.from_bak &&
        (meta.flags & (uint32_t)FX_BPKG_FLAG_SELECTION) != 0u &&
        (meta.flags & ~(uint32_t)FX_BPKG_FLAG_MENU_CACHE) == want_flags && meta.selection_mask == enabled_mask &&
        meta.source_count == meta.dir_mod_count && meta.dir_mod_count > 0u) {
        s_clean_valid = 1u;
        s_clean_flags = want_flags;
        s_clean_mask = enabled_mask;
        s_clean_sources = meta.dir_mod_count;
        s_built_gen = gen;
        atomic_store_explicit(&s_dirty, 0u, memory_order_release);
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_SKIPPED, 0u, 0u, 0u);
        return;
    }

    fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_BUILDING, 0u, 0u, 0u);

    /* Allocate small temporary working buffers (released before returning). */
    const uint32_t mods_bytes = (uint32_t)(FX_BPKG_MAX_ENTRIES * sizeof(SyncDirMod));
    const uint32_t entries_bytes = (uint32_t)(FX_BPKG_MAX_ENTRIES * sizeof(FxBootPackageEntry));
    const uint32_t inputs_bytes = (uint32_t)(FX_BPKG_MAX_ENTRIES * sizeof(FxBootPackageInput));
    const uint32_t temp_total = mods_bytes + entries_bytes + inputs_bytes + SYNC_SCRATCH_BYTES;
    uint8_t *temp = fx_card_boot_allocate(0, temp_total);
    if (!temp) {
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_ERROR, 0u, 0u, 0u);
        s_retry_after_ms = fx_card_boot_clock_ms(0) + SYNC_RETRY_BACKOFF_MS;
        ++s_retries;
        return;
    }
    SyncDirMod *all_mods = (SyncDirMod *)temp;
    FxBootPackageEntry *entries = (FxBootPackageEntry *)(temp + mods_bytes);
    FxBootPackageInput *inputs = (FxBootPackageInput *)(temp + mods_bytes + entries_bytes);
    uint8_t *scratch = temp + mods_bytes + entries_bytes + inputs_bytes;

    uint32_t total_mods = 0u, enabled_mods = 0u;
    int has_bin = 0;
    FxResult r = enumerate_mods(meta.dir_phase, all_mods, FX_BPKG_MAX_ENTRIES,
                                &total_mods, &enabled_mods, &has_bin);
    if (r != FX_OK || enabled_mods == 0u) {
        fx_card_boot_release(0, temp);
        fx_z63_boot_pkg_sync_note(enabled_mods == 0u ? FX_Z63_BPKG_SYNC_SKIPPED : FX_Z63_BPKG_SYNC_ERROR,
                                  0u, 0u, temp_total);
        if (enabled_mods == 0u) { s_built_gen = gen; atomic_store_explicit(&s_dirty, 0u, memory_order_release); }
        else { s_retry_after_ms = fx_card_boot_clock_ms(0) + SYNC_RETRY_BACKOFF_MS; ++s_retries; }
        return;
    }

    /* Filter enabled plugins matching (master_on, enabled_mask) and sort priority first.
     * Preserve FXMC01 menu-cache entries for every enabled .wlm still on card
     * (including plugins excluded from this package because they are OFF), and
     * drop entries for plugins removed from the card. */
    uint32_t prev_mbytes = 0u;
    const uint8_t *prev_mraw = fx_z63_boot_pkg_menu_cache_get(&prev_mbytes);
    uint8_t *menu_blob = 0;
    uint32_t menu_blob_bytes = 0u;
    if (prev_mraw && prev_mbytes >= FX_BPKG_MENU_HEADER_BYTES) {
        uint32_t pcount = 0u;
        if (fx_boot_menu_cache_parse(prev_mraw, prev_mbytes, 0, 0u, &pcount) == FX_OK && pcount > 0u) {
            uint32_t eb = pcount * (uint32_t)sizeof(FxBootMenuCacheEntry);
            FxBootMenuCacheEntry *pent = (FxBootMenuCacheEntry *)fx_card_boot_allocate(0, eb);
            FxBootMenuCacheEntry *kept = (FxBootMenuCacheEntry *)fx_card_boot_allocate(0, eb);
            if (pent && kept &&
                fx_boot_menu_cache_parse(prev_mraw, prev_mbytes, pent, pcount, &pcount) == FX_OK) {
                uint32_t kn = 0u;
                for (uint32_t i = 0u; i < pcount; ++i) {
                    int on_card = 0;
                    for (uint32_t j = 0u; j < total_mods; ++j) {
                        if (!all_mods[j].disabled && !all_mods[j].conflict &&
                            str_eq(all_mods[j].id, pent[i].mod_id)) {
                            on_card = 1;
                            break;
                        }
                    }
                    if (!on_card) continue;
                    kept[kn] = pent[i];
                    /* Refresh title/help from a live plugin row matching row_id if loaded. */
                    if ((kept[kn].flags & (uint32_t)FX_BPKG_MENU_FLAG_HAS_MENU) != 0u &&
                        kept[kn].row_id[0]) {
                        for (uint32_t s = 0u; s < Z63_MENU2_ROWS; ++s) {
                            const FxZ63Menu2Slot *sl = &port->menu2.slots[s];
                            if (sl->in_use && sl->owner != 0u && str_eq(sl->id, kept[kn].row_id)) {
                                kept[kn].place = sl->place;
                                kept[kn].order = (int32_t)sl->order;
                                memcpy(kept[kn].title_zh, sl->title[0], sizeof(kept[kn].title_zh));
                                memcpy(kept[kn].title_en, sl->title[1], sizeof(kept[kn].title_en));
                                memcpy(kept[kn].help_zh, sl->help[0], sizeof(kept[kn].help_zh));
                                memcpy(kept[kn].help_en, sl->help[1], sizeof(kept[kn].help_en));
                                break;
                            }
                        }
                    }
                    ++kn;
                }
                if (kn > 0u) {
                    uint32_t cap = FX_BPKG_MENU_HEADER_BYTES + kn * FX_BPKG_MENU_ENTRY_BYTES;
                    menu_blob = (uint8_t *)fx_card_boot_allocate(0, cap);
                    if (menu_blob &&
                        fx_boot_menu_cache_encode(kept, kn, menu_blob, cap, &menu_blob_bytes) != FX_OK) {
                        fx_card_boot_release(0, menu_blob);
                        menu_blob = 0;
                        menu_blob_bytes = 0u;
                    }
                }
            }
            if (pent) fx_card_boot_release(0, pent);
            if (kept) fx_card_boot_release(0, kept);
        }
    }

    uint32_t sel_count = 0u;
    for (uint32_t i = 0u; i < total_mods; ++i) {
        if (all_mods[i].disabled || all_mods[i].conflict) continue;
        if (!fx_z63_boot_pkg_should_include(all_mods[i].id, master_on, enabled_mask)) continue;
        all_mods[sel_count++] = all_mods[i];
    }
    if (sel_count == 0u) {
        if (menu_blob) fx_card_boot_release(0, menu_blob);
        fx_card_boot_release(0, temp);
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_SKIPPED, 0u, 0u, temp_total);
        s_built_gen = gen;
        atomic_store_explicit(&s_dirty, 0u, memory_order_release);
        return;
    }
    for (uint32_t i = 1u; i < sel_count; ++i) {
        SyncDirMod key = all_mods[i];
        uint32_t j = i;
        while (j > 0u && mod_less(&key, &all_mods[j - 1u])) {
            all_mods[j] = all_mods[j - 1u];
            --j;
        }
        all_mods[j] = key;
    }
    for (uint32_t i = 0u; i < sel_count; ++i) {
        inputs[i].name = all_mods[i].id;
        inputs[i].flags = 0u;
        inputs[i].mtime_kind = FX_BPKG_MTIME_NONE;
        inputs[i].mtime = 0u;
    }

    SyncCtx ctx = {.port = port, .phase = meta.dir_phase, .count = sel_count,
                   .mods = all_mods, .src_fd = -1, .out_fd = -1, .ver_fd = -1};
    build_dir_path(meta.dir_phase, "BOOTPKG.NEW", ctx.new_path);
    build_dir_path(meta.dir_phase, "BOOTPKG.BIN", ctx.bin_path);
    build_dir_path(meta.dir_phase, "BOOTPKG.BAK", ctx.bak_path);

    const uint8_t *identity = fx_z63_sdk_platform()->module_identity;
    FxBootPackageBuildOps ops = {
        &ctx, sync_cb_aborted, sync_cb_src_open, sync_cb_src_read, sync_cb_src_close,
        sync_cb_out_open, sync_cb_out_write, sync_cb_out_close,
        sync_cb_ver_open, sync_cb_ver_read, sync_cb_ver_close,
    };
    FxBootPackageBuildStats st = {0};
    uint32_t build_flags = want_flags | (menu_blob ? (uint32_t)FX_BPKG_FLAG_MENU_CACHE : 0u);
    r = fx_boot_package_build_streaming_ex(inputs, sel_count, identity,
                                           build_flags, enabled_mask, enabled_mods,
                                           menu_blob, menu_blob_bytes,
                                           &ops, entries, scratch, SYNC_SCRATCH_BYTES, &st);
    if (r != FX_OK) {
        (void)fx_z63_journal_native_remove(ctx.new_path);
        if (menu_blob) fx_card_boot_release(0, menu_blob);
        fx_card_boot_release(0, temp);
        if (r == FX_INTERRUPTED || sync_aborted_for(port)) {
            fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_ABORTED, st.write_calls, st.bytes_written, temp_total);
        } else {
            fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_ERROR, st.write_calls, st.bytes_written, temp_total);
            s_retry_after_ms = fx_card_boot_clock_ms(0) + SYNC_RETRY_BACKOFF_MS;
            ++s_retries;
        }
        return;
    }

    /* Skip atomic swap if the newly built digest already equals the live package. */
    if (meta.valid && !meta.from_bak &&
        meta.flags == build_flags && meta.selection_mask == enabled_mask &&
        meta.source_count == enabled_mods && meta.entry_count == sel_count &&
        !memcmp(meta.digest, st.digest, 32u)) {
        (void)fx_z63_journal_native_remove(ctx.new_path);
        retire_other_package(ctx.phase);
        if (menu_blob) fx_card_boot_release(0, menu_blob);
        fx_card_boot_release(0, temp);
        s_clean_valid = 1u;
        s_clean_flags = want_flags;
        s_clean_mask = enabled_mask;
        s_clean_sources = enabled_mods;
        s_built_gen = gen;
        s_refresh = 0u;
        atomic_store_explicit(&s_dirty, 0u, memory_order_release);
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_SKIPPED, st.write_calls, st.bytes_written, temp_total);
        return;
    }

    /* Final abort check before atomic swap. */
    if (sync_aborted_for(port)) {
        (void)fx_z63_journal_native_remove(ctx.new_path);
        if (menu_blob) fx_card_boot_release(0, menu_blob);
        fx_card_boot_release(0, temp);
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_ABORTED, st.write_calls, st.bytes_written, temp_total);
        return;
    }

    /* Atomic swap: remove old .BAK -> rename .BIN to .BAK -> rename .NEW to .BIN. */
    (void)fx_z63_journal_native_remove(ctx.bak_path);
    int moved_old = 0;
    if (has_bin) {
        if (fx_z63_pixel_card_rename(ctx.bin_path, ctx.bak_path) != 0u) {
            (void)fx_z63_journal_native_remove(ctx.new_path);
            if (menu_blob) fx_card_boot_release(0, menu_blob);
            fx_card_boot_release(0, temp);
            fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_ERROR, st.write_calls, st.bytes_written, temp_total);
            s_retry_after_ms = fx_card_boot_clock_ms(0) + SYNC_RETRY_BACKOFF_MS;
            ++s_retries;
            return;
        }
        moved_old = 1;
    }
    if (fx_z63_pixel_card_rename(ctx.new_path, ctx.bin_path) != 0u) {
        if (moved_old) (void)fx_z63_pixel_card_rename(ctx.bak_path, ctx.bin_path);
        (void)fx_z63_journal_native_remove(ctx.new_path);
        if (menu_blob) fx_card_boot_release(0, menu_blob);
        fx_card_boot_release(0, temp);
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_ERROR, st.write_calls, st.bytes_written, temp_total);
        s_retry_after_ms = fx_card_boot_clock_ms(0) + SYNC_RETRY_BACKOFF_MS;
        ++s_retries;
        return;
    }

    retire_other_package(ctx.phase);

    if (menu_blob) {
        fx_z63_boot_pkg_menu_cache_set(menu_blob, menu_blob_bytes);
        fx_card_boot_release(0, menu_blob);
    }

    meta.valid = 1u;
    meta.from_bak = 0u;
    meta.flags = build_flags;
    meta.selection_mask = enabled_mask;
    meta.source_count = enabled_mods;
    meta.entry_count = sel_count;
    meta.bytes = st.total_bytes;
    meta.dir_mod_count = enabled_mods;
    meta.dir_has_new = 0u;
    meta.dir_has_bak = moved_old ? 1u : 0u;
    memcpy(meta.digest, st.digest, 32u);
    fx_z63_boot_pkg_note_meta(&meta);

    s_clean_valid = 1u;
    s_clean_flags = want_flags;
    s_clean_mask = enabled_mask;
    s_clean_sources = enabled_mods;
    s_built_gen = gen;
    s_retries = 0u;
    s_refresh = 0u;
    atomic_store_explicit(&s_dirty, 0u, memory_order_release);
    fx_card_boot_release(0, temp);
    fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_OK, st.write_calls, st.bytes_written, temp_total);
    atomic_fetch_or_explicit(&port->boot_files_pending, 1u, memory_order_release);
}

void fx_z63_boot_pkg_sync_poll(FxZ63PortState *port) {
    if (!port || !atomic_load_explicit(&s_dirty, memory_order_acquire)) return;
    if (sync_aborted_for(port)) return;
    if (s_retries >= SYNC_MAX_RETRIES) return;
    uint64_t now = fx_card_boot_clock_ms(0);
    if (now < s_retry_after_ms) return;
    uint64_t last = atomic_load_explicit(&s_last_notify_ms, memory_order_acquire);
    if (now < last + SYNC_DEBOUNCE_MS) {
        fx_z63_boot_pkg_sync_note(FX_Z63_BPKG_SYNC_PENDING, 0u, 0u, 0u);
        return;
    }
    if (atomic_load_explicit(&s_dirty_gen, memory_order_acquire) == s_built_gen && s_clean_valid) {
        atomic_store_explicit(&s_dirty, 0u, memory_order_release);
        return;
    }
    run_sync(port);
}
