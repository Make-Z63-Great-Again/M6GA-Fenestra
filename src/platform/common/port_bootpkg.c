#include "port_bootpkg_wire.h"
#include "fenestra_resources.h"
#include "port_card_dma.h"
#ifndef FX_BOOTPKG_HOST_TEST
#include "port_state.h"
#endif

#ifdef FX_CARD_PORT_INPUTS
extern int fx_card_port_boot_aborted(void);
#else
static int fx_card_port_boot_aborted(void) { return 0; }
#endif

static const uint8_t k_menu_magic[8] = {'F', 'X', 'M', 'C', '0', '1', 0, 0};

static void reset_package(FxBootPkg *p) {
    uint32_t gated = p->static_gates;
    memset(p, 0, sizeof(*p));
    p->static_gates = gated;
}

static FxResult parse_entries(const uint8_t *raw, uint32_t total_bytes, FxBootPkg *out) {
    uint32_t count = out->count;
    uint32_t data_start = FX_BOOTPKG_HEADER_BYTES + count * FX_BOOTPKG_ENTRY_BYTES;
    if (out->static_gates) data_start += out->menu_bytes;
    FxBootPkgEntry *entries = out->entries;
    uint32_t max_end = data_start;
    for (uint32_t i = 0u; i < count; ++i) {
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        const uint8_t *rec = raw + FX_BOOTPKG_HEADER_BYTES + i * FX_BOOTPKG_ENTRY_BYTES;
        FxBootPkgEntry *e = &entries[i];
        if (!fx_bootpkg_parse_stem(rec, e->stem, e->file)) return FX_INTEGRITY;
        for (uint32_t j = 0u; j < i; ++j)
            if (memcmp(entries[j].stem, e->stem, FX_BOOTPKG_NAME_BYTES) == 0)
                return FX_INTEGRITY;
        e->offset = fx_bootpkg_rd_u32(rec + 32u);
        e->size = fx_bootpkg_rd_u32(rec + 36u);
        e->flags = fx_bootpkg_rd_u32(rec + 40u);
        e->mtime_kind = fx_bootpkg_rd_u32(rec + 44u);
        e->mtime = fx_bootpkg_rd_u64(rec + 48u);
        if (fx_bootpkg_rd_u64(rec + 56u) != 0u) return FX_BOUNDS;
        if (e->size <= FX_MODULE_HEADER || e->size > FX_NATIVE_MODULE_PACKAGE_LIMIT)
            return FX_BOUNDS;
        if (e->offset < data_start || e->offset > total_bytes ||
            e->size > total_bytes - e->offset)
            return FX_BOUNDS;
        uint32_t end = e->offset + e->size;
        memcpy(e->sha256, rec + 64u, 32u);
        if (out->static_gates) {
            static const uint8_t zero[32] = {0};
            if (e->offset != max_end || e->flags || e->mtime_kind || e->mtime ||
                memcmp(rec + 96u, zero, sizeof(zero))) return FX_BOUNDS;
            max_end = (end + 3u) & ~3u;
            continue;
        }
        for (uint32_t j = 0u; j < i; ++j) {
            uint32_t prev_end = entries[j].offset + entries[j].size;
            if (e->offset < prev_end && entries[j].offset < end) return FX_BOUNDS;
        }
        if (end > max_end) max_end = end;
    }
    if (out->static_gates) return max_end == total_bytes ? FX_OK : FX_BOUNDS;
    if ((out->flags & FX_BOOTPKG_FLAG_MENU_CACHE) &&
        (out->menu_bytes < FX_BOOTPKG_MENU_HEADER_BYTES || out->menu_offset < max_end ||
         out->menu_offset > total_bytes || out->menu_bytes > total_bytes - out->menu_offset))
        return FX_BOUNDS;
    return FX_OK;
}

static FxResult parse_static_directory(const uint8_t *raw, uint32_t total, FxBootPkg *p) {
    uint8_t digest[32];
    fx_sha256(raw + FX_BOOTPKG_HEADER_BYTES, p->menu_offset + p->menu_bytes - FX_BOOTPKG_HEADER_BYTES, digest);
    if (memcmp(digest, raw + 72u, 32u)) return FX_INTEGRITY;
    FxResult r = parse_entries(raw, total, p);
    if (r != FX_OK) return r;
    return fx_bootpkg_check_menu(raw + p->menu_offset, p);
}

static FxResult verify_payload(const FxBootPkgEntry *e, const uint8_t *data) {
    static const uint8_t portable[32] = FX_MODULE_PORTABLE_IDENTITY_INIT;
    uint8_t digest[32];
    fx_sha256(data, e->size, digest);
    if (memcmp(digest, e->sha256, sizeof(digest))) return FX_INTEGRITY;
    /* Supplying the portable identity as the sole target also excludes native entries. */
    return fx_module_preflight_header(data, e->size, portable, FX_SDK_CAPS, 0, 0);
}

FxResult fx_port_bootpkg_parse(const uint8_t *raw, uint32_t raw_bytes,
                               const uint8_t identity[32], FxBootPkg *out) {
    if (!out) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (raw) out->static_gates = fx_bootpkg_static_header(raw, raw_bytes);
    if (!raw || !identity || raw_bytes < FX_BOOTPKG_HEADER_BYTES ||
        raw_bytes > FX_BOOTPKG_MAX_BYTES)
        return FX_ARGUMENT;
    uint32_t total_bytes = 0u;
    FxResult r = fx_bootpkg_check_header(raw, raw_bytes, identity, out, &total_bytes);
    if (r == FX_OK && total_bytes != raw_bytes) r = FX_BOUNDS;
    if (r == FX_OK && out->static_gates) r = parse_static_directory(raw, total_bytes, out);
    else if (r == FX_OK) {
        r = parse_entries(raw, total_bytes, out);
        if (r == FX_OK && (out->flags & FX_BOOTPKG_FLAG_MENU_CACHE) &&
            memcmp(raw + out->menu_offset, k_menu_magic, sizeof(k_menu_magic))) r = FX_BOUNDS;
    }
    if (r != FX_OK) { reset_package(out); return r; }
    out->raw = (uint8_t *)raw;
    out->raw_bytes = raw_bytes;
    return FX_OK;
}

const uint8_t *fx_port_bootpkg_entry_data(const FxBootPkg *pkg, uint32_t index,
                                          uint32_t *size_out) {
    if (size_out) *size_out = 0u;
    if (!pkg || !pkg->raw || index >= pkg->count) return 0;
    if (pkg->static_gates && !fx_bootpkg_row_matches(pkg, index)) return 0;
    const FxBootPkgEntry *e = &pkg->entries[index];
    if (e->offset < pkg->raw_offset || e->size > pkg->raw_bytes ||
        e->offset - pkg->raw_offset > pkg->raw_bytes - e->size) return 0;
    const uint8_t *data = pkg->raw + (e->offset - pkg->raw_offset);
    if (pkg->static_gates && !pkg->directory && verify_payload(e, data) != FX_OK) return 0;
    if (size_out) *size_out = e->size;
    return data;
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
    out->bytes = (uint64_t)fx_bootpkg_rd_u32(data + 0x218) | ((uint64_t)fx_bootpkg_rd_u32(data + 0x21c) << 32);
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
#define SNAPSHOT_BYTES (64u * 1024u)

static FxResult pkg_open(FxBootPkg *p) {
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    /* The packager puts BOOTPKG beside BOOT.BIN even with loose WLMs in PLUGINS. */
    char path[96] = "A:\\FENESTRA\\BOOTPKG.BIN";
    path[0] = fx_port_active_drive();
    p->fd = fx_port_card_open(path, 0, 0);
    if (p->fd < 0) {
        char alt[96];
        fx_port_module_file_path(alt, (uint32_t)sizeof(alt), "BOOTPKG.BIN");
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        if (!fx_port_same_file_name(path, alt)) p->fd = fx_port_card_open(alt, 0, 0);
    }
    p->claim = fx_file_observe_open(p->observer, p->fd);
    p->position = p->buffered = p->consumed = 0u;
    if (p->fd >= 0) return FX_OK;
    return (uint32_t)p->fd == UINT32_C(0x80000010) || (uint32_t)p->fd == UINT32_C(0x80001001) ? FX_EMPTY : FX_IO;
}

static FxResult pkg_close(FxBootPkg *p) {
    if (p->fd < 0) return FX_OK;
    uint32_t closed = FX_PORT_CLOSE_FILE(p->fd);
    fx_file_observe_close(p->observer, &p->claim, closed);
    p->fd = -1;
    return closed ? FX_CLOSE : FX_OK;
}

static FxResult pkg_header(FxBootPkg *p, uint8_t *dst) {
    /* Identify v2 before any heap allocation or speculative 32 KiB read. */
    _Alignas(512) uint8_t bounce[FX_BOOTPKG_HEADER_BYTES];
    uint32_t err = fx_port_card_read_loop(p->fd, dst, FX_BOOTPKG_HEADER_BYTES, &p->position,
                                         FX_BOOTPKG_HEADER_BYTES, bounce, sizeof(bounce));
    p->static_gates = fx_bootpkg_static_header(dst, p->position);
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (err) return FX_IO;
    return p->position == FX_BOOTPKG_HEADER_BYTES ? FX_OK : FX_BOUNDS;
}

static FxResult pkg_seek(FxBootPkg *p, uint32_t whence, uint32_t expected) {
    typedef uint32_t (*Seek64)(int32_t, int64_t, uint32_t, uint64_t *);
    const FxPlatform *platform = fx_port_platform();
    if (!platform || !platform->bindings) return FX_CAPABILITY;
    for (uint32_t i = 0u; i < platform->count; ++i) {
        const FxNamedBinding *b = platform->bindings + i;
        if (b->kind != FX_BIND_FUNCTION || b->abi != FX_CALL_U64_8 || !b->address ||
            !fx_port_same_file_name(b->name, "camera.card.seek64")) continue;
        if (fx_port_media_removed() || fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        uint64_t pos = UINT64_MAX;
        uint32_t ok = ((Seek64)(uintptr_t)b->address)(p->fd, whence == FX_SEEK_END ? 0 : expected,
                                                     whence, &pos);
        if (fx_port_media_removed() || fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        if (ok != 1u) return FX_IO;
        if (pos != expected) return whence == FX_SEEK_END ? FX_BOUNDS : FX_IO;
        p->buffered = p->consumed = 0u;
        return FX_OK;
    }
    return FX_CAPABILITY;
}

static FxResult pkg_read(FxBootPkg *p, uint8_t *dst, uint32_t size, int eof) {
    uint8_t *bounce = (uint8_t *)(((uintptr_t)p->bounce_raw + 511u) & ~(uintptr_t)511u);
    /* V1 keeps the unread tail. V2 never reads past the requested range. */
    for (uint32_t calls = 0u; size || eof; ) {
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        if (p->consumed == p->buffered) {
            if (++calls > FX_READ_CALL_LIMIT * 64u) return FX_IO;
            p->consumed = 0u;
            uint32_t want = p->static_gates && size < READ_BYTES ? size : READ_BYTES;
            uint32_t error = fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                                        p->fd, bounce, want, &p->buffered);
            if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
            if (error) return FX_IO;
            if (!p->buffered) return size ? FX_BOUNDS : FX_OK;
        }
        if (!size) return FX_BOUNDS;
        uint32_t n = p->buffered - p->consumed;
        if (n > size) n = size;
        memcpy(dst, bounce + p->consumed, n);
        dst += n;
        size -= n;
        p->consumed += n;
        p->position += n;
    }
    return FX_OK;
}

static FxResult start_static(FxBootPkg *p, const uint8_t *header, uint32_t total) {
    uint32_t bytes = p->menu_offset + p->menu_bytes;
    p->directory = fx_port_allocate(bytes);
    if (!p->directory) return FX_BUDGET;
    memcpy(p->directory, header, FX_BOOTPKG_HEADER_BYTES);
    FxResult r = pkg_read(p, p->directory + FX_BOOTPKG_HEADER_BYTES, bytes - FX_BOOTPKG_HEADER_BYTES, 0);
    if (r == FX_OK) r = pkg_seek(p, FX_SEEK_END, total);
    if (r == FX_OK) r = parse_static_directory(p->directory, total, p);
    return r;
}

static FxResult advance_static(FxBootPkg *p, const FxBootPkgEntry *e) {
    if (!p->bounce_raw || p->fd < 0) return FX_STATE;
    p->raw_bytes = 0u;
    FxResult r = pkg_seek(p, FX_SEEK_SET, e->offset);
    if (r != FX_OK) return r;
    if (!p->raw || p->window < e->size) {
        if (p->raw) fx_port_release(p->raw);
        p->raw = fx_port_allocate(e->size);
        p->window = p->raw ? e->size : 0u;
        if (!p->raw) return FX_BUDGET;
    }
    r = pkg_read(p, p->raw, e->size, 0);
    if (r == FX_OK) r = verify_payload(e, p->raw);
    if (r == FX_OK && fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    if (r == FX_OK) { p->raw_offset = e->offset; p->raw_bytes = e->size; }
    return r;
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
    if (!p || i >= p->count) return FX_ARGUMENT;
    const FxBootPkgEntry *e = p->entries + i;
    if (p->static_gates && !fx_bootpkg_row_matches(p, i)) return FX_INTEGRITY;
    if (fx_port_bootpkg_entry_data(p, i, 0)) return FX_OK;
    if (p->static_gates) return p->directory ? advance_static(p, e) : FX_INTEGRITY;
    if (!p->raw) return FX_ARGUMENT;
    if (!p->window || !p->bounce_raw) return FX_STATE;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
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

static FxResult read_package(FxBootPkg *out, const uint8_t identity[32], FxFileObserver observer,
                             const uint8_t *expected) {
    if (!out) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!identity) return FX_ARGUMENT;
    out->observer = observer;
    out->fd = -1;
    FxResult r = pkg_open(out);
    uint8_t prefix[FX_BOOTPKG_HEADER_BYTES + FX_BOOTPKG_MAX_ENTRIES * FX_BOOTPKG_ENTRY_BYTES];
    uint32_t total = 0u;
    if (r == FX_OK) r = pkg_header(out, prefix);
    if (r == FX_OK) r = fx_bootpkg_check_header(prefix, FX_BOOTPKG_HEADER_BYTES, identity, out, &total);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxPortState *s = fx_port_state();
    _Static_assert(sizeof(s->retained_header) == FX_BOOTPKG_HEADER_BYTES, "retained package header");
    if (!expected && s && r != FX_INTERRUPTED && r != FX_BUDGET &&
        package_changed(s->retained_header, r == FX_OK ? prefix : 0)) {
        FxResult closed = pkg_close(out);
        fx_port_latch_loss(fx_port_core_startup(s));
        reset_package(out);
        return closed == FX_OK ? FX_INTERRUPTED : closed;
    }
#endif
    if (r == FX_OK && expected && (!out->static_gates || memcmp(expected, prefix, FX_BOOTPKG_HEADER_BYTES)))
        r = FX_STALE;
    if (r == FX_OK) {
        out->bounce_raw = fx_port_allocate(READ_BYTES + 511u);
        if (!out->bounce_raw) r = FX_BUDGET;
    }
    if (r == FX_OK && out->static_gates) {
        r = start_static(out, prefix, total);
        if (r == FX_OK) return FX_OK;
    }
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
        if (out->directory) fx_port_release(out->directory);
        reset_package(out);
    }
    return r;
}

FxResult fx_port_bootpkg_load(FxBootPkg *out, const uint8_t identity[32], FxFileObserver observer) {
    return read_package(out, identity, observer, 0);
}

FxResult fx_port_bootpkg_reopen(FxBootPkg *out, const uint8_t identity[32], FxFileObserver observer,
                                const uint8_t expected[FX_BOOTPKG_HEADER_BYTES]) {
    if (!expected) return FX_ARGUMENT;
    return read_package(out, identity, observer, expected);
}

void fx_port_bootpkg_release(FxBootPkg *pkg) {
    if (!pkg) return;
    (void)fx_port_bootpkg_finish(pkg);
    if (pkg->raw && (!pkg->static_gates || pkg->directory)) fx_port_release(pkg->raw);
    if (pkg->directory) fx_port_release(pkg->directory);
    reset_package(pkg);
}
#else
FxResult fx_port_bootpkg_load(FxBootPkg *out, const uint8_t identity[32],
                              FxFileObserver observer) {
    (void)identity; (void)observer;
    if (out) memset(out, 0, sizeof(*out));
    return FX_EMPTY;
}
void fx_port_bootpkg_release(FxBootPkg *pkg) {
    if (pkg) reset_package(pkg);
}
#endif
