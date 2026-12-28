#ifndef FENESTRA_PORT_BOOTPKG_STATIC_H
#define FENESTRA_PORT_BOOTPKG_STATIC_H

static FxResult start_static(FxBootPkg *p, const uint8_t *header, uint32_t total) {
    uint32_t bytes = p->directory_bytes;
    p->directory = fx_port_allocate(bytes);
    if (!p->directory) return FX_BUDGET;
    memcpy(p->directory, header, FX_BOOTPKG_HEADER_BYTES);
    FxResult r = pkg_read(p, p->directory + FX_BOOTPKG_HEADER_BYTES, bytes - FX_BOOTPKG_HEADER_BYTES, 0);
    if (r == FX_OK) r = pkg_seek(p, FX_SEEK_END, total);
    if (r == FX_OK) r = parse_static_directory(p->directory, total, p);
    return r;
}

static FxResult read_aligned_range(FxBootPkg *p, uint8_t *dst, uint32_t bytes) {
    /* Bounce only an unaligned destination or a short read's tail. */
    uint32_t got = 0u;
    if (!((uintptr_t)dst & 511u) && bytes <= 512u * 1024u) {
        ++p->reads;
        uint32_t err = fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                                  p->fd, dst, bytes, &got);
        if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
        if (err || !got) return FX_IO;
        p->position += got;
    }
    return got < bytes ? pkg_read(p, dst + got, bytes - got, 0) : FX_OK;
}

FxResult fx_port_bootpkg_read_asset(FxBootPkg *p, uint8_t *dst, uint32_t bytes) {
    if (!p || !dst || !bytes || bytes != p->asset_bytes) return FX_ARGUMENT;
    if (!p->directory || !p->bounce_raw || p->fd < 0) return FX_STATE;
    FxResult r = pkg_seek(p, FX_SEEK_SET, p->asset_offset);
    if (r != FX_OK) return r;
    return read_aligned_range(p, dst, bytes);
}

static FxResult advance_static(FxBootPkg *p, uint32_t i) {
    if (!p->bounce_raw || p->fd < 0) return FX_STATE;
    const FxBootPkgEntry *e = p->entries + i;
    p->raw_bytes = 0u;
    FxResult r = pkg_seek(p, FX_SEEK_SET, e->offset);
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
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    r = p->raw_pad ? read_aligned_range(p, data, bytes) : pkg_read(p, data, bytes, 0);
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
