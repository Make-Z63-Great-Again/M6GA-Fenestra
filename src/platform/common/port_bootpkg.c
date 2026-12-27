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
                             const uint8_t identity[32], FxBootPkg *out, uint32_t *total) {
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
    out->count = count;
    out->flags = flags;
    out->menu_offset = rd_u32(hdr + 116u);
    out->menu_bytes = rd_u32(hdr + 120u);
    if (flags & FX_BOOTPKG_FLAG_FONT) {
        uint32_t size = rd_u32(hdr + 124u);
        if (size < 52u || size > total_bytes - 32u) return FX_BOUNDS;
        out->asset_offset = total_bytes - 32u - size;
        out->asset_bytes = size;
    }
    memcpy(out->identity, identity, 32u);
    *total = total_bytes;
    return FX_OK;
}

static FxResult parse_entries(const uint8_t *raw, uint32_t total_bytes, FxBootPkg *out) {
    uint32_t count = out->count;
    uint32_t data_start = FX_BOOTPKG_HEADER_BYTES + count * FX_BOOTPKG_ENTRY_BYTES;
    FxBootPkgEntry *entries = out->entries;
    uint32_t max_end = data_start;
    if (out->asset_bytes) total_bytes = out->asset_offset;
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
        /* Retain the digest for privileged resident modules. */
        memcpy(e->sha256, rec + 64u, 32u);
    }
    if ((out->flags & FX_BOOTPKG_FLAG_MENU_CACHE) &&
        (out->menu_bytes < FX_BOOTPKG_MENU_HEADER_BYTES || out->menu_offset < max_end ||
         out->menu_offset > total_bytes || out->menu_bytes > total_bytes - out->menu_offset))
        return FX_BOUNDS;
    return FX_OK;
}

FxResult fx_port_bootpkg_parse(const uint8_t *raw, uint32_t raw_bytes,
                               const uint8_t identity[32], FxBootPkg *out) {
    if (!out) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!raw || !identity || raw_bytes < FX_BOOTPKG_HEADER_BYTES ||
        raw_bytes > FX_BOOTPKG_MAX_BYTES)
        return FX_ARGUMENT;
    uint32_t total_bytes = 0u;
    FxResult r = check_header(raw, raw_bytes, identity, out, &total_bytes);
    if (r == FX_OK && total_bytes != raw_bytes) r = FX_BOUNDS;
    if (r == FX_OK) r = parse_entries(raw, total_bytes, out);
    if (r != FX_OK) { memset(out, 0, sizeof(*out)); return r; }
    if ((out->flags & FX_BOOTPKG_FLAG_MENU_CACHE) &&
        memcmp(raw + out->menu_offset, k_menu_magic, sizeof(k_menu_magic))) {
        memset(out, 0, sizeof(*out));
        return FX_BOUNDS;
    }
    out->raw = (uint8_t *)raw;
    out->raw_bytes = raw_bytes;
    return FX_OK;
}

const uint8_t *fx_port_bootpkg_entry_data(const FxBootPkg *pkg, uint32_t index,
                                          uint32_t *size_out) {
    if (size_out) *size_out = 0u;
    if (!pkg || !pkg->raw || index >= pkg->count) return 0;
    const FxBootPkgEntry *e = &pkg->entries[index];
    if (e->offset < pkg->raw_offset || e->size > pkg->raw_bytes ||
        e->offset - pkg->raw_offset > pkg->raw_bytes - e->size) return 0;
    if (size_out) *size_out = e->size;
    return pkg->raw + (e->offset - pkg->raw_offset);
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
    const uint8_t *data = fx_port_bootpkg_entry_data(pkg, index, 0);
    if (!data) return FX_BOUNDS;
    FxResult r = fx_port_preflight_header(data, want, e->size, identity, capabilities, out);
    if (r != FX_OK) return r;
    memcpy(out->id, e->stem, FX_BOOTPKG_NAME_BYTES);
    memcpy(out->file, e->file, FX_MODULE_FILE_BYTES);
    if (out->entry_abi == FX_MODULE_ENTRY_SERVICES) out->preflight_only = 1u;
    else memcpy(out->digest, e->sha256, 32u);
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
        const uint8_t *data = fx_port_bootpkg_entry_data(pkg, i, 0);
        if (!data) return FX_BOUNDS;
        memcpy(out, data, e->size);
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
    if (fx_port_media_removed()) return FX_INTERRUPTED;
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
    uint32_t r = fx_port_media_removed() || FX_PORT_FN(FX_PORT_CARD_DIR_CLOSE, uint32_t (*)(int32_t))(d->fd);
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
    uint32_t closed = FX_PORT_CLOSE_FILE(fd);
    fx_file_observe_close(directory->observer, &claim, closed);
    return closed ? FX_CLOSE : error ? FX_IO : FX_OK;
}

void fx_port_card_dir_io(FxPortCardDir *dir, FxModuleDirectory *io) {
    if (io) *io = (FxModuleDirectory){dir, card_dir_open, card_dir_next, card_dir_close, fx_port_card_module_read};
}

/* Each window stays immutable until its workers finish staging. */
#define READ_BYTES 32768u
#define BULK_BYTES (512u * 1024u)
#define SNAPSHOT_BYTES (64u * 1024u)

static FxResult pkg_open(FxBootPkg *p) {
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    /* The packager puts BOOTPKG beside BOOT.BIN even with loose WLMs in PLUGINS. */
    char path[96] = "A:\\FENESTRA\\BOOTPKG.BIN";
    path[0] = fx_port_active_drive();
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
    FxPortState *state = fx_port_state();
    uint64_t begin = fx_load_ticks_now();
#endif
    p->fd = fx_port_card_open(path, 0, 0);
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
    if (state) {
        state->package_timing.open += fx_load_ticks_now() - begin;
        ++state->package_timing.open_calls;
    }
#endif
    if (p->fd < 0) {
        char alt[96];
        fx_port_module_file_path(alt, (uint32_t)sizeof(alt), "BOOTPKG.BIN");
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        if (!fx_port_same_file_name(path, alt)) {
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
            begin = fx_load_ticks_now();
#endif
            p->fd = fx_port_card_open(alt, 0, 0);
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
            if (state) {
                state->package_timing.open += fx_load_ticks_now() - begin;
                ++state->package_timing.open_calls;
            }
#endif
        }
    }
    p->claim = fx_file_observe_open(p->observer, p->fd);
    p->position = p->buffered = p->consumed = 0u;
    if (p->fd >= 0) return FX_OK;
    return (uint32_t)p->fd == UINT32_C(0x80000010) || (uint32_t)p->fd == UINT32_C(0x80001001) ? FX_EMPTY : FX_IO;
}

static FxResult pkg_close(FxBootPkg *p) {
    if (p->fd < 0) return FX_OK;
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
    FxPortState *state = fx_port_state();
    uint64_t begin = fx_load_ticks_now();
#endif
    uint32_t closed = FX_PORT_CLOSE_FILE(p->fd);
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
    if (state) {
        state->package_timing.close += fx_load_ticks_now() - begin;
        ++state->package_timing.close_calls;
    }
#endif
    fx_file_observe_close(p->observer, &p->claim, closed);
    p->fd = -1;
    return closed ? FX_CLOSE : FX_OK;
}

static uint8_t *aligned_buffer(FxBootPkg *p) {
    return (uint8_t *)(((uintptr_t)p->bounce_raw + 511u) & ~(uintptr_t)511u);
}

/* The prefix is drained. Keep the original buffer if larger allocations fail. */
static void size_stream_buffer(FxBootPkg *p) {
    uint32_t remaining = p->asset_offset + p->asset_bytes + 32u - p->position;
    uint32_t cap = BULK_BYTES;
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxPortState *s = fx_port_state();
    if (s && s->warm_count) cap = 65536u; /* Avoid reading through a retained font. */
#endif
    for (; cap > READ_BYTES; cap /= 2u) {
        if (remaining <= cap / 2u) continue;
        uint8_t *bulk = fx_port_allocate(cap + 511u);
        if (!bulk) continue;
        fx_port_release(p->bounce_raw);
        p->bounce_raw = bulk;
        break;
    }
    p->read_bytes = cap;
}

static FxResult pkg_read(FxBootPkg *p, uint8_t *dst, uint32_t size, int eof) {
    /* Keep the unread tail across header, table, padding and worker windows. */
    for (uint32_t calls = 0u; size || eof; ) {
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        if (p->consumed == p->buffered) {
            if (++calls > FX_READ_CALL_LIMIT * 64u) return FX_IO;
            if (p->window && p->asset_bytes && !p->read_bytes) size_stream_buffer(p);
            p->consumed = 0u;
            ++p->reads;
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
            FxPortState *state = fx_port_state();
            uint64_t begin = fx_load_ticks_now();
#endif
            uint32_t error = fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                p->fd, aligned_buffer(p), p->read_bytes ? p->read_bytes : READ_BYTES, &p->buffered);
#if defined(FX_Z63_SHUTDOWN_CLEANUP) && !defined(FX_BOOTPKG_HOST_TEST)
            if (state) {
                state->package_timing.read += fx_load_ticks_now() - begin;
                ++state->package_timing.read_calls;
            }
#endif
            if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
            if (error) return FX_IO;
            if (!p->buffered) return size ? FX_BOUNDS : FX_OK;
        }
        if (!size) return FX_BOUNDS;
        uint32_t n = p->buffered - p->consumed;
        if (n > size) n = size;
        if (dst) {
            memcpy(dst, aligned_buffer(p) + p->consumed, n);
            dst += n;
        }
        size -= n;
        p->consumed += n;
        p->position += n;
    }
    return FX_OK;
}

/* Drain padding and optional menu data without touching the last worker window. */
FxResult fx_port_bootpkg_read_asset(FxBootPkg *p, uint8_t *dst, uint32_t bytes) {
    if (!p || !dst || !bytes || bytes != p->asset_bytes || !p->raw) return FX_ARGUMENT;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    uint8_t expected[32], actual[32];
    if (p->window) {
        if (!p->bounce_raw || p->fd < 0 || p->position > p->asset_offset) return FX_STATE;
        FxResult r = pkg_read(p, 0, p->asset_offset - p->position, 0);
        if (r == FX_OK) r = pkg_read(p, dst, bytes, 0);
        if (r == FX_OK) r = pkg_read(p, expected, sizeof(expected), 0);
        if (r != FX_OK) return r;
    } else {
        memcpy(dst, p->raw + p->asset_offset, bytes);
        memcpy(expected, p->raw + p->asset_offset + bytes, sizeof(expected));
    }
    fx_sha256(dst, bytes, actual);
    return memcmp(actual, expected, sizeof(actual)) ? FX_INTEGRITY : FX_OK;
}

static FxResult start_stream(FxBootPkg *p, uint8_t *prefix, uint32_t total) {
    uint32_t table = p->count * FX_BOOTPKG_ENTRY_BYTES;
    FxResult r = pkg_read(p, prefix + FX_BOOTPKG_HEADER_BYTES, table, 0);
    if (r == FX_OK) r = parse_entries(prefix, total, p);
    if (r != FX_OK) return r;
    p->window = READ_BYTES;
    for (uint32_t i = 0; i < p->count; ++i)
        if (p->entries[i].size > p->window) p->window = p->entries[i].size;
    p->raw = fx_port_allocate(p->window + 1u);
    if (!p->raw) return FX_BUDGET;
    return FX_OK;
}

FxResult fx_port_bootpkg_advance(FxBootPkg *p, uint32_t i) {
    if (!p || i >= p->count || !p->raw) return FX_ARGUMENT;
    if (fx_port_bootpkg_entry_data(p, i, 0)) return FX_OK;
    if (!p->window || !p->bounce_raw) return FX_STATE;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    const FxBootPkgEntry *e = p->entries + i;
    if (p->fd >= 0 && p->position > e->offset && pkg_close(p) != FX_OK) return FX_CLOSE;
    if (p->fd < 0) {
        FxResult r = pkg_open(p);
        if (r != FX_OK) return r == FX_EMPTY ? FX_IO : r;
    }
    p->raw_bytes = 0u;
    while (p->position < e->offset) {
        uint32_t n = e->offset - p->position;
        FxResult r = pkg_read(p, p->raw, n > READ_BYTES ? READ_BYTES : n, 0);
        if (r != FX_OK) return r;
    }
    uint32_t end = e->offset + e->size;
    for (uint32_t j = i + 1u; j < p->count; ++j) {
        const FxBootPkgEntry *next = p->entries + j;
        if (next->offset < end || next->offset + next->size - e->offset > p->window) break;
        end = next->offset + next->size;
    }
    FxResult r = pkg_read(p, p->raw, end - e->offset, 0);
    if (r == FX_OK) { p->raw_offset = e->offset; p->raw_bytes = end - e->offset; }
    return r;
}

FxResult fx_port_bootpkg_finish(FxBootPkg *p) {
    if (!p || !p->bounce_raw) return FX_OK;
    FxResult r = pkg_close(p);
    fx_port_release(p->bounce_raw);
    p->bounce_raw = 0;
    return r;
}

/* Compare the already buffered header across a retained power cycle. It is a
 * package change indicator, not authentication or physical card identity. */
#if defined(FX_Z63_SHUTDOWN_CLEANUP) || defined(FX_BOOTPKG_SESSION_TEST)
static int package_changed(uint8_t saved[FX_BOOTPKG_HEADER_BYTES], const uint8_t *header) {
    if (saved[0]) return !header || memcmp(saved, header, FX_BOOTPKG_HEADER_BYTES) != 0;
    if (header) memcpy(saved, header, FX_BOOTPKG_HEADER_BYTES);
    return 0;
}
#endif

FxResult fx_port_bootpkg_load(FxBootPkg *out, const uint8_t identity[32], FxFileObserver observer) {
    if (!out) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!identity) return FX_ARGUMENT;
    out->observer = observer;
    out->fd = -1;
    FxResult r = pkg_open(out);
    if (r == FX_OK) out->bounce_raw = fx_port_allocate(READ_BYTES + 511u);
    uint8_t prefix[FX_BOOTPKG_HEADER_BYTES + FX_BOOTPKG_MAX_ENTRIES * FX_BOOTPKG_ENTRY_BYTES];
    uint32_t total = 0u;
    if (r == FX_OK) r = out->bounce_raw ? pkg_read(out, prefix, FX_BOOTPKG_HEADER_BYTES, 0) : FX_BUDGET;
    if (r == FX_OK) r = check_header(prefix, FX_BOOTPKG_HEADER_BYTES, identity, out, &total);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxPortState *s = fx_port_state();
    _Static_assert(sizeof(s->retained_header) == FX_BOOTPKG_HEADER_BYTES, "retained package header");
    if (s && r != FX_INTERRUPTED && r != FX_BUDGET &&
        package_changed(s->retained_header, r == FX_OK ? prefix : 0)) {
        FxResult closed = fx_port_bootpkg_finish(out);
        fx_port_latch_loss(fx_port_core_startup(s));
        memset(out, 0, sizeof(*out));
        return closed == FX_OK ? FX_INTERRUPTED : closed;
    }
#endif
    if (r == FX_OK && total <= SNAPSHOT_BYTES) out->raw = fx_port_allocate(total + 1u);
    if (r == FX_OK && out->raw) {
        memcpy(out->raw, prefix, FX_BOOTPKG_HEADER_BYTES);
        r = pkg_read(out, out->raw + FX_BOOTPKG_HEADER_BYTES, total - FX_BOOTPKG_HEADER_BYTES, 1);
    } else if (r == FX_OK) {
        r = start_stream(out, prefix, total);
        if (r == FX_OK) return FX_OK;
    }
    if (pkg_close(out) != FX_OK) r = FX_CLOSE;
    uint8_t *raw = out->raw;
    (void)fx_port_bootpkg_finish(out);
    if (r == FX_OK) r = fx_port_bootpkg_parse(raw, total, identity, out);
    if (r != FX_OK) {
        if (raw) fx_port_release(raw);
        memset(out, 0, sizeof(*out));
    }
    return r;
}

void fx_port_bootpkg_release(FxBootPkg *pkg) {
    if (!pkg) return;
    (void)fx_port_bootpkg_finish(pkg);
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
