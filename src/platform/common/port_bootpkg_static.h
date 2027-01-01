#ifndef FENESTRA_PORT_BOOTPKG_STATIC_H
#define FENESTRA_PORT_BOOTPKG_STATIC_H
#include "fenestra_load_sequence.h"

static FxResult start_static(FxBootPkg *p, const uint8_t *header, uint32_t total) {
    uint32_t bytes = p->directory_bytes;
    p->directory = fx_port_allocate(bytes);
    if (!p->directory) return FX_BUDGET;
    memcpy(p->directory, header, FX_BOOTPKG_HEADER_BYTES);
    FxResult r = pkg_read(p, p->directory + FX_BOOTPKG_HEADER_BYTES, bytes - FX_BOOTPKG_HEADER_BYTES, 0);
    if (r == FX_OK) r = pkg_seek(p, FX_SEEK_END, total);
    p->total_bytes = total;
    if (r == FX_OK) r = parse_static_directory(p->directory, total, p);
    return r;
}

#define BOOT_PRELOAD_MAX (2u * 1024u * 1024u)

static FxResult read_aligned_range(FxBootPkg *p, uint8_t *dst, uint32_t bytes, uint32_t limit) {
    /* Bounce only an unaligned destination or a short read's tail. */
    uint32_t got = 0u;
    if (!((uintptr_t)dst & 511u) && bytes <= limit) {
        ++p->reads;
        uint32_t err = fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                                  p->fd, dst, bytes, &got);
        if (fx_card_port_boot_aborted() || fx_port_media_removed()) return FX_INTERRUPTED;
        if (err || !got) return FX_IO;
        p->position += got;
    }
    return got < bytes ? pkg_read(p, dst + got, bytes - got, 0) : FX_OK;
}

/* The header and directory have already been read and the file length checked. */
FxResult fx_port_bootpkg_preload(FxBootPkg *p) {
    if (!p || !p->static_gates || !p->directory || p->raw || !p->bounce_raw || p->fd < 0)
        return FX_STATE;
    uint32_t bytes = p->asset_offset - p->directory_bytes + p->asset_bytes;
    if (!p->launch || bytes > BOOT_PRELOAD_MAX) return FX_OK;
    if (fx_card_port_boot_aborted() || fx_port_media_removed()) return FX_INTERRUPTED;
    uint8_t *buf = fx_port_allocate(bytes + 511u + 128u);
    if (!buf) return FX_OK; /* Keep the verified sparse reader on a tight heap. */
    uint32_t pad = 64u + (uint32_t)(-(uintptr_t)(buf + 64u) & 511u);
    p->reads = p->seeks = 0u;
    uint64_t start = fx_load_ticks_now();
    FxResult r = pkg_seek(p, FX_SEEK_SET, p->directory_bytes);
    uint64_t seek_end = fx_load_ticks_now();
    if (r == FX_OK) r = read_aligned_range(p, buf + pad, bytes, BOOT_PRELOAD_MAX);
    uint64_t read_end = fx_load_ticks_now();
    if (fx_port_bootpkg_finish(p) != FX_OK) r = FX_CLOSE;
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    FxPortState *s = fx_port_state();
    if (s) {
        s->boot_timing.preload_seek = seek_end - start;
        s->boot_timing.preload_read = read_end - seek_end;
        s->boot_timing.preload_close = fx_load_ticks_now() - read_end;
        s->boot_timing.preload_bytes = p->position - p->directory_bytes;
    }
#else
    (void)start; (void)seek_end; (void)read_end;
#endif
    if (r == FX_OK && (fx_card_port_boot_aborted() || fx_port_media_removed())) r = FX_INTERRUPTED;
    if (r != FX_OK) { fx_port_release(buf); return r; }
    p->raw = buf;
    p->preload_pad = pad;
    p->window = bytes;
    return FX_OK;
}

FxResult fx_port_bootpkg_drop_preload(FxBootPkg *p) {
    if (!p || !p->static_gates || !p->preload_pad || !p->raw || !p->directory)
        return FX_STATE;
    if (p->total_bytes < p->directory_bytes) return FX_BOUNDS;
    fx_port_release(p->raw);
    p->raw = 0;
    p->preload_pad = p->raw_pad = p->raw_bytes = p->window = 0u;
    if (!p->bounce_raw) {
        p->bounce_raw = fx_port_allocate(READ_BYTES + 511u);
        if (!p->bounce_raw) return FX_BUDGET;
    }
    FxResult r = pkg_open(p, 0);
    if (r == FX_OK) r = pkg_seek(p, FX_SEEK_END, p->total_bytes);
    if (r != FX_OK) {
        (void)pkg_close(p);
        fx_port_release(p->bounce_raw);
        p->bounce_raw = 0;
    }
    return r;
}

FxResult fx_port_bootpkg_read_asset(FxBootPkg *p, uint8_t *dst, uint32_t bytes) {
    if (!p || !dst || !bytes || bytes != p->asset_bytes) return FX_ARGUMENT;
    if (p->preload_pad) {
        if (fx_card_port_boot_aborted() || fx_port_media_removed()) return FX_INTERRUPTED;
        memcpy(dst, p->raw + p->preload_pad + (p->asset_offset - p->directory_bytes), bytes);
        return FX_OK;
    }
    if (!p->directory || !p->bounce_raw || p->fd < 0) return FX_STATE;
    FxResult r = pkg_seek(p, FX_SEEK_SET, p->asset_offset);
    if (r != FX_OK) return r;
    return read_aligned_range(p, dst, bytes, 512u * 1024u);
}

static FxResult advance_static(FxBootPkg *p, uint32_t i) {
    if (!p->preload_pad && (!p->bounce_raw || p->fd < 0)) return FX_STATE;
    if (p->preload_pad && !(p->launch & (UINT64_C(1) << i))) return FX_STATE;
    const FxBootPkgEntry *e = p->entries + i;
    p->raw_bytes = 0u;
    FxResult r = p->preload_pad ? FX_OK : pkg_seek(p, FX_SEEK_SET, e->offset);
    if (r != FX_OK) return r;
    uint32_t last = i, bytes = e->size;
    /* The validated V2 directory permits only 0..3 alignment bytes between entries. */
    for (uint32_t j = i + 1u; j < p->count && j < i + 4u; ++j) {
        if (!(p->launch & (UINT64_C(1) << j))) break;
        const FxBootPkgEntry *next = p->entries + j;
        uint32_t span = next->offset + next->size - e->offset;
        if (span > 80u * 1024u) break;
        if (!fx_bootpkg_row_matches(p, j)) return FX_INTEGRITY;
        last = j;
        bytes = span;
    }
    if (p->preload_pad) {
        uint32_t offset = e->offset - p->directory_bytes;
        if (offset > p->window || bytes > p->window - offset) return FX_BOUNDS;
        p->raw_pad = p->preload_pad + offset;
    }
    if (p->window < e->size && p->raw) {
        fx_port_release(p->raw);
        p->raw = 0;
        p->window = p->raw_pad = 0u;
    }
    if (p->window < bytes && p->launch && bytes <= 512u * 1024u) {
        /* Keep raw as the releasable base even if a pending worker owns the window. */
        uint8_t *buf = fx_port_allocate(bytes + 511u + 128u);
        if (buf) {
            if (p->raw) fx_port_release(p->raw);
            p->raw = buf;
            p->raw_pad = 64u + (uint32_t)(-(uintptr_t)(buf + 64u) & 511u);
            p->window = bytes;
        }
    }
    if (p->window < bytes) {
        last = i;
        bytes = e->size;
        if (!p->raw) {
            p->raw = fx_port_allocate(bytes);
            if (!p->raw) return FX_BUDGET;
            p->window = bytes;
        }
    }
    uint8_t *data = p->raw + p->raw_pad;
    if (fx_card_port_boot_aborted() || fx_port_media_removed()) return FX_INTERRUPTED;
    if (!p->preload_pad)
        r = p->raw_pad ? read_aligned_range(p, data, bytes, 512u * 1024u) : pkg_read(p, data, bytes, 0);
    for (uint32_t j = i; r == FX_OK && j <= last; ++j) {
        const FxBootPkgEntry *entry = p->entries + j;
        r = fx_bootpkg_verify_payload(entry, data + (entry->offset - e->offset));
        if (r == FX_OK && fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    }
    if (r == FX_OK) { p->raw_offset = e->offset; p->raw_bytes = bytes; }
    return r;
}

#ifdef FX_Z63_SHUTDOWN_CLEANUP
/* Selection belongs to the loader. A staged buffer transfers to the package until worker startup. */
FxResult fx_port_bootpkg_selected(FxBootPkg *pkg, FxPortState *s, uint32_t i, int updated,
                                  FxDiscoveredModule *entry) {
    if (!pkg || !s || !entry || i >= pkg->count || i >= FX_PORT_BOOT_ROWS) return FX_ARGUMENT;
    FxPortBootRow *row = &s->boot_rows[i];
    FxResult r = FX_OK;
    if (!updated && !row->loose.bytes) r = fx_port_bootpkg_advance(pkg, i);
    if (fx_port_bootpkg_finish(pkg) != FX_OK) return FX_CLOSE;
    if (r != FX_OK) return r;
    if (updated) { *entry = s->update_entry; return FX_OK; }
    if (!row->loose.bytes)
        return fx_port_bootpkg_preflight(pkg, i, fx_port_platform()->module_identity, FX_SDK_CAPS, entry);
    *entry = row->loose;
    pkg->raw = row->staged;
    row->staged = 0;
    if (pkg->raw) return FX_OK;
    /* Reopening after an unload must see the exact file selected by the last scan. */
    r = fx_port_read_plugin(pkg->observer, entry->file, entry->bytes, &pkg->raw);
    if (r != FX_OK) return r;
    return fx_bootpkg_verify_digest(pkg->raw, entry->bytes, entry->digest);
}
#endif
#endif
