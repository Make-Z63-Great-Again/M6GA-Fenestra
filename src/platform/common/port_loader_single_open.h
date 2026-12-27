#ifndef FENESTRA_PORT_LOADER_SINGLE_OPEN_H
#define FENESTRA_PORT_LOADER_SINGLE_OPEN_H

/* Single-open preflight + read helper extracted from port_loader.c to keep
 * translation units within R-ARCH-06 SLOC limits. Zero mutable state. */

typedef struct {
    FxPortCardDir *dir;
    const char *file;
    int32_t fd;
    FxCapacityClaim claim;
    uint8_t hdr[FX_MODULE_HEADER_MAX];
    uint32_t hdr_bytes;
} SingleOpenCtx;

/* R20-01: propagate native CARD_CLOSE failure (FX_CLOSE) instead of silently swallowing it. */
static inline FxResult single_open_close(SingleOpenCtx *sc) {
    if (sc->fd >= 0) {
        uint32_t closed = FX_PORT_CLOSE_FILE(sc->fd);
        fx_file_observe_close(sc->dir->observer, &sc->claim, closed);
        sc->fd = -1;
        if (closed) return FX_CLOSE;
    }
    return FX_OK;
}

static inline FxResult single_open_preflight(SingleOpenCtx *sc, FxPortCardDir *dir,
                                             FxDiscoveredModule *entry,
                                             const uint8_t firmware[32], uint64_t capabilities) {
    memset(sc, 0, sizeof(*sc));
    sc->dir = dir; sc->file = entry->file; sc->fd = -1;
    if (!fx_service_name(entry->file, FX_MODULE_FILE_BYTES, 1) ||
        entry->bytes <= FX_MODULE_HEADER || entry->bytes > FX_NATIVE_MODULE_PACKAGE_LIMIT)
        return FX_ARGUMENT;
    char path[96];
    fx_port_module_file_path(path, (uint32_t)sizeof(path), entry->file);
    sc->fd = fx_port_card_open(path, 0, 0);
    sc->claim = fx_file_observe_open(dir->observer, sc->fd);
    if (sc->fd < 0) return FX_IO;
    uint32_t want = entry->bytes < FX_MODULE_HEADER_MAX ? entry->bytes : FX_MODULE_HEADER_MAX;
    if (fx_port_card_read_loop(sc->fd, sc->hdr, want, &sc->hdr_bytes, FX_READ_CALL_LIMIT, dir->bounce, dir->bounce_cap)) {
        FxResult cr = single_open_close(sc);
        return cr != FX_OK ? cr : FX_IO;
    }
    if (sc->hdr_bytes < FX_MODULE_HEADER) {
        FxResult cr = single_open_close(sc);
        return cr != FX_OK ? cr : FX_BOUNDS;
    }
    FxResult chk = fx_port_preflight_header(sc->hdr, sc->hdr_bytes, entry->bytes, firmware, capabilities, entry);
    if (chk != FX_OK) {
        FxResult cr = single_open_close(sc);
        return cr != FX_OK ? cr : chk;
    }
    entry->preflight_only = 1u;
    return FX_OK;
}

static inline FxResult single_open_read(void *context, const char *file, uint8_t *out,
                                        uint32_t capacity, uint32_t *bytes) {
    SingleOpenCtx *sc = context;
    *bytes = 0u;
    if (sc->fd < 0 || !fx_port_same_file_name(file, sc->file) || capacity < sc->hdr_bytes)
        return fx_port_card_module_read(sc->dir, file, out, capacity, bytes);
    memcpy(out, sc->hdr, sc->hdr_bytes);
    *bytes = sc->hdr_bytes;
    uint32_t error = fx_port_card_read_loop(sc->fd, out, capacity, bytes, FX_READ_CALL_LIMIT * 64u,
                                            sc->dir->bounce, sc->dir->bounce_cap);
    FxResult cr = single_open_close(sc);
    return cr != FX_OK ? cr : (error ? FX_IO : FX_OK);
}

#endif
