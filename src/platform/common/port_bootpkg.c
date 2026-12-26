#include "port_bootpkg.h"
#include "fenestra_memory.h"
#include "fenestra_module.h"
#include "fenestra_sha256.h"
#include "port_card_dma.h"
#ifndef FX_BOOTPKG_HOST_TEST
#include "port_state.h"
#endif

#ifdef FX_CARD_PORT_INPUTS
extern int fx_card_port_boot_aborted(void);
#else
static int fx_card_port_boot_aborted(void) { return 0; }
#endif

static const uint8_t k_bootpkg_magic[8] = {'F', 'X', 'B', 'P', 'K', 'G', '0', '1'};
static const uint8_t k_menu_magic[8] = {'F', 'X', 'M', 'C', '0', '1', 0, 0};

static uint32_t rd_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd_u64(const uint8_t *p) {
    return (uint64_t)rd_u32(p) | ((uint64_t)rd_u32(p + 4u) << 32);
}

static int stem_char_ok(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.';
}

static int parse_stem(const uint8_t raw_name[FX_BOOTPKG_NAME_BYTES],
                      char stem_out[FX_BOOTPKG_NAME_BYTES],
                      char file_out[FX_MODULE_FILE_BYTES]) {
    uint32_t len = 0u;
    while (len < FX_BOOTPKG_NAME_BYTES && raw_name[len]) {
        char c = (char)raw_name[len];
        if (!stem_char_ok(c)) return 0;
        stem_out[len++] = c;
    }
    if (!len || len >= FX_BOOTPKG_NAME_BYTES || len + 4u >= FX_MODULE_FILE_BYTES) return 0;
    for (uint32_t i = len; i < FX_BOOTPKG_NAME_BYTES; ++i)
        if (raw_name[i]) return 0;
    stem_out[len] = '\0';
    if (!fx_service_name(stem_out, FX_MODULE_ID_BYTES, 0)) return 0;
    memcpy(file_out, stem_out, len);
    memcpy(file_out + len, ".wlm", 5u);
    return fx_service_name(file_out, FX_MODULE_FILE_BYTES, 1);
}

static FxResult check_header(const uint8_t *hdr, uint32_t avail_bytes,
                             const uint8_t identity[32],
                             uint32_t *count_out, uint32_t *table_bytes_out,
                             uint32_t *total_bytes_out, uint32_t *flags_out,
                             uint32_t *menu_off_out, uint32_t *menu_bytes_out) {
    if (avail_bytes < FX_BOOTPKG_HEADER_BYTES) return FX_BOUNDS;
    if (memcmp(hdr, k_bootpkg_magic, sizeof(k_bootpkg_magic)) != 0) return FX_INTEGRITY;
    uint32_t version = rd_u32(hdr + 8u);
    uint32_t header_bytes = rd_u32(hdr + 12u);
    uint32_t count = rd_u32(hdr + 16u);
    uint32_t entry_bytes = rd_u32(hdr + 20u);
    uint32_t table_bytes = rd_u32(hdr + 24u);
    uint32_t total_bytes = rd_u32(hdr + 28u);
    uint32_t flags = rd_u32(hdr + 32u);
    uint32_t reserved = rd_u32(hdr + 36u);
    if (version != 1u || header_bytes != FX_BOOTPKG_HEADER_BYTES ||
        !count || count > FX_BOOTPKG_MAX_ENTRIES ||
        entry_bytes != FX_BOOTPKG_ENTRY_BYTES ||
        table_bytes != count * FX_BOOTPKG_ENTRY_BYTES || reserved != 0u)
        return FX_BOUNDS;
    if (total_bytes < FX_BOOTPKG_HEADER_BYTES + table_bytes ||
        total_bytes > FX_BOOTPKG_MAX_BYTES)
        return FX_BOUNDS;
    if (memcmp(hdr + 40u, identity, 32u) != 0) return FX_INTEGRITY;
    *count_out = count;
    *table_bytes_out = table_bytes;
    *total_bytes_out = total_bytes;
    *flags_out = flags;
    *menu_off_out = rd_u32(hdr + 116u);
    *menu_bytes_out = rd_u32(hdr + 120u);
    return FX_OK;
}

static FxResult parse_entries(const uint8_t *raw, uint32_t data_start,
                              uint32_t total_bytes, uint32_t count,
                              FxBootPkgEntry *entries, uint32_t *max_end_out) {
    uint32_t max_end = data_start;
    for (uint32_t i = 0u; i < count; ++i) {
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        const uint8_t *rec = raw + FX_BOOTPKG_HEADER_BYTES + i * FX_BOOTPKG_ENTRY_BYTES;
        FxBootPkgEntry *e = &entries[i];
        if (!parse_stem(rec, e->stem, e->file)) return FX_INTEGRITY;
        for (uint32_t j = 0u; j < i; ++j)
            if (memcmp(entries[j].stem, e->stem, FX_BOOTPKG_NAME_BYTES) == 0)
                return FX_INTEGRITY;
        e->offset = rd_u32(rec + 32u);
        e->size = rd_u32(rec + 36u);
        e->flags = rd_u32(rec + 40u);
        e->mtime_kind = rd_u32(rec + 44u);
        e->mtime = rd_u64(rec + 48u);
        if (rd_u64(rec + 56u) != 0u) return FX_BOUNDS;
        if (e->size <= FX_MODULE_HEADER || e->size > FX_NATIVE_MODULE_PACKAGE_LIMIT)
            return FX_BOUNDS;
        if (e->offset < data_start || e->offset > total_bytes ||
            e->size > total_bytes - e->offset)
            return FX_BOUNDS;
        uint32_t end = e->offset + e->size;
        for (uint32_t j = 0u; j < i; ++j) {
            uint32_t prev_end = entries[j].offset + entries[j].size;
            if (e->offset < prev_end && entries[j].offset < end) return FX_BOUNDS;
        }
        if (end > max_end) max_end = end;
        /* The worker or resident checks this pin on its private copy before execution. */
        memcpy(e->sha256, rec + 64u, 32u);
    }
    *max_end_out = max_end;
    return FX_OK;
}

FxResult fx_port_bootpkg_parse(const uint8_t *raw, uint32_t raw_bytes,
                               const uint8_t identity[32], FxBootPkg *out) {
    if (!out) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!raw || !identity || raw_bytes < FX_BOOTPKG_HEADER_BYTES ||
        raw_bytes > FX_BOOTPKG_MAX_BYTES)
        return FX_ARGUMENT;
    uint32_t count = 0u, table_bytes = 0u, total_bytes = 0u;
    uint32_t flags = 0u, menu_off = 0u, menu_bytes = 0u;
    FxResult r = check_header(raw, raw_bytes, identity, &count, &table_bytes,
                              &total_bytes, &flags, &menu_off, &menu_bytes);
    if (r != FX_OK) return r;
    if (total_bytes != raw_bytes) return FX_BOUNDS;
    uint8_t body_digest[32];
    FxSha256 body;
    fx_sha256_init(&body);
    for (uint32_t off = FX_BOOTPKG_HEADER_BYTES; off < total_bytes;) {
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        uint32_t n = total_bytes - off;
        if (n > 32768u) n = 32768u;
        r = fx_sha256_update(&body, raw + off, n);
        if (r != FX_OK) return r;
        off += n;
    }
    fx_sha256_final(&body, body_digest);
    if (memcmp(body_digest, raw + 72u, 32u) != 0) return FX_INTEGRITY;
    uint32_t data_start = FX_BOOTPKG_HEADER_BYTES + table_bytes;
    uint32_t max_end = data_start;
    r = parse_entries(raw, data_start, total_bytes, count, out->entries, &max_end);
    if (r != FX_OK) { memset(out, 0, sizeof(*out)); return r; }
    if (flags & FX_BOOTPKG_FLAG_MENU_CACHE) {
        if (menu_bytes < FX_BOOTPKG_MENU_HEADER_BYTES || menu_off < max_end ||
            menu_off > total_bytes || menu_bytes > total_bytes - menu_off ||
            memcmp(raw + menu_off, k_menu_magic, sizeof(k_menu_magic)) != 0) {
            memset(out, 0, sizeof(*out));
            return FX_BOUNDS;
        }
    }
    out->raw = (uint8_t *)raw;
    out->raw_bytes = raw_bytes;
    out->count = count;
    out->flags = flags;
    out->menu_offset = menu_off;
    out->menu_bytes = menu_bytes;
    memcpy(out->identity, identity, 32u);
    return FX_OK;
}

const uint8_t *fx_port_bootpkg_entry_data(const FxBootPkg *pkg, uint32_t index,
                                          uint32_t *size_out) {
    if (size_out) *size_out = 0u;
    if (!pkg || !pkg->raw || index >= pkg->count) return 0;
    const FxBootPkgEntry *e = &pkg->entries[index];
    if (size_out) *size_out = e->size;
    return pkg->raw + e->offset;
}

static int min_port_ok(uint32_t min_port_ver) {
    if (!min_port_ver) return 1;
    uint32_t port_ver = 0u;
#ifdef FX_PORT_VERSION_STR
    (void)fx_port_version_parse(FX_PORT_VERSION_STR, &port_ver);
#endif
    return port_ver && fx_port_version_compare(port_ver, min_port_ver) >= 0;
}

FxResult fx_port_preflight_header(const uint8_t *header, uint32_t available, uint32_t size,
                                  const uint8_t identity[32], uint64_t capabilities,
                                  FxDiscoveredModule *out) {
    FxModule meta;
    FxResult r = fx_module_preflight_metadata(header, available, size, identity, capabilities, &meta, 0);
    if (r != FX_OK) return r;
    if (!min_port_ok(meta.min_port_version)) return FX_CAPABILITY;
    if (meta.entry_abi != FX_MODULE_ENTRY_SERVICES && meta.entry_abi != FX_MODULE_ENTRY_NATIVE)
        return FX_CAPABILITY;
    if ((meta.required_capabilities & ~capabilities) != 0u) return FX_CAPABILITY;
    out->bytes = size;
    out->image_bytes = meta.bytes;
    out->required = (uint32_t)meta.required_capabilities;
    out->optional = meta.optional_capabilities;
    out->stacks = meta.stacks;
    out->entry_abi = meta.entry_abi;
    out->period_ms = meta.period_ms ? meta.period_ms : FX_MODULE_PERIOD_DEFAULT;
    out->budget_ms = meta.budget_ms ? meta.budget_ms : FX_MODULE_BUDGET_DEFAULT;
    return FX_OK;
}

FxResult fx_port_bootpkg_preflight(const FxBootPkg *pkg, uint32_t index,
                                   const uint8_t identity[32], uint64_t capabilities,
                                   FxDiscoveredModule *out) {
    if (!pkg || !pkg->raw || !identity || !out || index >= pkg->count) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    const FxBootPkgEntry *e = &pkg->entries[index];
    uint32_t want = e->size < FX_MODULE_HEADER_MAX ? e->size : FX_MODULE_HEADER_MAX;
    FxResult r = fx_port_preflight_header(pkg->raw + e->offset, want, e->size, identity, capabilities, out);
    if (r != FX_OK) return r;
    memcpy(out->id, e->stem, FX_BOOTPKG_NAME_BYTES);
    memcpy(out->file, e->file, FX_MODULE_FILE_BYTES);
    memcpy(out->digest, e->sha256, 32u);
    out->enabled = 1u;
    return FX_OK;
}

static FxResult mem_dir_ok(void *ctx) { (void)ctx; return FX_OK; }
static FxResult mem_dir_empty(void *ctx, FxModuleDirectoryEntry *out) {
    (void)ctx; (void)out; return FX_EMPTY;
}

int fx_port_same_file_name(const char *a, const char *b) {
    if (!a || !b) return 0;
    for (uint32_t i = 0u; i < FX_MODULE_FILE_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}

static FxResult mem_dir_read(void *ctx, const char *file, uint8_t *out,
                             uint32_t capacity, uint32_t *bytes) {
    const FxBootPkg *pkg = ctx;
    if (!bytes) return FX_ARGUMENT;
    *bytes = 0u;
    if (!pkg || !pkg->raw || !file || !out) return FX_ARGUMENT;
    for (uint32_t i = 0u; i < pkg->count; ++i) {
        const FxBootPkgEntry *e = &pkg->entries[i];
        if (!fx_port_same_file_name(file, e->file)) continue;
        if (capacity < e->size) return FX_BOUNDS;
        memcpy(out, pkg->raw + e->offset, e->size);
        *bytes = e->size;
        return FX_OK;
    }
    return FX_EMPTY;
}

void fx_port_bootpkg_mem_io(const FxBootPkg *pkg, FxModuleDirectory *io) {
    if (!io) return;
    *io = (FxModuleDirectory){(void *)pkg, mem_dir_ok, mem_dir_empty, mem_dir_ok, mem_dir_read};
}

#ifndef FX_BOOTPKG_HOST_TEST
static FxResult card_dir_open(void *context) {
    FxPortCardDir *d = context;
    d->fd = -1;
    char dir[32];
    fx_port_module_dir_path(dir, (uint32_t)sizeof(dir));
    uint32_t r = fx_port_card_dir_open(dir, &d->fd);
    return r == UINT32_C(0x80000010) ? FX_EMPTY : r || d->fd < 0 ? FX_IO : FX_OK;
}

static FxResult card_dir_next(void *context, FxModuleDirectoryEntry *out) {
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    FxPortCardDir *d = context;
    uint8_t data[0x220] __attribute__((aligned(8))) = {0};
    uint32_t r = fx_port_card_dir_next(d->fd, data);
    if (r == UINT32_C(0x80000030)) return FX_EMPTY;
    if (r) return FX_IO;
    memset(out, 0, sizeof(*out));
    out->attributes = data[0x20e];
    out->bytes = (uint64_t)rd_u32(data + 0x218) | ((uint64_t)rd_u32(data + 0x21c) << 32);
    fx_port_decode_module_dirent_name(data, out->name, FX_MODULE_FILE_BYTES);
    return FX_OK;
}

static FxResult card_dir_close(void *context) {
    FxPortCardDir *d = context;
    uint32_t r = FX_PORT_FN(FX_PORT_CARD_DIR_CLOSE, uint32_t (*)(int32_t))(d->fd);
    d->fd = -1;
    return r ? FX_CLOSE : FX_OK;
}

uint32_t fx_port_card_read_loop(int32_t fd, uint8_t *out, uint32_t target, uint32_t *bytes,
                                uint32_t max_calls, uint8_t *bounce, uint32_t bounce_cap) {
    uint32_t calls = 0u;
    FxPortRawCardReadFn raw_read = FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn);
    while (*bytes < target) {
        if (++calls > max_calls || fx_card_port_boot_aborted()) return 1u;
        uint32_t done = 0u, room = target - *bytes;
        uint32_t chunk = bounce && bounce_cap ? bounce_cap : FX_PORT_CARD_BOUNCE_BYTES;
        if (room > chunk) room = chunk;
        uint32_t err = (bounce && bounce_cap)
            ? fx_port_card_read_bounced_buf(raw_read, fd, out + *bytes, room, &done, bounce, bounce_cap)
            : fx_port_card_read_bounced(raw_read, fd, out + *bytes, room, &done);
        if (err || done > room) return 1u;
        *bytes += done;
        if (!done) break;
    }
    return 0u;
}

FxResult fx_port_card_module_read(void *context, const char *file, uint8_t *out,
                                  uint32_t capacity, uint32_t *bytes) {
    FxPortCardDir *directory = context;
    *bytes = 0u;
    if (!fx_service_name(file, FX_MODULE_FILE_BYTES, 1) || !capacity ||
        capacity > FX_NATIVE_MODULE_PACKAGE_LIMIT + 1u)
        return FX_ARGUMENT;
    char path[96];
    fx_port_module_file_path(path, (uint32_t)sizeof(path), file);
    int32_t fd = fx_port_card_open(path, 0, 0);
    FxCapacityClaim claim = fx_file_observe_open(directory->observer, fd);
    if (fd < 0) return FX_IO;
    uint32_t error = fx_port_card_read_loop(fd, out, capacity, bytes, FX_READ_CALL_LIMIT * 64u,
                                            directory->bounce, directory->bounce_cap);
    uint32_t closed = FX_PORT_FN(FX_PORT_CARD_CLOSE, uint32_t (*)(int32_t))(fd);
    fx_file_observe_close(directory->observer, &claim, closed);
    return closed ? FX_CLOSE : error ? FX_IO : FX_OK;
}

void fx_port_card_dir_io(FxPortCardDir *dir, FxModuleDirectory *io) {
    if (io) *io = (FxModuleDirectory){dir, card_dir_open, card_dir_next, card_dir_close, fx_port_card_module_read};
}

FxResult fx_port_bootpkg_load(FxBootPkg *out, const uint8_t identity[32],
                              FxFileObserver observer) {
    if (!out) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!identity) return FX_ARGUMENT;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    char path[96];
    fx_port_module_file_path(path, (uint32_t)sizeof(path), "BOOTPKG.BIN");
    int32_t fd = fx_port_card_open(path, 0, 0);
    FxCapacityClaim claim = fx_file_observe_open(observer, fd);
    if (fd < 0) return FX_EMPTY;
    uint8_t *bounce_raw = fx_port_allocate(32768u + 511u);
    uint8_t *bounce = bounce_raw ? (uint8_t *)(((uintptr_t)bounce_raw + 511u) & ~(uintptr_t)511u) : 0;
    uint8_t *raw = 0;
    FxResult r = bounce ? FX_OK : FX_BUDGET;
    uint8_t hdr[FX_BOOTPKG_HEADER_BYTES];
    uint32_t hdr_got = 0u, count = 0u, table_bytes = 0u, total_bytes = 0u;
    uint32_t flags = 0u, menu_off = 0u, menu_bytes = 0u;
    if (r == FX_OK) {
        if (fx_port_card_read_loop(fd, hdr, sizeof(hdr), &hdr_got, FX_READ_CALL_LIMIT, bounce, 32768u) ||
            hdr_got != sizeof(hdr))
            r = FX_IO;
    }
    if (r == FX_OK)
        r = check_header(hdr, hdr_got, identity, &count, &table_bytes,
                         &total_bytes, &flags, &menu_off, &menu_bytes);
    if (r == FX_OK) {
        raw = fx_port_allocate(total_bytes + 1u);
        if (!raw) r = FX_BUDGET;
    }
    if (r == FX_OK) {
        memcpy(raw, hdr, FX_BOOTPKG_HEADER_BYTES);
        uint32_t rest_want = (total_bytes - FX_BOOTPKG_HEADER_BYTES) + 1u;
        uint32_t rest_got = 0u;
        if (fx_port_card_read_loop(fd, raw + FX_BOOTPKG_HEADER_BYTES, rest_want, &rest_got,
                                   FX_READ_CALL_LIMIT * 64u, bounce, 32768u))
            r = FX_IO;
        else if (rest_got != total_bytes - FX_BOOTPKG_HEADER_BYTES)
            r = FX_BOUNDS;
    }
    uint32_t closed = FX_PORT_FN(FX_PORT_CARD_CLOSE, uint32_t (*)(int32_t))(fd);
    fx_file_observe_close(observer, &claim, closed);
    if (bounce_raw) fx_port_release(bounce_raw);
    if (closed) {
        if (raw) fx_port_release(raw);
        return FX_CLOSE;
    }
    if (fx_card_port_boot_aborted()) r = FX_INTERRUPTED;
    if (r == FX_OK) r = fx_port_bootpkg_parse(raw, total_bytes, identity, out);
    if (r != FX_OK) {
        if (raw) fx_port_release(raw);
        memset(out, 0, sizeof(*out));
    }
    return r;
}

void fx_port_bootpkg_release(FxBootPkg *pkg) {
    if (!pkg) return;
    if (pkg->raw) fx_port_release(pkg->raw);
    memset(pkg, 0, sizeof(*pkg));
}
#else
FxResult fx_port_bootpkg_load(FxBootPkg *out, const uint8_t identity[32],
                              FxFileObserver observer) {
    (void)identity; (void)observer;
    if (out) memset(out, 0, sizeof(*out));
    return FX_EMPTY;
}
void fx_port_bootpkg_release(FxBootPkg *pkg) {
    if (pkg) memset(pkg, 0, sizeof(*pkg));
}
#endif
