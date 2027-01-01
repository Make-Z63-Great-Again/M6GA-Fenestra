/* H2 media reads. A leading '/' is an internal scope marker supplied by
 * debug_bridge. It is never passed to a mutation or the stock path parser. */
#pragma once

static int media_enabled(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fs && atomic_load(&fs->gate.dev_mode) && fx_z63_dbg_io_active(s);
}

static int media_component(const char *p, uint32_t n) {
    if (!n || n > 31u || p[0] == '.' || p[n-1u] == '.') return 0;
    uint32_t stem = n;
    for (uint32_t i = 0u; i < n; ++i) {
        uint32_t c = ascii_up((uint8_t)p[i]);
        if (c == '.' && stem == n) stem = i;
        if (!(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') &&
            c != '.' && c != '-' && c != '_' && c != '+') return 0;
    }
    if (stem == 3u || stem == 4u) {
        char t[] = {(char)ascii_up(p[0]), (char)ascii_up(p[1]), (char)ascii_up(p[2]), 0};
        if (stem == 3u && (ci_eq_c(t,"CON") || ci_eq_c(t,"PRN") ||
                           ci_eq_c(t,"AUX") || ci_eq_c(t,"NUL"))) return 0;
        if (stem == 4u && p[3] >= '1' && p[3] <= '9' &&
            (ci_eq_c(t,"COM") || ci_eq_c(t,"LPT"))) return 0;
    }
    return 1;
}

static uint32_t media_parse(FxPortState *s, const FxZ63DebugControlCall *c,
                            char *rel, int is_dir) {
    if (!media_enabled(s) || !c->bytes || c->bytes > FX_Z63_DEBUG_FS_MAX_NAME ||
        c->payload[0] != '/' || (!is_dir && c->arg0 != FX_Z63_FS_MODE_READ))
        return FX_Z63_DEBUG_DENIED;
    uint32_t begin = 1u, parts = 0u;
    if (c->bytes != 1u || !is_dir) {
        for (uint32_t i = 1u; i <= c->bytes; ++i) {
            if (i < c->bytes && c->payload[i] != '/') continue;
            if (++parts > 8u || !media_component((const char *)c->payload + begin, i - begin))
                return FX_Z63_DEBUG_DENIED;
            begin = i + 1u;
        }
    }
    memcpy(rel, c->payload, c->bytes);
    rel[c->bytes] = 0;
    return FX_Z63_DEBUG_OK;
}

void fx_z63_dbg_close_dir(FxZ63DebugControlState *d) {
    int32_t fd = d->media_dir;
    d->media_dir = -1;
    d->media_cursor = 0u;
#if (defined(__aarch64__) && defined(FX_FREESTANDING)) || defined(FX_PORT_SHIM_TEST)
    if (fd >= 0 && !fx_port_media_removed()) (void)fx_port_card_dir_close(fd);
#else
    (void)fd;
#endif
}

#if (defined(__aarch64__) && defined(FX_FREESTANDING)) || defined(FX_PORT_SHIM_TEST)
static void media_path(char path[160], const char *rel) {
    path[0] = fx_port_active_drive();
    path[1] = ':';
    uint32_t i = 0;
    for (; rel[i]; ++i) path[i+2u] = rel[i] == '/' ? '\\' : rel[i];
    path[i+2u] = 0;
}

/* Only one outstanding walk per attached developer. Resume exactly at the
 * previous raw cursor, counting hidden/skipped records as well. Never rescan
 * a large DCIM folder from zero on every page. */
static uint32_t media_dir(FxPortState *s, FxZ63DebugControlState *d,
                          const FxZ63DebugControlCall *c, uint8_t *out, uint32_t cap, uint32_t *ob) {
    char rel[FX_Z63_DEBUG_FS_MAX_NAME + 1u];
    uint32_t rc = media_parse(s, c, rel, 1);
    if (rc != FX_Z63_DEBUG_OK) return rc;
    if (cap < 8u + 64u * FX_Z63_DEBUG_FS_LIST_PAGE) return FX_Z63_DEBUG_ARGUMENT;
    if (!fx_z63_dbg_card_mounted()) return FX_Z63_DEBUG_NOT_READY;
    if (c->arg0 == 0u) {
        fx_z63_dbg_close_dir(d);
        char path[160]; media_path(path, rel);
        int32_t fd = -1;
        if (fx_port_card_dir_open(path, &fd) || fd < 0)
            return fx_port_media_removed() ? FX_Z63_DEBUG_NOT_READY : FX_Z63_DEBUG_NOT_FOUND;
        d->media_dir = fd;
        memcpy(d->media_path, rel, c->bytes + 1u);
    } else if (d->media_dir < 0 || c->arg0 != d->media_cursor || !ci_eq_c(rel, d->media_path)) {
        return FX_Z63_DEBUG_STALE;
    }
    uint32_t n = 0u, next = c->arg0;
    for (unsigned budget = 0; budget < 64u && n < FX_Z63_DEBUG_FS_LIST_PAGE; ++budget) {
        if (fx_port_media_removed() || !media_enabled(s) || next >= UINT32_MAX - 1u) {
            fx_z63_dbg_close_dir(d);
            return FX_Z63_DEBUG_NOT_READY;
        }
        uint8_t raw[0x220] __attribute__((aligned(8))) = {0};
        uint32_t r = FX_PORT_SHIM_RAW_DIR_NEXT(d->media_dir, raw);
        if (fx_port_media_removed() || (r && r != UINT32_C(0x80000030))) {
            fx_z63_dbg_close_dir(d);
            return FX_Z63_DEBUG_NOT_READY;
        }
        if (r) {
            fx_z63_dbg_close_dir(d);
            next = UINT32_MAX;
            break;
        }
        ++next;
        uint8_t attr = raw[0x20e];
        if (attr & 0x08u) continue;
        FxZ63DebugFsListEntry e = {0};
        fx_port_decode_module_dirent_name(raw, e.name, sizeof(e.name));
        uint32_t len = 0u;
        while (len < sizeof(e.name) && e.name[len]) ++len;
        if (!media_component(e.name,len)) continue;
        e.flags = (attr & 0x10u) ? 1u : 0u;
        if (!e.flags) memcpy(&e.size,raw+0x218u,sizeof(e.size));
        memcpy(out + 8u + n++ * sizeof(e), &e, sizeof(e));
    }
    if (d->media_dir >= 0) {
        d->media_cursor = next;
        d->media_last_ms = fx_z63_dbg_now_ms();
    }
    dbg_put32(out, next);
    dbg_put32(out+4u, n);
    *ob = 8u + n * sizeof(FxZ63DebugFsListEntry);
    return FX_Z63_DEBUG_OK;
}
#endif
