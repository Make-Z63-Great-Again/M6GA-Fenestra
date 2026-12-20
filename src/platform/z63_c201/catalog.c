#include "storage_paths.h"
#include "catalog.h"
#include "sdk.h"
#include <stdatomic.h>
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#include "fenestra_port_card_shim.h"
#include "fenestra_services.h"
#include "port.h"
#include "fenestra_gate.h"
#include "z63_feature_catalog.h"

extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern uint32_t fx_z63_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_directory_next(int32_t, void *);
extern uint32_t fx_z63_directory_close(int32_t);

typedef struct {
    int32_t directory;
    int uncertain;
    int phase;
    uint32_t entries_seen;
} Catalog;

static _Atomic uint32_t s_catalog_fallback;

int fx_z63_catalog_used_fallback(void) {
    return (int)atomic_load_explicit(&s_catalog_fallback, memory_order_acquire);
}

/* Once a saved gate configuration exists it is the boot allowlist; keep the
 * historical first-boot behavior when no config has been saved yet. Unknown
 * package names and corrupt configs fail closed. */
static int module_boot_enabled(const char *name) {
    if (!name) return 0;
    size_t count = 0u;
    const z63_extension_desc_t *catalog = z63_feature_catalog(&count);
    for (size_t i = 0u; i < count; ++i) {
        const char *id = catalog[i].id;
        uint32_t n = 0u;
        while (id[n]) ++n;
        if (memcmp(name, id, n) == 0 && name[n] == '.' &&
            name[n + 1u] == 'w' && name[n + 2u] == 'l' && name[n + 3u] == 'm' &&
            name[n + 4u] == 0)
        {
            return fx_z63_fenestra_gate_module_eligible(fx_z63_port_state(), catalog[i].id_code);
        }
    }
    return 0;
}

static void mark(uint32_t value) {
    FxZ63PortState *state = fx_z63_port_state();
    if (state) atomic_store_explicit(&state->maintenance_ticks, value, memory_order_release);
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

static FxResult open_directory(void *context) {
    Catalog *catalog = context;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    catalog->phase = 0;
    catalog->entries_seen = 0u;
    FxResult r = open_dir_path(catalog, FX_Z63_PLUGIN_DIR);
    if (r == FX_OK || r == FX_CLOSE || r == FX_INTERRUPTED) return r;
    catalog->phase = 1;
    catalog->directory = -1;
    return open_dir_path(catalog, FX_Z63_PLUGIN_FALLBACK_DIR);
}

static uint32_t read_u32(const uint8_t *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static FxResult next_directory(void *context, FxModuleDirectoryEntry *entry) {
    Catalog *catalog = context;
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
    entry->bytes = (uint64_t)read_u32(raw + 0x218) | (uint64_t)read_u32(raw + 0x21c) << 32;
    int long_name = raw[14] || raw[15];
    uint32_t limit = long_name ? sizeof(entry->name) : 13u;
    for (uint32_t i = 0; i < limit; ++i) {
        uint32_t ch = long_name ? (uint32_t)raw[14u + 2u*i] | (uint32_t)raw[15u + 2u*i] << 8 : raw[i];
        if (!ch) return FX_OK;
        if (ch > 127u) break;
        entry->name[i] = fx_port_ascii_lower((char)ch);
    }
    entry->name[0] = 0;
    return FX_OK;
}

static FxResult close_directory(void *context) {
    Catalog *catalog = context;
    if (fx_z63_directory_close(catalog->directory)) catalog->uncertain = 1;
    return catalog->uncertain ? FX_CLOSE : FX_OK;
}

static FxResult read_package(void *context, const char *name, uint8_t *out, uint32_t capacity, uint32_t *bytes) {
    Catalog *catalog = context;
    *bytes = 0u;
    if (catalog->uncertain) return FX_CLOSE;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_service_name(name, 32u, 1)) return FX_ARGUMENT;
    if (!module_boot_enabled(name)) return FX_EMPTY;
    mark(0x220u);
    char path[64] = FX_Z63_PLUGIN_PREFIX;
    for (uint32_t i = 0; name[i]; ++i) path[FX_Z63_NAME_OFFSET + i] = name[i];
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0) {
        char fallback[64] = FX_Z63_PLUGIN_FALLBACK_PREFIX;
        for (uint32_t i = 0; name[i]; ++i) fallback[FX_Z63_FALLBACK_NAME_OFFSET + i] = name[i];
        fd = fx_card_boot_open(0, fallback, FX_TEXT_READ);
    }
    mark(0x221u | ((uint32_t)fd << 16));
    if (fd < 0) return FX_IO;
    FxResult result = FX_OK;
    for (uint32_t calls = 0; *bytes < capacity; ++calls) {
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

FxResult fx_z63_catalog_collect(FxModuleInventory *inventory) {
    if (!inventory) return FX_ARGUMENT;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    Catalog catalog = {.directory = -1};
    const FxModuleDirectory io = {&catalog, open_directory, next_directory, close_directory, read_package};
    uint8_t scratch[FX_MODULE_HEADER + 1u];
    /* Header-only preflight per package; the worker's single-pass load still
     * verifies the embedded body SHA-256 before anything executes. */
    FxResult result = fx_modules_discover_preflight(&io, fx_z63_sdk_platform()->module_identity, FX_Z63_SDK_CAPS,
                                                    scratch, sizeof(scratch), inventory,
                                                    (FxIndexMemory){0, fx_card_boot_allocate, fx_card_boot_release});
    atomic_store_explicit(&s_catalog_fallback, catalog.phase == 1 ? 1u : 0u, memory_order_release);
    return catalog.uncertain ? FX_CLOSE : result;
}

FxResult fx_z63_catalog_start_resident(FxResident **out, const FxDiscoveredModule *entry,
                                       uint32_t owner, FxResidentHost host) {
    if (!out || !entry) return FX_ARGUMENT;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (!fx_card_port_card_mounted()) return FX_TIMEOUT;
    Catalog catalog = {.directory = -1};
    const FxModuleDirectory io = {&catalog, open_directory, next_directory, close_directory, read_package};
    FxResult result = fx_resident_start(out, fx_z63_sdk_platform(), entry, owner, 1u, &io, host);
    return catalog.uncertain ? FX_CLOSE : result;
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
