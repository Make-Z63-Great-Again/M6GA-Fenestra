#include "storage_paths.h"
#include "fenestra_weak.h"
#include "catalog.h"
#include "sdk.h"
#include "../../card_boot_native.h"
#include "fenestra_port_card_shim.h"
#include "fenestra_services.h"
#include "fenestra_memory.h"
#include "port.h"
#include "fenestra_sha256.h"
#if !FX_Z63_DEV_DIAG
#define fx_z63_boot_pkg_note_status(st, b) ((void)(st), (void)(b))
#define fx_z63_boot_pkg_note_dirent(r) ((void)(r))
#endif
FX_WEAK_DECL(void, z63_menu2_prune_missing, (FxZ63PortState *port,
                                    const char (*present_ids)[FX_BPKG_MENU_MOD_BYTES],
                                    uint32_t present_count));
#ifdef FX_HOT_RESUME
#include "hot_resume.h"
#endif

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);

typedef struct {
    char name[FX_MODULE_FILE_BYTES];
    char id[FX_MODULE_ID_BYTES];
    uint64_t bytes;
    uint64_t mtime;
    uint8_t disabled;
    uint8_t conflict;
} DirModEntry;

enum { DIR_MOD_LIMIT = FX_BPKG_MAX_ENTRIES };

typedef struct {
    int32_t directory;
    int uncertain;
    int phase;
    uint32_t entries_seen;
    uint32_t mod_count;
    DirModEntry mods[DIR_MOD_LIMIT];
    int has_pkg;
    char pkg_name[FX_MODULE_FILE_BYTES];
    uint64_t pkg_bytes;
    int has_bak;
    uint64_t bak_bytes;
    int has_new;
} Catalog;

static _Atomic int s_uses_fallback;
static _Atomic int s_dir_known;
static _Atomic int s_needs_dir_verify;
static uint32_t s_direct_phase;

enum { FX_Z63_BPKG_DIRECT_CAP = 262144u }; /* 256 KiB single-call read buffer */

static uint32_t read_pkg_chunk(int32_t fd, void *dst, uint32_t bytes, uint32_t *actual) {
#if defined(__aarch64__) && defined(FX_CARD_PORT_INPUTS)
    return fx_card_boot_read_large(0, fd, dst, bytes, actual);
#else
    return fx_card_boot_read_native(0, fd, dst, bytes, actual);
#endif
}

int fx_z63_catalog_needs_dir_verify(void) {
    return atomic_load_explicit(&s_needs_dir_verify, memory_order_acquire);
}

int fx_z63_catalog_uses_fallback(void) {
    return atomic_load_explicit(&s_uses_fallback, memory_order_acquire);
}

int fx_z63_catalog_known(void) {
    return atomic_load_explicit(&s_dir_known, memory_order_acquire);
}

static void mark(uint32_t value) {
    FxZ63PortState *state = fx_z63_port_state();
    if (state) atomic_store_explicit(&state->maintenance_ticks, value, memory_order_release);
}

static uint32_t read_u32(const uint8_t *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static uint64_t read_u64(const uint8_t *data) {
    return (uint64_t)read_u32(data) | (uint64_t)read_u32(data + 4u) << 32;
}

static int eq_ascii_ci(const char *a, const char *b) {
    for (uint32_t i = 0u; i < 64u; ++i) {
        char ca = fx_port_ascii_lower(a[i]);
        char cb = fx_port_ascii_lower(b[i]);
        if (ca != cb) return 0;
        if (!ca) return 1;
    }
    return 0;
}

static FxResult open_dir_path(Catalog *catalog, const char *dir_path) {
    mark(0x200u);
    uint32_t status = fx_z63_directory_open(dir_path, &catalog->directory);
    mark(0x201u | ((uint32_t)catalog->directory << 16));
    if (status && catalog->directory >= 0) {
        catalog->uncertain = 1;
        return FX_CLOSE;
    }
    if (status == UINT32_C(0x80000010)) return FX_EMPTY;
    return status || catalog->directory < 0 ? FX_IO : FX_OK;
}

static FxResult open_directory(Catalog *catalog) {
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    catalog->phase = 0;
    catalog->entries_seen = 0u;
    FxResult r = open_dir_path(catalog, FX_Z63_PLUGIN_DIR);
    if (r == FX_OK || r == FX_CLOSE || r == FX_INTERRUPTED) {
        if (r == FX_OK) {
            atomic_store_explicit(&s_uses_fallback, 0, memory_order_release);
            atomic_store_explicit(&s_dir_known, 1, memory_order_release);
        }
        return r;
    }
    catalog->phase = 1;
    catalog->directory = -1;
    r = open_dir_path(catalog, FX_Z63_PLUGIN_FALLBACK_DIR);
    if (r == FX_OK) {
        atomic_store_explicit(&s_uses_fallback, 1, memory_order_release);
        atomic_store_explicit(&s_dir_known, 1, memory_order_release);
    }
    return r;
}

static FxResult next_directory(Catalog *catalog, FxModuleDirectoryEntry *entry, uint64_t *mtime_out,
                               uint8_t raw_mt[8]) {
    if (mtime_out) *mtime_out = 0u;
    if (raw_mt) memset(raw_mt, 0, 8u);
    if (catalog->uncertain) return FX_CLOSE;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    uint8_t raw[0x220] __attribute__((aligned(8))) = {0};
    mark(0x210u);
    uint32_t status = fx_z63_directory_next(catalog->directory, raw);
    mark(0x211u | (status & 0x00ffffffu));
    if (status == UINT32_C(0x80000030)) {
        if (catalog->phase == 0 && catalog->entries_seen == 0u) {
            if (fx_z63_directory_close(catalog->directory)) {
                catalog->uncertain = 1;
                return FX_CLOSE;
            }
            catalog->phase = 1;
            catalog->directory = -1;
            FxResult fr = open_dir_path(catalog, FX_Z63_PLUGIN_FALLBACK_DIR);
            if (fr != FX_OK) return fr;
            atomic_store_explicit(&s_uses_fallback, 1, memory_order_release);
            atomic_store_explicit(&s_dir_known, 1, memory_order_release);
            mark(0x210u);
            status = fx_z63_directory_next(catalog->directory, raw);
            mark(0x211u | (status & 0x00ffffffu));
            if (status == UINT32_C(0x80000030)) return FX_EMPTY;
            if (status) return FX_IO;
        } else {
            return FX_EMPTY;
        }
    }
    if (status) return FX_IO;
    ++catalog->entries_seen;
    fx_port_translate_module_dirent(raw);
    entry->attributes = raw[0x20e];
    if (raw_mt) memcpy(raw_mt, raw + 0x210u, 8u);
    if (mtime_out) *mtime_out = read_u64(raw + 0x210u);
    entry->bytes = read_u64(raw + 0x218u);
    int long_name = raw[14] || raw[15];
    uint32_t limit = long_name ? sizeof(entry->name) : 13u;
    for (uint32_t i = 0; i < limit; ++i) {
        uint32_t ch = long_name ? (uint32_t)raw[14u + 2u * i] | (uint32_t)raw[15u + 2u * i] << 8 : raw[i];
        if (!ch) return FX_OK;
        if (ch > 127u) break;
        entry->name[i] = fx_port_ascii_lower((char)ch);
    }
    entry->name[0] = 0;
    return FX_OK;
}

static FxResult close_directory(Catalog *catalog) {
    if (catalog->directory < 0) return FX_OK;
    if (fx_z63_directory_close(catalog->directory)) catalog->uncertain = 1;
    catalog->directory = -1;
    return catalog->uncertain ? FX_CLOSE : FX_OK;
}

static void build_path(const Catalog *catalog, const char *name, char out[64]) {
    memset(out, 0, 64u);
    if (catalog->phase == 0) {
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

static FxResult read_file_prefix(Catalog *catalog, const char *name, uint8_t *out,
                                 uint32_t capacity, uint32_t *bytes) {
    *bytes = 0u;
    if (catalog->uncertain) return FX_CLOSE;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_service_name(name, 32u, 1)) return FX_ARGUMENT;
    mark(0x220u);
    char path[64];
    build_path(catalog, name, path);
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0 && catalog->phase == 0) {
        char fallback[64] = FX_Z63_PLUGIN_FALLBACK_PREFIX;
        for (uint32_t i = 0u; name[i] && FX_Z63_FALLBACK_NAME_OFFSET + i < 63u; ++i)
            fallback[FX_Z63_FALLBACK_NAME_OFFSET + i] = name[i];
        fd = fx_card_boot_open(0, fallback, FX_TEXT_READ);
    }
    mark(0x221u | ((uint32_t)fd << 16));
    if (fd < 0) return FX_IO;
    FxResult result = FX_OK;
    for (uint32_t calls = 0u; *bytes < capacity; ++calls) {
        if (calls == FX_READ_CALL_LIMIT) {
            result = FX_BUDGET;
            break;
        }
        uint32_t chunk = capacity - *bytes, actual = 0u;
        if (chunk > 65536u) chunk = 65536u;
        if (fx_card_port_boot_aborted()) {
            result = FX_INTERRUPTED;
            break;
        }
        if (fx_card_boot_read_native(0, fd, out + *bytes, chunk, &actual) || actual > chunk) {
            result = FX_IO;
            break;
        }
        *bytes += actual;
        if (!actual) break;
    }
    if (fx_card_boot_close(0, fd)) {
        catalog->uncertain = 1;
        return FX_CLOSE;
    }
    return result;
}

static FxResult enumerate_all(Catalog *catalog, int *overflow_out) {
    *overflow_out = 0;
    FxResult r = open_directory(catalog);
    if (r == FX_EMPTY) return FX_OK;
    if (r != FX_OK) return r;
    for (uint32_t attempt = 0u; attempt < 65536u; ++attempt) {
        FxModuleDirectoryEntry item = {0};
        uint64_t mtime = 0u;
        uint8_t raw_mt[8] = {0};
        r = next_directory(catalog, &item, &mtime, raw_mt);
        if (r == FX_EMPTY) {
            r = FX_OK;
            break;
        }
        if (r != FX_OK) break;
        if ((item.attributes & 0x18u) || !item.name[0] || (item.name[0] == '.' && item.name[1] == '_'))
            continue;
        if (!catalog->has_pkg && eq_ascii_ci(item.name, "bootpkg.bin")) {
            catalog->has_pkg = 1;
            catalog->pkg_bytes = item.bytes;
            memcpy(catalog->pkg_name, "BOOTPKG.BIN", sizeof("BOOTPKG.BIN"));
            continue;
        }
        if (!catalog->has_bak && eq_ascii_ci(item.name, "bootpkg.bak")) {
            catalog->has_bak = 1;
            catalog->bak_bytes = item.bytes;
            continue;
        }
        if (eq_ascii_ci(item.name, "bootpkg.new")) {
            catalog->has_new = 1;
            continue;
        }
        uint32_t n = 0u;
        while (n < FX_MODULE_FILE_BYTES && item.name[n]) ++n;
        uint32_t disabled = n > 9u && !memcmp(item.name + n - 9u, ".disabled", 9u);
        uint32_t end = n - (disabled ? 9u : 0u);
        if (end < 5u || memcmp(item.name + end - 4u, ".wlm", 4u)) continue;
        if (!fx_service_name(item.name, FX_MODULE_FILE_BYTES, 1)) continue;
        uint32_t id_bytes = end - 4u;
        if (id_bytes >= FX_MODULE_ID_BYTES) continue;
        char id[FX_MODULE_ID_BYTES] = {0};
        memcpy(id, item.name, id_bytes);
        if (!fx_service_name(id, FX_MODULE_ID_BYTES, 0)) continue;
        if (!disabled) fx_z63_boot_pkg_note_dirent(raw_mt);
        int dup = 0;
        for (uint32_t i = 0u; i < catalog->mod_count; ++i) {
            if (!memcmp(catalog->mods[i].id, id, FX_MODULE_ID_BYTES)) {
                catalog->mods[i].conflict = 1u;
                dup = 1;
                break;
            }
        }
        if (dup) continue;
        if (catalog->mod_count >= DIR_MOD_LIMIT) {
            *overflow_out = 1;
            continue;
        }
        DirModEntry *e = &catalog->mods[catalog->mod_count++];
        memset(e, 0, sizeof(*e));
        memcpy(e->name, item.name, sizeof(e->name));
        memcpy(e->id, id, sizeof(e->id));
        e->bytes = item.bytes;
        e->mtime = mtime;
        e->disabled = (uint8_t)(disabled ? 1u : 0u);
    }
    FxResult cr = close_directory(catalog);
    return r != FX_OK ? r : cr;
}

/* Adds one package entry; head holds its first bytes. Entries this Port cannot
 * run are skipped. */
static FxResult inventory_add(FxModuleInventory *found, const FxBootPackageEntry *pe,
                              const uint8_t *head, const Catalog *catalog,
                              const uint8_t identity[32]) {
    if (pe->bytes <= FX_MODULE_HEADER || pe->bytes > FX_NATIVE_MODULE_PACKAGE_LIMIT) return FX_OK;
    FxModule module;
    uint32_t hlen = pe->bytes < FX_MODULE_HEADER_MAX ? pe->bytes : FX_MODULE_HEADER_MAX;
    if (fx_module_preflight_metadata(head, hlen, pe->bytes, identity, FX_Z63_SDK_CAPS, &module, 0) != FX_OK)
        return FX_OK;
    if (module.entry_abi != FX_MODULE_ENTRY_SERVICES && module.entry_abi != FX_MODULE_ENTRY_NATIVE)
        return FX_OK;
    if ((module.required_capabilities & ~(uint64_t)FX_Z63_SDK_CAPS) != 0u)
        return FX_OK;
    FxDiscoveredModule d = {0};
    if (catalog) {
        const DirModEntry *de = 0;
        for (uint32_t j = 0u; j < catalog->mod_count; ++j) {
            if (!catalog->mods[j].disabled && !catalog->mods[j].conflict &&
                !memcmp(catalog->mods[j].id, pe->name, FX_MODULE_ID_BYTES)) {
                de = &catalog->mods[j];
                break;
            }
        }
        if (!de) return FX_OK;
        memcpy(d.id, de->id, FX_MODULE_ID_BYTES);
        memcpy(d.file, de->name, FX_MODULE_FILE_BYTES);
    } else {
        uint32_t nlen = 0u;
        while (nlen < FX_MODULE_ID_BYTES - 1u && pe->name[nlen]) {
            d.id[nlen] = fx_port_ascii_lower(pe->name[nlen]);
            ++nlen;
        }
        if (!nlen || nlen + 4u >= FX_MODULE_FILE_BYTES) return FX_OK;
        if (!fx_service_name(d.id, FX_MODULE_ID_BYTES, 0)) return FX_OK;
        memcpy(d.file, d.id, nlen);
        memcpy(d.file + nlen, ".wlm", 4u);
        if (!fx_service_name(d.file, FX_MODULE_FILE_BYTES, 1)) return FX_OK;
    }
    memcpy(d.digest, pe->sha256, 32u);
    d.enabled = 1u;
    d.bytes = pe->bytes;
    d.image_bytes = module.bytes;
    d.required = (uint32_t)module.required_capabilities;
    d.optional = module.optional_capabilities;
    d.stacks = module.stacks;
    d.entry_abi = module.entry_abi;
    d.explicit_stacks = module.explicit_stacks;
    d.period_ms = module.period_ms ? module.period_ms : FX_MODULE_PERIOD_DEFAULT;
    d.budget_ms = module.budget_ms ? module.budget_ms : FX_MODULE_BUDGET_DEFAULT;
    uint32_t slot = 0u;
    FxResult r = fx_module_index_add(&found->index, d.id, &slot);
    if (r != FX_OK) return r;
    found->entries = found->index.records;
    found->entries[slot] = d;
    found->count = found->index.count;
    return FX_OK;
}

static FxResult inventory_open(FxModuleInventory *found) {
    FxIndexMemory mem = {0, fx_card_boot_allocate, fx_card_boot_release};
    *found = (FxModuleInventory){0};
    return fx_module_index_init(&found->index, mem, (uint32_t)sizeof(FxDiscoveredModule), FX_MODULE_INDEX_BUDGET);
}

static FxResult build_inventory_from_parsed(const FxBootPackage *parsed,
                                            const Catalog *catalog,
                                            const uint8_t identity[32],
                                            FxModuleInventory *inventory) {
    FxModuleInventory found;
    FxResult r = inventory_open(&found);
    if (r != FX_OK) return r;
    /* Build inventory in the package's own entry order (priority modules first). */
    for (uint32_t i = 0u; i < parsed->count && r == FX_OK; ++i) {
        uint32_t slice_bytes = 0u;
        const uint8_t *slice = fx_boot_package_data(parsed, &parsed->entries[i], &slice_bytes);
        if (slice) r = inventory_add(&found, &parsed->entries[i], slice, catalog, identity);
    }
    if (r != FX_OK) {
        fx_modules_destroy(&found);
        return r;
    }
    *inventory = found;
    return FX_OK;
}

static int parsed_matches_catalog(const FxBootPackage *parsed, const Catalog *catalog,
                                  uint32_t enabled_count) {
    if ((parsed->flags & (uint32_t)FX_BPKG_FLAG_SELECTION) != 0u) {
        if (parsed->source_count != enabled_count) return 0;
        for (uint32_t i = 0u; i < parsed->count; ++i) {
            const FxBootPackageEntry *pe = &parsed->entries[i];
            const DirModEntry *de = 0;
            for (uint32_t j = 0u; j < catalog->mod_count; ++j) {
                if (!catalog->mods[j].disabled && !catalog->mods[j].conflict &&
                    !memcmp(catalog->mods[j].id, pe->name, FX_MODULE_ID_BYTES)) {
                    de = &catalog->mods[j];
                    break;
                }
            }
            if (!de || pe->bytes != de->bytes ||
                ((pe->flags & FX_BPKG_ENTRY_FLAG_MTIME) != 0u && de->mtime != 0u &&
                 pe->mtime != de->mtime))
                return 0;
        }
        return 1;
    }
    if (parsed->count != enabled_count) return 0;
    for (uint32_t i = 0u; i < catalog->mod_count; ++i) {
        const DirModEntry *de = &catalog->mods[i];
        if (de->disabled || de->conflict) continue;
        const FxBootPackageEntry *pe = fx_boot_package_find(parsed, de->id);
        if (!pe || pe->bytes != de->bytes) return 0;
        if ((pe->flags & FX_BPKG_ENTRY_FLAG_MTIME) != 0u && de->mtime != 0u &&
            pe->mtime != de->mtime)
            return 0;
    }
    return 1;
}

/* The package that is about to run, and whether its directory still has to be
 * compared with it. A hot resume with the card in place skips that: nothing
 * can have changed since the session before looked. */
static void publish_package(const FxBootPackage *parsed, const uint8_t digest[32], uint32_t phase) {
    FxZ63BootPkgMeta meta = {0};
    int verify = 1;
#ifdef FX_HOT_RESUME
    if (fx_hot_resume_same_card(digest, &meta) && meta.dir_phase == phase) verify = 0;
    else meta = (FxZ63BootPkgMeta){0};
#endif
    meta.valid = 1u;
    meta.from_bak = 0u;
    meta.flags = parsed->flags;
    meta.selection_mask = parsed->selection_mask;
    meta.source_count = parsed->source_count;
    meta.entry_count = parsed->count;
    meta.bytes = parsed->bytes;
    meta.dir_phase = phase;
    memcpy(meta.digest, digest, 32u);
    fx_z63_boot_pkg_note_meta(&meta);
    fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OK, parsed->bytes);
    s_direct_phase = phase;
    atomic_store_explicit(&s_uses_fallback, (int)phase, memory_order_release);
    atomic_store_explicit(&s_needs_dir_verify, verify, memory_order_release);
}

static int32_t open_package(uint32_t *phase) {
    /* Probe A:\FENESTRA\BOOTPKG.BIN first (all current packages ship plugins
     * directly in A:\FENESTRA), then fall back to A:\FENESTRA\PLUGINS. */
#ifdef FX_Z63_EMBEDDED
    const uint32_t first = 1u;
#else
    const uint32_t first = 0u;
#endif
    for (uint32_t i = 0u; i < 2u; ++i) {
        char path[64];
        Catalog tmp = {.phase = (int)(first ^ i)};
        build_path(&tmp, "BOOTPKG.BIN", path);
        const int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
        if (fd < 0) continue;
        *phase = first ^ i;
        return fd;
    }
    fx_z63_boot_pkg_note_status(FX_Z63_BPKG_MISSING, 0u);
    return -1;
}

/* Same package, same single open, but read in 32 KiB steps into one small
 * block per plugin. The one-read path below needs two blocks of the package's
 * size at once, which the stock heap can refuse once the camera is up; the
 * per-file fallback then costs two slow opens per plugin. */
static FxResult try_piecewise_boot_package(const uint8_t identity[32],
                                           FxModuleInventory *inventory,
                                           FxZ63BootPkgHolder **pkg_out) {
    enum { STEP = 32768u };
    _Static_assert(FX_BPKG_HEADER_BYTES + FX_BPKG_MAX_ENTRIES * FX_BPKG_ENTRY_BYTES <= STEP,
                   "the first step holds the whole table");
    uint32_t phase = 0u, status = FX_Z63_BPKG_OOM;
    *pkg_out = 0;
    atomic_store_explicit(&s_needs_dir_verify, 0, memory_order_release);
    FxModuleInventory found;
    FxResult r = inventory_open(&found);
    if (r != FX_OK) return r;
    const int32_t fd = open_package(&phase);
    if (fd < 0) {
        fx_modules_destroy(&found);
        return FX_EMPTY;
    }
    uint8_t *step = fx_card_boot_allocate(0, STEP);
    FxZ63BootPkgHolder *holder = fx_card_boot_allocate(0, (uint32_t)sizeof(*holder));
    if (holder) {
        memset(holder, 0, sizeof(*holder));
        holder->sliced = 1u;
        atomic_init(&holder->refs, 1u);
    }
    if (!step || !holder) r = FX_BUDGET;
    FxBootPackageHeader hdr = {.total_bytes = STEP};
    FxSha256 hash;
    uint8_t head[FX_MODULE_HEADER_MAX];
    uint8_t *menu_buf = 0;
    uint32_t at = 0u, index = 0u;
    while (r == FX_OK && at < hdr.total_bytes) {
        if (fx_card_port_boot_aborted()) { r = FX_INTERRUPTED; break; }
        uint32_t want = at ? hdr.total_bytes - at : STEP, got = 0u;
        if (want > STEP) want = STEP;
        status = FX_Z63_BPKG_IO;
        if (read_pkg_chunk(fd, step, want, &got) || !got || got > want) { r = FX_IO; break; }
        status = FX_Z63_BPKG_BAD_HDR;
        uint32_t skip = 0u;
        if (!at) {
            r = fx_boot_package_parse_prefix(&holder->pkg, &hdr, step, got, identity);
            if (r == FX_OK && (hdr.total_bytes > FX_Z63_BPKG_RAM_LIMIT || got > hdr.total_bytes))
                r = FX_INTEGRITY;
            if (r == FX_STALE) status = FX_Z63_BPKG_STALE;
            if (r != FX_OK) break;
            skip = FX_BPKG_HEADER_BYTES;
            fx_sha256_init(&hash);
            holder->bytes = hdr.total_bytes;
            if ((hdr.flags & (uint32_t)FX_BPKG_FLAG_MENU_CACHE) != 0u &&
                hdr.menu_bytes >= FX_BPKG_MENU_HEADER_BYTES &&
                hdr.menu_bytes <= FX_BPKG_MENU_HEADER_BYTES + FX_BPKG_MAX_ENTRIES * FX_BPKG_MENU_ENTRY_BYTES) {
                menu_buf = fx_card_boot_allocate(0, hdr.menu_bytes);
            }
        }
        if (fx_sha256_update(&hash, step + skip, got - skip) != FX_OK) { r = FX_INTEGRITY; break; }
        if (menu_buf && (hdr.flags & (uint32_t)FX_BPKG_FLAG_MENU_CACHE) != 0u) {
            uint32_t mend = hdr.menu_offset + hdr.menu_bytes;
            uint32_t mfrom = hdr.menu_offset > at ? hdr.menu_offset : at;
            uint32_t mto = mend < at + got ? mend : at + got;
            if (mfrom < mto)
                memcpy(menu_buf + (mfrom - hdr.menu_offset), step + (mfrom - at), mto - mfrom);
        }
        while (index < holder->pkg.count) {
            const FxBootPackageEntry *e = &holder->pkg.entries[index];
            const uint32_t end = e->offset + e->bytes;
            const uint32_t from = e->offset > at ? e->offset : at;
            const uint32_t to = end < at + got ? end : at + got;
            if (from >= at + got) break;
            if (from == e->offset) holder->slices[index] = fx_card_boot_allocate(0, e->bytes);
            if (from < to) {
                const uint32_t in = from - e->offset, bytes = to - from;
                if (holder->slices[index]) memcpy(holder->slices[index] + in, step + (from - at), bytes);
                if (in < sizeof(head))
                    memcpy(head + in, step + (from - at),
                           bytes < (uint32_t)sizeof(head) - in ? bytes : (uint32_t)sizeof(head) - in);
            }
            if (end > at + got) break;
            status = FX_Z63_BPKG_OOM;
            r = inventory_add(&found, e, head, 0, identity);
            if (r != FX_OK) break;
            ++index;
        }
        at += got;
    }
    if (step) fx_card_boot_release(0, step);
    if (fx_card_boot_close(0, fd)) { status = FX_Z63_BPKG_IO; r = FX_CLOSE; }
    if (r == FX_OK) {
        uint8_t digest[32];
        fx_sha256_final(&hash, digest);
        status = FX_Z63_BPKG_CORRUPT;
        if (memcmp(digest, hdr.digest, sizeof(digest))) r = FX_INTEGRITY;
        else if (!found.count) { status = FX_Z63_BPKG_MISMATCH; r = FX_INTEGRITY; }
    }
    if (r != FX_OK) {
        if (menu_buf) fx_card_boot_release(0, menu_buf);
        fx_modules_destroy(&found);
        fx_z63_boot_pkg_release(holder);
        fx_z63_boot_pkg_note_status(status, 0u);
        return r;
    }
    if (menu_buf) {
        fx_z63_boot_pkg_menu_cache_set(menu_buf, hdr.menu_bytes);
        fx_card_boot_release(0, menu_buf);
    }
    publish_package(&holder->pkg, hdr.digest, phase);
    /* A plugin without a block loads from its own file: the directory is known. */
    atomic_store_explicit(&s_dir_known, 1, memory_order_release);
    *inventory = found;
    *pkg_out = holder;
    return FX_OK;
}

static FxResult try_direct_boot_package(const uint8_t identity[32],
                                        FxModuleInventory *inventory,
                                        FxZ63BootPkgHolder **pkg_out) {
    *pkg_out = 0;
    atomic_store_explicit(&s_needs_dir_verify, 0, memory_order_release);
    uint32_t phase = 0u;
    const int32_t fd = open_package(&phase);
    if (fd < 0) return FX_EMPTY;
    uint8_t *buf = fx_card_boot_allocate(0, FX_Z63_BPKG_DIRECT_CAP);
    if (!buf) {
        (void)fx_card_boot_close(0, fd);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OOM, 0u);
        return FX_BUDGET;
    }
    uint32_t got = 0u;
    uint32_t rc = read_pkg_chunk(fd, buf, FX_Z63_BPKG_DIRECT_CAP, &got);
    if (rc != 0u || got > FX_Z63_BPKG_DIRECT_CAP) {
        (void)fx_card_boot_close(0, fd);
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_IO, 0u);
        return FX_IO;
    }
    uint32_t total = got;
    FxBootPackageHeader hdr;
    FxResult hr = fx_boot_package_parse_header(&hdr, buf, got, identity);
    if (hr != FX_OK) {
        (void)fx_card_boot_close(0, fd);
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(hr == FX_STALE ? FX_Z63_BPKG_STALE : FX_Z63_BPKG_BAD_HDR, 0u);
        return hr;
    }
    if (hdr.total_bytes > FX_Z63_BPKG_RAM_LIMIT) {
        (void)fx_card_boot_close(0, fd);
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_BAD_HDR, 0u);
        return FX_INTEGRITY;
    }
    if (hdr.total_bytes > got) {
        if (got < FX_Z63_BPKG_DIRECT_CAP) {
            (void)fx_card_boot_close(0, fd);
            fx_card_boot_release(0, buf);
            fx_z63_boot_pkg_note_status(FX_Z63_BPKG_BAD_HDR, 0u);
            return FX_INTEGRITY;
        }
        uint8_t *big = fx_card_boot_allocate(0, hdr.total_bytes);
        if (!big) {
            (void)fx_card_boot_close(0, fd);
            fx_card_boot_release(0, buf);
            fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OOM, 0u);
            return FX_BUDGET;
        }
        memcpy(big, buf, got);
        fx_card_boot_release(0, buf);
        buf = big;
        uint32_t rem = hdr.total_bytes - got;
        uint32_t got2 = 0u;
        rc = read_pkg_chunk(fd, buf + got, rem, &got2);
        if (rc != 0u || got2 != rem) {
            (void)fx_card_boot_close(0, fd);
            fx_card_boot_release(0, buf);
            fx_z63_boot_pkg_note_status(rc != 0u ? FX_Z63_BPKG_IO : FX_Z63_BPKG_BAD_HDR, 0u);
            return rc != 0u ? FX_IO : FX_INTEGRITY;
        }
        total = hdr.total_bytes;
    }
    if (fx_card_boot_close(0, fd)) {
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_IO, 0u);
        return FX_CLOSE;
    }
    if (total != hdr.total_bytes) {
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_BAD_HDR, 0u);
        return FX_INTEGRITY;
    }
    FxBootPackage parsed;
    FxResult r = fx_boot_package_parse(&parsed, buf, total, identity);
    if (r != FX_OK) {
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(r == FX_STALE ? FX_Z63_BPKG_STALE : FX_Z63_BPKG_CORRUPT, 0u);
        return r;
    }
    r = build_inventory_from_parsed(&parsed, 0, identity, inventory);
    if (r != FX_OK || !inventory->count) {
        if (r == FX_OK) fx_modules_destroy(inventory);
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(r == FX_OK ? FX_Z63_BPKG_MISMATCH : FX_Z63_BPKG_OOM, total);
        return r == FX_OK ? FX_INTEGRITY : r;
    }
    FxZ63BootPkgHolder *holder = fx_z63_boot_pkg_create(buf, total, &parsed);
    if (!holder) {
        fx_modules_destroy(inventory);
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OOM, total);
        return FX_BUDGET;
    }
    {
        uint32_t mbytes = 0u;
        const uint8_t *mdata = fx_boot_package_menu_data(&parsed, &mbytes);
        if (mdata && mbytes)
            fx_z63_boot_pkg_menu_cache_set(mdata, mbytes);
    }
    publish_package(&parsed, buf + 72u, phase);
    *pkg_out = holder;
    return FX_OK;
}

static FxResult try_load_named_package(Catalog *catalog, const char *pkg_file,
                                        uint64_t pkg_bytes, int from_bak,
                                        const uint8_t identity[32],
                                        FxModuleInventory *inventory,
                                        FxZ63BootPkgHolder **pkg_out) {
    *pkg_out = 0;
    if (pkg_bytes < FX_BPKG_HEADER_BYTES || pkg_bytes > FX_Z63_BPKG_RAM_LIMIT) {
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_BAD_HDR, 0u);
        return FX_INTEGRITY;
    }
    uint32_t enabled_count = 0u;
    for (uint32_t i = 0u; i < catalog->mod_count; ++i) {
        if (catalog->mods[i].disabled || catalog->mods[i].conflict) continue;
        ++enabled_count;
    }
    if (enabled_count == 0u) {
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_MISMATCH, 0u);
        return FX_INTEGRITY;
    }
    char path[64];
    build_path(catalog, pkg_file, path);
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) {
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_IO, 0u);
        return FX_IO;
    }
    uint32_t total = (uint32_t)pkg_bytes;
    uint8_t *buf = fx_card_boot_allocate(0, total);
    if (!buf) {
        (void)fx_card_boot_close(0, fd);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OOM, 0u);
        return FX_BUDGET;
    }
    uint32_t got_total = 0u;
    FxResult r = FX_OK;
    while (got_total < total) {
        if (fx_card_port_boot_aborted()) { r = FX_INTERRUPTED; break; }
        uint32_t want = total - got_total;
        uint32_t actual = 0u;
        if (read_pkg_chunk(fd, buf + got_total, want, &actual) || actual > want) {
            r = FX_IO;
            break;
        }
        if (!actual) { r = FX_INTEGRITY; break; }
        if (got_total == 0u) {
            FxBootPackageHeader hdr;
            FxResult hr = fx_boot_package_parse_header(&hdr, buf, actual, identity);
            if (hr != FX_OK) {
                fx_z63_boot_pkg_note_status(hr == FX_STALE ? FX_Z63_BPKG_STALE : FX_Z63_BPKG_BAD_HDR, 0u);
                r = hr;
                break;
            }
            if (hdr.total_bytes != total) {
                fx_z63_boot_pkg_note_status(FX_Z63_BPKG_BAD_HDR, 0u);
                r = FX_INTEGRITY;
                break;
            }
        }
        got_total += actual;
    }
    if (fx_card_boot_close(0, fd)) {
        catalog->uncertain = 1;
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_IO, 0u);
        return FX_CLOSE;
    }
    if (r != FX_OK || got_total != total) {
        fx_card_boot_release(0, buf);
        if (r == FX_IO) fx_z63_boot_pkg_note_status(FX_Z63_BPKG_IO, 0u);
        return r != FX_OK ? r : FX_INTEGRITY;
    }
    FxBootPackage parsed;
    r = fx_boot_package_parse(&parsed, buf, total, identity);
    if (r != FX_OK) {
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(r == FX_STALE ? FX_Z63_BPKG_STALE : FX_Z63_BPKG_CORRUPT, 0u);
        return r;
    }
    if (!parsed_matches_catalog(&parsed, catalog, enabled_count)) {
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_MISMATCH, total);
        return FX_INTEGRITY;
    }
    r = build_inventory_from_parsed(&parsed, catalog, identity, inventory);
    if (r != FX_OK) {
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OOM, total);
        return r;
    }
    FxZ63BootPkgHolder *holder = fx_z63_boot_pkg_create(buf, total, &parsed);
    if (!holder) {
        fx_modules_destroy(inventory);
        fx_card_boot_release(0, buf);
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OOM, total);
        return FX_BUDGET;
    }
    FxZ63BootPkgMeta meta = {0};
    meta.valid = 1u;
    meta.from_bak = from_bak ? 1u : 0u;
    meta.flags = parsed.flags;
    meta.selection_mask = parsed.selection_mask;
    meta.source_count = parsed.source_count;
    meta.entry_count = parsed.count;
    meta.bytes = total;
    meta.dir_mod_count = enabled_count;
    meta.dir_phase = (uint32_t)catalog->phase;
    meta.dir_has_new = catalog->has_new ? 1u : 0u;
    meta.dir_has_bak = catalog->has_bak ? 1u : 0u;
    {
        uint32_t mbytes = 0u;
        const uint8_t *mdata = fx_boot_package_menu_data(&parsed, &mbytes);
        if (mdata && mbytes)
            fx_z63_boot_pkg_menu_cache_set(mdata, mbytes);
    }
    memcpy(meta.digest, buf + 72u, 32u);
    fx_z63_boot_pkg_note_meta(&meta);
    *pkg_out = holder;
    fx_z63_boot_pkg_note_status(FX_Z63_BPKG_OK, total);
    return FX_OK;
}

static FxResult preflight_from_list(Catalog *catalog, const uint8_t identity[32],
                                    FxModuleInventory *inventory) {
    FxIndexMemory mem = {0, fx_card_boot_allocate, fx_card_boot_release};
    FxModuleInventory found = {0};
    FxResult r = fx_module_index_init(&found.index, mem, (uint32_t)sizeof(FxDiscoveredModule), FX_MODULE_INDEX_BUDGET);
    if (r != FX_OK) return r;
    uint8_t hdr[FX_MODULE_HEADER_MAX];
    for (uint32_t i = 0u; i < catalog->mod_count; ++i) {
        const DirModEntry *de = &catalog->mods[i];
        if (de->disabled || de->conflict) continue;
        if (de->bytes <= FX_MODULE_HEADER || de->bytes > FX_NATIVE_MODULE_PACKAGE_LIMIT) continue;
        uint32_t want = de->bytes < FX_MODULE_HEADER_MAX ? (uint32_t)de->bytes : FX_MODULE_HEADER_MAX;
        uint32_t got = 0u;
        r = read_file_prefix(catalog, de->name, hdr, want, &got);
        if (r == FX_IO || r == FX_CLOSE || r == FX_BUDGET || r == FX_INTERRUPTED) break;
        if (r != FX_OK || got < FX_MODULE_HEADER) { r = FX_OK; continue; }
        FxModule module;
        r = fx_module_preflight_metadata(hdr, got, de->bytes, identity, FX_Z63_SDK_CAPS, &module, 0);
        if (r != FX_OK) { r = FX_OK; continue; }
        if (module.entry_abi != FX_MODULE_ENTRY_SERVICES && module.entry_abi != FX_MODULE_ENTRY_NATIVE) continue;
        if ((module.required_capabilities & ~(uint64_t)FX_Z63_SDK_CAPS) != 0u) continue;
        FxDiscoveredModule d = {0};
        memcpy(d.id, de->id, FX_MODULE_ID_BYTES);
        memcpy(d.file, de->name, FX_MODULE_FILE_BYTES);
        d.enabled = 1u;
        d.preflight_only = 1u;
        d.bytes = (uint32_t)de->bytes;
        d.image_bytes = module.bytes;
        d.required = (uint32_t)module.required_capabilities;
        d.optional = module.optional_capabilities;
        d.stacks = module.stacks;
        d.entry_abi = module.entry_abi;
        d.explicit_stacks = module.explicit_stacks;
        d.period_ms = module.period_ms ? module.period_ms : FX_MODULE_PERIOD_DEFAULT;
        d.budget_ms = module.budget_ms ? module.budget_ms : FX_MODULE_BUDGET_DEFAULT;
        uint32_t slot = 0u;
        r = fx_module_index_add(&found.index, d.id, &slot);
        if (r != FX_OK) break;
        found.entries = found.index.records;
        found.entries[slot] = d;
        found.count = found.index.count;
    }
    if (r != FX_OK) {
        fx_modules_destroy(&found);
        return r;
    }
    *inventory = found;
    return FX_OK;
}

/* Size and name do not tell a new build from an old one of the same size, and
 * the camera-side builder records no times. A module header carries the digest
 * of everything behind it, so comparing the headers compares the files. */
static int headers_match(const FxZ63BootPkgHolder *holder, Catalog *catalog) {
    for (uint32_t i = 0u; i < holder->pkg.count; ++i) {
        const FxBootPackageEntry *pe = &holder->pkg.entries[i];
        uint32_t bytes = 0u, got = 0u;
        const uint8_t *packed = fx_z63_boot_pkg_slice(holder, pe, &bytes);
        if (!packed || bytes < FX_MODULE_HEADER) continue; /* left out for lack of memory */
        for (uint32_t j = 0u; j < catalog->mod_count; ++j) {
            const DirModEntry *de = &catalog->mods[j];
            if (de->disabled || de->conflict || memcmp(de->id, pe->name, FX_MODULE_ID_BYTES)) continue;
            uint8_t header[FX_MODULE_HEADER];
            if (read_file_prefix(catalog, de->name, header, (uint32_t)sizeof(header), &got) == FX_OK &&
                got == sizeof(header) && memcmp(header, packed, sizeof(header))) return 0;
            break;
        }
    }
    return 1;
}

FxResult fx_z63_catalog_verify_deferred(FxZ63BootPkgHolder *holder,
                                        FxModuleInventory *fallback_out,
                                        int *matched_out) {
    if (matched_out) *matched_out = 0;
    if (fallback_out) memset(fallback_out, 0, sizeof(*fallback_out));
    atomic_store_explicit(&s_needs_dir_verify, 0, memory_order_release);
    if (!holder) return FX_ARGUMENT;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    const uint8_t *identity = fx_z63_sdk_platform()->module_identity;
    Catalog catalog = {.directory = -1};
    int overflow = 0;
    FxResult r = enumerate_all(&catalog, &overflow);
    if (r != FX_OK) return catalog.uncertain ? FX_CLOSE : r;
    uint32_t enabled_count = 0u;
    for (uint32_t i = 0u; i < catalog.mod_count; ++i)
        if (!catalog.mods[i].disabled && !catalog.mods[i].conflict) ++enabled_count;
    if (FX_WEAK_HOOK_PRESENT(z63_menu2_prune_missing)) {
        char present[FX_BPKG_MAX_ENTRIES][FX_BPKG_MENU_MOD_BYTES];
        uint32_t pn = 0u;
        for (uint32_t i = 0u; i < catalog.mod_count && pn < FX_BPKG_MAX_ENTRIES; ++i) {
            if (catalog.mods[i].disabled || catalog.mods[i].conflict) continue;
            memset(present[pn], 0, FX_BPKG_MENU_MOD_BYTES);
            for (uint32_t k = 0u; k + 1u < FX_BPKG_MENU_MOD_BYTES && catalog.mods[i].id[k]; ++k)
                present[pn][k] = catalog.mods[i].id[k];
            ++pn;
        }
        z63_menu2_prune_missing(fx_z63_port_state(), present, pn);
    }
    FxZ63BootPkgMeta meta;
    fx_z63_boot_pkg_get_meta(&meta);
    meta.dir_mod_count = enabled_count;
    meta.dir_phase = (uint32_t)catalog.phase;
    meta.dir_has_new = catalog.has_new ? 1u : 0u;
    meta.dir_has_bak = catalog.has_bak ? 1u : 0u;
    if (!overflow && enabled_count > 0u &&
        (uint32_t)catalog.phase == s_direct_phase &&
        parsed_matches_catalog(&holder->pkg, &catalog, enabled_count) &&
        headers_match(holder, &catalog)) {
        fx_z63_boot_pkg_note_meta(&meta);
        if (matched_out) *matched_out = 1;
        return FX_OK;
    }
    meta.valid = 0u;
    fx_z63_boot_pkg_note_meta(&meta);
    fx_z63_boot_pkg_note_status(FX_Z63_BPKG_MISMATCH, holder->bytes);
    if (fallback_out) {
        r = preflight_from_list(&catalog, identity, fallback_out);
        return catalog.uncertain ? FX_CLOSE : r;
    }
    return FX_OK;
}

FxResult fx_z63_catalog_collect_pkg(FxModuleInventory *inventory, FxZ63BootPkgHolder **pkg_out) {
    if (pkg_out) *pkg_out = 0;
    atomic_store_explicit(&s_needs_dir_verify, 0, memory_order_release);
    if (!inventory) return FX_ARGUMENT;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    const uint8_t *identity = fx_z63_sdk_platform()->module_identity;
    if (pkg_out) {
        /* 3-op fast path: open + single read + close, zero directory calls. */
        FxResult dr = FX_BUDGET;
#ifdef FX_HOT_RESUME
        if (!fx_hot_resume_busy())
#endif
            dr = try_direct_boot_package(identity, inventory, pkg_out);
        if (dr == FX_BUDGET || dr == FX_IO)
            dr = try_piecewise_boot_package(identity, inventory, pkg_out);
        if (dr == FX_OK || dr == FX_CLOSE || dr == FX_INTERRUPTED) return dr;
    }
    Catalog catalog = {.directory = -1};
    int overflow = 0;
    FxResult r = enumerate_all(&catalog, &overflow);
    if (r != FX_OK) return catalog.uncertain ? FX_CLOSE : r;
    if (pkg_out && !overflow) {
        /* On direct failure (missing/corrupt/stale), try BOOTPKG.BAK only. */
        if (catalog.has_bak) {
            FxResult br = try_load_named_package(&catalog, "BOOTPKG.BAK", catalog.bak_bytes, 1,
                                                 identity, inventory, pkg_out);
            if (br == FX_OK) return FX_OK;
            if (br == FX_CLOSE || br == FX_INTERRUPTED) return br;
        }
        uint32_t enabled_count = 0u;
        for (uint32_t i = 0u; i < catalog.mod_count; ++i)
            if (!catalog.mods[i].disabled && !catalog.mods[i].conflict) ++enabled_count;
        FxZ63BootPkgMeta miss_meta = {0};
        miss_meta.dir_mod_count = enabled_count;
        miss_meta.dir_phase = (uint32_t)catalog.phase;
        miss_meta.dir_has_new = catalog.has_new ? 1u : 0u;
        miss_meta.dir_has_bak = catalog.has_bak ? 1u : 0u;
        fx_z63_boot_pkg_note_meta(&miss_meta);
    } else if (overflow) {
        fx_z63_boot_pkg_note_status(FX_Z63_BPKG_MISMATCH, 0u);
    }
    r = preflight_from_list(&catalog, identity, inventory);
    return catalog.uncertain ? FX_CLOSE : r;
}

FxResult fx_z63_catalog_collect(FxModuleInventory *inventory) {
    return fx_z63_catalog_collect_pkg(inventory, 0);
}

FxResult fx_z63_catalog_scan(uint32_t *el0_count) {
    if (!el0_count) return FX_ARGUMENT;
    *el0_count = 0u;
    FxModuleInventory inventory = {0};
    FxResult result = fx_z63_catalog_collect(&inventory);
    if (result == FX_OK)
        *el0_count = inventory.count;
    fx_modules_destroy(&inventory);
    return result;
}

/* ---- runtime plugin replacement ------------------------------------------ */

FxResult fx_z63_catalog_list(FxZ63CatalogFile *out, uint32_t capacity, uint32_t *count) {
    if (!out || !count) return FX_ARGUMENT;
    *count = 0u;
    if (fx_card_port_boot_aborted() || !fx_card_port_card_mounted()) return FX_INTERRUPTED;
    Catalog catalog = {.directory = -1};
    int overflow = 0;
    FxResult r = enumerate_all(&catalog, &overflow);
    if (r != FX_OK) return catalog.uncertain ? FX_CLOSE : r;
    if (overflow) return FX_BUDGET;
    for (uint32_t i = 0u; i < catalog.mod_count; ++i) {
        const DirModEntry *de = &catalog.mods[i];
        if (de->disabled || de->conflict) continue;
        if (*count >= capacity) return FX_BUDGET;
        FxZ63CatalogFile *f = &out[(*count)++];
        memset(f, 0, sizeof(*f));
        memcpy(f->id, de->id, sizeof(f->id));
        memcpy(f->file, de->name, sizeof(f->file));
        f->bytes = de->bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)de->bytes;
    }
    return FX_OK;
}

static FxZ63BootPkgHolder *hold_bytes(uint8_t *data, uint32_t bytes) {
    static const FxBootPackage none;
    FxZ63BootPkgHolder *holder = fx_z63_boot_pkg_create(data, bytes, &none);
    if (!holder) fx_card_boot_release(0, data);
    return holder;
}

FxResult fx_z63_catalog_read(const FxZ63CatalogFile *file, FxDiscoveredModule *entry,
                             FxZ63BootPkgHolder **out) {
    if (!file || !entry || !out) return FX_ARGUMENT;
    *out = 0;
    if (file->bytes <= FX_MODULE_HEADER || file->bytes > FX_Z63_BPKG_RAM_LIMIT) return FX_BOUNDS;
    uint8_t *data = fx_card_boot_allocate(0, file->bytes);
    if (!data) return FX_BUDGET;
    Catalog catalog = {.directory = -1, .phase = fx_z63_catalog_uses_fallback()};
    uint32_t got = 0u;
    FxModule module;
    uint8_t digest[32];
    FxResult r = read_file_prefix(&catalog, file->file, data, file->bytes, &got);
    if (r == FX_OK && got != file->bytes) r = FX_BOUNDS;
    if (r == FX_OK)
        r = fx_module_inspect_digest(data, file->bytes, fx_z63_sdk_platform()->module_identity,
                                     FX_Z63_SDK_CAPS, UINT32_MAX, &module, digest);
    if (r == FX_OK && module.entry_abi != FX_MODULE_ENTRY_SERVICES) r = FX_CAPABILITY;
    if (r != FX_OK) {
        fx_card_boot_release(0, data);
        return r;
    }
    *entry = (FxDiscoveredModule){
        .enabled = 1u, .bytes = file->bytes, .image_bytes = module.bytes,
        .required = (uint32_t)module.required_capabilities, .optional = module.optional_capabilities,
        .stacks = module.stacks, .entry_abi = module.entry_abi, .explicit_stacks = module.explicit_stacks,
        .period_ms = module.period_ms ? module.period_ms : FX_MODULE_PERIOD_DEFAULT,
        .budget_ms = module.budget_ms ? module.budget_ms : FX_MODULE_BUDGET_DEFAULT,
    };
    memcpy(entry->id, file->id, sizeof(entry->id));
    memcpy(entry->file, file->file, sizeof(entry->file));
    memcpy(entry->digest, digest, sizeof(entry->digest));
    *out = hold_bytes(data, file->bytes);
    return *out ? FX_OK : FX_BUDGET;
}

static FxResult read_kept(const char *package, const char *id, const uint8_t digest[32], uint32_t bytes,
                          uint8_t *step, uint32_t step_bytes, FxBootPackage *table, uint8_t *out) {
    Catalog where = {.phase = fx_z63_catalog_uses_fallback()};
    char path[64];
    build_path(&where, package, path);
    const int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) return FX_EMPTY;
    FxBootPackageHeader hdr;
    const FxBootPackageEntry *e = 0;
    FxResult r = FX_OK;
    uint32_t at = 0u, done = 0u;
    while (r == FX_OK && done < bytes) {
        uint32_t got = 0u;
        if (fx_card_port_boot_aborted()) { r = FX_INTERRUPTED; break; }
        if (read_pkg_chunk(fd, step, step_bytes, &got) || got > step_bytes) { r = FX_IO; break; }
        if (!got) { r = FX_EMPTY; break; }
        if (!at) {
            r = fx_boot_package_parse_prefix(table, &hdr, step, got, fx_z63_sdk_platform()->module_identity);
            e = r == FX_OK ? fx_boot_package_find(table, id) : 0;
            if (!e || e->bytes != bytes || memcmp(e->sha256, digest, 32u)) { r = FX_EMPTY; break; }
        }
        const uint32_t from = e->offset > at ? e->offset : at;
        const uint32_t to = e->offset + bytes < at + got ? e->offset + bytes : at + got;
        if (from < to) {
            memcpy(out + (from - e->offset), step + (from - at), to - from);
            done += to - from;
        }
        at += got;
    }
    if (fx_card_boot_close(0, fd)) return FX_CLOSE;
    if (r == FX_OK) {
        uint8_t sha[32];
        fx_sha256(out, bytes, sha);
        if (memcmp(sha, digest, sizeof(sha))) r = FX_EMPTY;
    }
    return r;
}

FxResult fx_z63_catalog_read_kept(const char *id, const uint8_t digest[32], uint32_t bytes,
                                  FxZ63BootPkgHolder **out) {
    enum { STEP = 32768u };
    static const char *const package[] = {"BOOTPKG.BIN", "BOOTPKG.BAK"};
    if (!id || !digest || !bytes || bytes > FX_Z63_BPKG_RAM_LIMIT || !out) return FX_ARGUMENT;
    *out = 0;
    uint8_t *data = fx_card_boot_allocate(0, bytes);
    uint8_t *work = fx_card_boot_allocate(0, STEP + (uint32_t)sizeof(FxBootPackage));
    FxResult r = data && work ? FX_EMPTY : FX_BUDGET;
    for (uint32_t i = 0u; r == FX_EMPTY && i < 2u; ++i)
        r = read_kept(package[i], id, digest, bytes, work, STEP, (FxBootPackage *)(void *)(work + STEP), data);
    if (work) fx_card_boot_release(0, work);
    if (r != FX_OK) {
        if (data) fx_card_boot_release(0, data);
        return r;
    }
    *out = hold_bytes(data, bytes);
    return *out ? FX_OK : FX_BUDGET;
}
