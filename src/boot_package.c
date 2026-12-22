#include "fenestra_boot_package.h"
#include "fenestra_sha256.h"
#include "fenestra_memory.h"

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4u) << 32;
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffu);
    p[1] = (uint8_t)((v >> 8) & 0xffu);
    p[2] = (uint8_t)((v >> 16) & 0xffu);
    p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void wr64(uint8_t *p, uint64_t v) {
    wr32(p, (uint32_t)(v & 0xffffffffu));
    wr32(p + 4u, (uint32_t)(v >> 32));
}

static int names_equal(const char a[FX_BPKG_NAME_BYTES], const char b[FX_BPKG_NAME_BYTES]) {
    for (uint32_t i = 0u; i < FX_BPKG_NAME_BYTES; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 1;
}

static FxResult decode_entry(FxBootPackageEntry *out, const uint8_t *raw) {
    memset(out, 0, sizeof(*out));
    uint32_t nul_at = FX_BPKG_NAME_BYTES;
    for (uint32_t i = 0u; i < FX_BPKG_NAME_BYTES; ++i) {
        char c = (char)raw[i];
        out->name[i] = c;
        if (nul_at == FX_BPKG_NAME_BYTES) {
            if (!c) {
                nul_at = i;
            } else if ((uint8_t)c > 127u || i + 1u == FX_BPKG_NAME_BYTES) {
                return FX_INTEGRITY;
            }
        } else if (c != 0) {
            /* Strict NUL padding: trailing garbage after NUL is rejected. */
            return FX_INTEGRITY;
        }
    }
    if (nul_at == 0u || nul_at == FX_BPKG_NAME_BYTES) return FX_INTEGRITY;
    out->offset = rd32(raw + 32u);
    out->bytes = rd32(raw + 36u);
    out->flags = rd32(raw + 40u);
    out->mtime_kind = rd32(raw + 44u);
    out->mtime = rd64(raw + 48u);
    if ((out->flags & ~(uint32_t)FX_BPKG_ENTRY_FLAG_MTIME) != 0u) return FX_INTEGRITY;
    if ((out->flags & FX_BPKG_ENTRY_FLAG_MTIME) != 0u) {
        if (out->mtime_kind != FX_BPKG_MTIME_UNIX_S && out->mtime_kind != FX_BPKG_MTIME_FAT_DOS)
            return FX_INTEGRITY;
    } else if (out->mtime_kind != FX_BPKG_MTIME_NONE || out->mtime != 0u) {
        return FX_INTEGRITY;
    }
    for (uint32_t i = 56u; i < 64u; ++i) if (raw[i]) return FX_INTEGRITY;
    memcpy(out->sha256, raw + 64u, 32u);
    for (uint32_t i = 96u; i < FX_BPKG_ENTRY_BYTES; ++i) if (raw[i]) return FX_INTEGRITY;
    return FX_OK;
}

FxResult fx_boot_package_parse_header(FxBootPackageHeader *out, const uint8_t *raw,
                                      uint32_t bytes, const uint8_t identity[32]) {
    static const uint8_t magic[8] = FX_BPKG_MAGIC;
    uint32_t count, table_bytes, total_bytes, flags;
    if (!out || !raw || !identity) return FX_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (bytes < FX_BPKG_HEADER_BYTES) return FX_INTEGRITY;
    if (memcmp(raw, magic, sizeof(magic))) return FX_INTEGRITY;
    /* Decode by offset: the wire header is never cast to a struct, so an
     * unaligned card buffer is safe and host packing cannot leak into it. */
    if (rd32(raw + 8u) != FX_BPKG_VERSION) return FX_INTEGRITY;
    if (rd32(raw + 12u) != FX_BPKG_HEADER_BYTES) return FX_INTEGRITY;
    count = rd32(raw + 16u);
    if (rd32(raw + 20u) != FX_BPKG_ENTRY_BYTES) return FX_INTEGRITY;
    table_bytes = rd32(raw + 24u);
    total_bytes = rd32(raw + 28u);
    flags = rd32(raw + 32u);
    const uint32_t allowed_flags = (uint32_t)FX_BPKG_FLAG_SELECTION | (uint32_t)FX_BPKG_FLAG_MASTER_OFF;
    if ((flags & ~allowed_flags) != 0u || rd32(raw + 36u) != 0u) return FX_INTEGRITY;
    if ((flags & (uint32_t)FX_BPKG_FLAG_MASTER_OFF) != 0u &&
        (flags & (uint32_t)FX_BPKG_FLAG_SELECTION) == 0u)
        return FX_INTEGRITY;
    if (count == 0u || count > FX_BPKG_MAX_ENTRIES) return FX_INTEGRITY;
    if (table_bytes != count * FX_BPKG_ENTRY_BYTES) return FX_INTEGRITY;
    if (total_bytes > FX_BPKG_LIMIT || total_bytes < FX_BPKG_HEADER_BYTES + table_bytes)
        return FX_INTEGRITY;
    uint64_t sel_mask = 0u;
    uint32_t src_count = 0u;
    if ((flags & (uint32_t)FX_BPKG_FLAG_SELECTION) != 0u) {
        sel_mask = rd64(raw + 104u);
        src_count = rd32(raw + 112u);
        for (uint32_t i = 116u; i < FX_BPKG_HEADER_BYTES; ++i) if (raw[i]) return FX_INTEGRITY;
    } else {
        for (uint32_t i = 104u; i < FX_BPKG_HEADER_BYTES; ++i) if (raw[i]) return FX_INTEGRITY;
    }
    /* Identity is the one thing a rebuild cannot repair in place: a package
     * built for another target must never be used, even if it parses. */
    if (memcmp(raw + 40u, identity, 32u)) return FX_STALE;
    out->entry_count = count;
    out->table_bytes = table_bytes;
    out->total_bytes = total_bytes;
    out->flags = flags;
    out->selection_mask = sel_mask;
    out->source_count = src_count;
    memcpy(out->identity, raw + 40u, 32u);
    memcpy(out->digest, raw + 72u, 32u);
    return FX_OK;
}

/* Decodes the entry table. table is the file image from FX_BPKG_HEADER_BYTES on. */
static FxResult parse_table(FxBootPackage *pkg, const FxBootPackageHeader *hdr, const uint8_t *table) {
    const uint32_t bytes = hdr->total_bytes, payload_at = FX_BPKG_HEADER_BYTES + hdr->table_bytes;
    uint32_t expect = payload_at;
    for (uint32_t i = 0u; i < hdr->entry_count; ++i) {
        FxBootPackageEntry *e = &pkg->entries[i];
        FxResult r = decode_entry(e, table + i * FX_BPKG_ENTRY_BYTES);
        if (r != FX_OK) return r;
        /* Reject duplicate module names inside the same package table. */
        for (uint32_t j = 0u; j < i; ++j)
            if (names_equal(pkg->entries[j].name, e->name)) return FX_INTEGRITY;
        /* Entries are stored in payload order and packed without gaps, so
         * the table cannot alias one entry onto another's bytes. */
        if (e->offset != expect || !e->bytes || e->bytes > bytes - payload_at || (expect & 3u))
            return FX_INTEGRITY;
        expect += e->bytes;
        expect = (expect + 3u) & ~3u;
        if (expect > bytes) return FX_INTEGRITY;
    }
    if (bytes - expect > 3u) return FX_INTEGRITY;
    pkg->bytes = bytes;
    pkg->flags = hdr->flags;
    pkg->selection_mask = hdr->selection_mask;
    pkg->source_count = hdr->source_count;
    pkg->count = hdr->entry_count;
    return FX_OK;
}

FxResult fx_boot_package_parse_prefix(FxBootPackage *pkg, FxBootPackageHeader *hdr,
                                      const uint8_t *data, uint32_t bytes,
                                      const uint8_t identity[32]) {
    if (!pkg || !hdr || !data || !identity) return FX_ARGUMENT;
    memset(pkg, 0, sizeof(*pkg));
    FxResult r = fx_boot_package_parse_header(hdr, data, bytes, identity);
    if (r == FX_OK && FX_BPKG_HEADER_BYTES + hdr->table_bytes > bytes) r = FX_INTEGRITY;
    if (r == FX_OK) r = parse_table(pkg, hdr, data + FX_BPKG_HEADER_BYTES);
    if (r != FX_OK) memset(pkg, 0, sizeof(*pkg));
    return r;
}

FxResult fx_boot_package_parse(FxBootPackage *pkg, const uint8_t *data, uint32_t bytes,
                               const uint8_t identity[32]) {
    FxBootPackageHeader hdr;
    FxSha256 hash;
    uint8_t digest[32];
    if (!pkg || !data || !identity) return FX_ARGUMENT;
    memset(pkg, 0, sizeof(*pkg));
    FxResult hr = fx_boot_package_parse_header(&hdr, data, bytes, identity);
    if (hr != FX_OK) return hr;
    if (hdr.total_bytes != bytes) return FX_INTEGRITY;
    fx_sha256_init(&hash);
    if (fx_sha256_update(&hash, data + FX_BPKG_HEADER_BYTES,
                         bytes - FX_BPKG_HEADER_BYTES) != FX_OK) return FX_INTEGRITY;
    fx_sha256_final(&hash, digest);
    if (memcmp(digest, hdr.digest, 32u)) return FX_INTEGRITY;
    hr = parse_table(pkg, &hdr, data + FX_BPKG_HEADER_BYTES);
    if (hr != FX_OK) {
        memset(pkg, 0, sizeof(*pkg));
        return hr;
    }
    pkg->data = data;
    return FX_OK;
}

const FxBootPackageEntry *fx_boot_package_find(const FxBootPackage *pkg, const char *name) {
    if (!pkg || !name) return NULL;
    for (uint32_t i = 0u; i < pkg->count; ++i) {
        const char *a = pkg->entries[i].name;
        uint32_t k = 0u;
        while (k < FX_BPKG_NAME_BYTES && a[k] && name[k] && a[k] == name[k]) ++k;
        if (k < FX_BPKG_NAME_BYTES && !a[k] && !name[k]) return &pkg->entries[i];
    }
    return NULL;
}

const uint8_t *fx_boot_package_data(const FxBootPackage *pkg, const FxBootPackageEntry *e,
                                    uint32_t *bytes) {
    if (bytes) *bytes = 0u;
    if (!pkg || !e || !pkg->data || e < pkg->entries || e >= pkg->entries + pkg->count) return NULL;
    if (bytes) *bytes = e->bytes;
    return pkg->data + e->offset;
}

FxResult fx_boot_package_header_encode(uint8_t out[FX_BPKG_HEADER_BYTES],
                                       const FxBootPackageHeader *hdr) {
    static const uint8_t magic[8] = FX_BPKG_MAGIC;
    const uint32_t allowed_flags = (uint32_t)FX_BPKG_FLAG_SELECTION | (uint32_t)FX_BPKG_FLAG_MASTER_OFF;
    if (!out || !hdr) return FX_ARGUMENT;
    if (hdr->entry_count == 0u || hdr->entry_count > FX_BPKG_MAX_ENTRIES) return FX_ARGUMENT;
    if (hdr->table_bytes != hdr->entry_count * FX_BPKG_ENTRY_BYTES) return FX_ARGUMENT;
    if (hdr->total_bytes < FX_BPKG_HEADER_BYTES + hdr->table_bytes ||
        hdr->total_bytes > FX_BPKG_LIMIT)
        return FX_ARGUMENT;
    if ((hdr->flags & ~allowed_flags) != 0u) return FX_ARGUMENT;
    if ((hdr->flags & (uint32_t)FX_BPKG_FLAG_MASTER_OFF) != 0u &&
        (hdr->flags & (uint32_t)FX_BPKG_FLAG_SELECTION) == 0u)
        return FX_ARGUMENT;
    memset(out, 0, FX_BPKG_HEADER_BYTES);
    memcpy(out, magic, sizeof(magic));
    wr32(out + 8u, FX_BPKG_VERSION);
    wr32(out + 12u, FX_BPKG_HEADER_BYTES);
    wr32(out + 16u, hdr->entry_count);
    wr32(out + 20u, FX_BPKG_ENTRY_BYTES);
    wr32(out + 24u, hdr->table_bytes);
    wr32(out + 28u, hdr->total_bytes);
    wr32(out + 32u, hdr->flags);
    memcpy(out + 40u, hdr->identity, 32u);
    memcpy(out + 72u, hdr->digest, 32u);
    if ((hdr->flags & (uint32_t)FX_BPKG_FLAG_SELECTION) != 0u) {
        wr64(out + 104u, hdr->selection_mask);
        wr32(out + 112u, hdr->source_count);
    }
    return FX_OK;
}

FxResult fx_boot_package_entry_encode(uint8_t out[FX_BPKG_ENTRY_BYTES],
                                      const FxBootPackageEntry *entry) {
    if (!out || !entry) return FX_ARGUMENT;
    if ((entry->flags & ~(uint32_t)FX_BPKG_ENTRY_FLAG_MTIME) != 0u) return FX_ARGUMENT;
    if ((entry->flags & FX_BPKG_ENTRY_FLAG_MTIME) != 0u) {
        if (entry->mtime_kind != FX_BPKG_MTIME_UNIX_S &&
            entry->mtime_kind != FX_BPKG_MTIME_FAT_DOS)
            return FX_ARGUMENT;
    } else if (entry->mtime_kind != FX_BPKG_MTIME_NONE || entry->mtime != 0u) {
        return FX_ARGUMENT;
    }
    memset(out, 0, FX_BPKG_ENTRY_BYTES);
    uint32_t len = 0u;
    while (len < FX_BPKG_NAME_BYTES && entry->name[len]) {
        if ((uint8_t)entry->name[len] > 127u) return FX_ARGUMENT;
        out[len] = (uint8_t)entry->name[len];
        ++len;
    }
    if (len == 0u || len >= FX_BPKG_NAME_BYTES) return FX_ARGUMENT;
    wr32(out + 32u, entry->offset);
    wr32(out + 36u, entry->bytes);
    wr32(out + 40u, entry->flags);
    wr32(out + 44u, entry->mtime_kind);
    wr64(out + 48u, entry->mtime);
    memcpy(out + 64u, entry->sha256, 32u);
    return FX_OK;
}

static FxResult write_all(const FxBootPackageBuildOps *ops, const uint8_t *buf, uint32_t len,
                          FxBootPackageBuildStats *stats) {
    if (len == 0u) return FX_OK;
    if (ops->aborted && ops->aborted(ops->ctx)) return FX_INTERRUPTED;
    FxResult r = ops->out_write(ops->ctx, buf, len);
    if (r != FX_OK) return r;
    if (stats) {
        ++stats->write_calls;
        stats->bytes_written += len;
    }
    return FX_OK;
}

FxResult fx_boot_package_build_streaming(const FxBootPackageInput *inputs, uint32_t count,
                                         const uint8_t identity[32],
                                         uint32_t flags, uint64_t selection_mask,
                                         uint32_t source_count,
                                         const FxBootPackageBuildOps *ops,
                                         FxBootPackageEntry *entries_out,
                                         uint8_t *scratch, uint32_t scratch_bytes,
                                         FxBootPackageBuildStats *stats_out) {
    static const uint8_t zeros[4] = {0, 0, 0, 0};
    if (stats_out) memset(stats_out, 0, sizeof(*stats_out));
    if (!inputs || !count || count > FX_BPKG_MAX_ENTRIES || !identity || !ops ||
        !ops->src_open || !ops->src_read || !ops->src_close ||
        !ops->out_open || !ops->out_write || !ops->out_close ||
        !entries_out || !scratch || scratch_bytes < 1024u)
        return FX_ARGUMENT;
    const int have_verify = (ops->ver_open && ops->ver_read && ops->ver_close);
    if ((ops->ver_open || ops->ver_read || ops->ver_close) && !have_verify)
        return FX_ARGUMENT;

    /* Validate names and reject duplicates before touching any file. */
    for (uint32_t i = 0u; i < count; ++i) {
        if (!inputs[i].name || !inputs[i].name[0]) return FX_ARGUMENT;
        memset(&entries_out[i], 0, sizeof(entries_out[i]));
        uint32_t k = 0u;
        while (k < FX_BPKG_NAME_BYTES && inputs[i].name[k]) {
            if ((uint8_t)inputs[i].name[k] > 127u) return FX_ARGUMENT;
            entries_out[i].name[k] = inputs[i].name[k];
            ++k;
        }
        if (k == 0u || k >= FX_BPKG_NAME_BYTES) return FX_ARGUMENT;
        entries_out[i].flags = inputs[i].flags;
        entries_out[i].mtime_kind = inputs[i].mtime_kind;
        entries_out[i].mtime = inputs[i].mtime;
        for (uint32_t j = 0u; j < i; ++j)
            if (names_equal(entries_out[j].name, entries_out[i].name)) return FX_ARGUMENT;
    }

    const uint32_t table_bytes = count * FX_BPKG_ENTRY_BYTES;
    uint32_t cursor = FX_BPKG_HEADER_BYTES + table_bytes;
    FxBootPackageBuildStats stats = {0};

    /* Pass 1: stream each source to compute exact size, offset and per-entry SHA-256. */
    for (uint32_t i = 0u; i < count; ++i) {
        if (ops->aborted && ops->aborted(ops->ctx)) return FX_INTERRUPTED;
        FxResult r = ops->src_open(ops->ctx, i);
        if (r != FX_OK) return r;
        FxSha256 h;
        fx_sha256_init(&h);
        uint32_t fbytes = 0u;
        for (;;) {
            if (ops->aborted && ops->aborted(ops->ctx)) {
                (void)ops->src_close(ops->ctx, i);
                return FX_INTERRUPTED;
            }
            uint32_t got = 0u;
            r = ops->src_read(ops->ctx, i, scratch, scratch_bytes, &got);
            if (r == FX_OK && got > 0u) {
                ++stats.read_calls;
                stats.bytes_read += got;
            }
            if (r != FX_OK || got > scratch_bytes) {
                (void)ops->src_close(ops->ctx, i);
                return r != FX_OK ? r : FX_IO;
            }
            if (got == 0u) break;
            if (fbytes > FX_BPKG_LIMIT - got) {
                (void)ops->src_close(ops->ctx, i);
                return FX_INTEGRITY;
            }
            if (fx_sha256_update(&h, scratch, got) != FX_OK) {
                (void)ops->src_close(ops->ctx, i);
                return FX_INTEGRITY;
            }
            fbytes += got;
        }
        FxResult cr = ops->src_close(ops->ctx, i);
        if (cr != FX_OK) return cr;
        if (fbytes == 0u) return FX_INTEGRITY;
        uint32_t aligned = (fbytes + 3u) & ~3u;
        if (aligned < fbytes || cursor > FX_BPKG_LIMIT - aligned) return FX_INTEGRITY;
        entries_out[i].offset = cursor;
        entries_out[i].bytes = fbytes;
        fx_sha256_final(&h, entries_out[i].sha256);
        cursor += aligned;
    }

    const uint32_t total_bytes = cursor;
    stats.total_bytes = total_bytes;

    /* Pass 1b: compute SHA-256(entries || payload) sequentially without full RAM. */
    FxSha256 pkg_hash;
    fx_sha256_init(&pkg_hash);
    for (uint32_t i = 0u; i < count; ++i) {
        uint8_t eraw[FX_BPKG_ENTRY_BYTES];
        FxResult er = fx_boot_package_entry_encode(eraw, &entries_out[i]);
        if (er != FX_OK) return er;
        if (fx_sha256_update(&pkg_hash, eraw, sizeof(eraw)) != FX_OK) return FX_INTEGRITY;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        if (ops->aborted && ops->aborted(ops->ctx)) return FX_INTERRUPTED;
        FxResult r = ops->src_open(ops->ctx, i);
        if (r != FX_OK) return r;
        uint32_t seen = 0u;
        for (;;) {
            if (ops->aborted && ops->aborted(ops->ctx)) {
                (void)ops->src_close(ops->ctx, i);
                return FX_INTERRUPTED;
            }
            uint32_t got = 0u;
            r = ops->src_read(ops->ctx, i, scratch, scratch_bytes, &got);
            if (r == FX_OK && got > 0u) {
                ++stats.read_calls;
                stats.bytes_read += got;
            }
            if (r != FX_OK || got > scratch_bytes) {
                (void)ops->src_close(ops->ctx, i);
                return r != FX_OK ? r : FX_IO;
            }
            if (got == 0u) break;
            if (seen > entries_out[i].bytes || got > entries_out[i].bytes - seen) {
                (void)ops->src_close(ops->ctx, i);
                return FX_STALE;
            }
            if (fx_sha256_update(&pkg_hash, scratch, got) != FX_OK) {
                (void)ops->src_close(ops->ctx, i);
                return FX_INTEGRITY;
            }
            seen += got;
        }
        FxResult cr = ops->src_close(ops->ctx, i);
        if (cr != FX_OK) return cr;
        if (seen != entries_out[i].bytes) return FX_STALE;
        uint32_t pad = ((entries_out[i].bytes + 3u) & ~3u) - entries_out[i].bytes;
        if (pad && fx_sha256_update(&pkg_hash, zeros, pad) != FX_OK) return FX_INTEGRITY;
    }

    FxBootPackageHeader hdr = {0};
    hdr.entry_count = count;
    hdr.table_bytes = table_bytes;
    hdr.total_bytes = total_bytes;
    hdr.flags = flags;
    hdr.selection_mask = (flags & (uint32_t)FX_BPKG_FLAG_SELECTION) ? selection_mask : 0u;
    hdr.source_count = (flags & (uint32_t)FX_BPKG_FLAG_SELECTION) ? source_count : 0u;
    memcpy(hdr.identity, identity, 32u);
    fx_sha256_final(&pkg_hash, hdr.digest);
    memcpy(stats.digest, hdr.digest, 32u);

    uint8_t hraw[FX_BPKG_HEADER_BYTES];
    FxResult hr = fx_boot_package_header_encode(hraw, &hdr);
    if (hr != FX_OK) return hr;

    /* Pass 2: sequential stream write (coalesce header + entries through scratch). */
    FxResult r = ops->out_open(ops->ctx);
    if (r != FX_OK) return r;
    uint32_t sfill = 0u;
    if (sizeof(hraw) > scratch_bytes) r = write_all(ops, hraw, sizeof(hraw), &stats);
    else { memcpy(scratch, hraw, sizeof(hraw)); sfill = (uint32_t)sizeof(hraw); }
    for (uint32_t i = 0u; r == FX_OK && i < count; ++i) {
        uint8_t eraw[FX_BPKG_ENTRY_BYTES];
        r = fx_boot_package_entry_encode(eraw, &entries_out[i]);
        if (r != FX_OK) break;
        if (sfill + sizeof(eraw) > scratch_bytes) {
            r = write_all(ops, scratch, sfill, &stats);
            sfill = 0u;
            if (r != FX_OK) break;
        }
        memcpy(scratch + sfill, eraw, sizeof(eraw));
        sfill += (uint32_t)sizeof(eraw);
    }
    if (r == FX_OK && sfill > 0u) r = write_all(ops, scratch, sfill, &stats);
    for (uint32_t i = 0u; r == FX_OK && i < count; ++i) {
        if (ops->aborted && ops->aborted(ops->ctx)) { r = FX_INTERRUPTED; break; }
        r = ops->src_open(ops->ctx, i);
        if (r != FX_OK) break;
        uint32_t seen = 0u;
        for (;;) {
            if (ops->aborted && ops->aborted(ops->ctx)) { r = FX_INTERRUPTED; break; }
            uint32_t got = 0u;
            r = ops->src_read(ops->ctx, i, scratch, scratch_bytes, &got);
            if (r == FX_OK && got > 0u) {
                ++stats.read_calls;
                stats.bytes_read += got;
            }
            if (r != FX_OK || got > scratch_bytes) { if (r == FX_OK) r = FX_IO; break; }
            if (got == 0u) break;
            if (seen > entries_out[i].bytes || got > entries_out[i].bytes - seen) {
                r = FX_STALE;
                break;
            }
            r = write_all(ops, scratch, got, &stats);
            if (r != FX_OK) break;
            seen += got;
        }
        FxResult cr = ops->src_close(ops->ctx, i);
        if (r == FX_OK && cr != FX_OK) r = cr;
        if (r == FX_OK && seen != entries_out[i].bytes) r = FX_STALE;
        if (r == FX_OK) {
            uint32_t pad = ((entries_out[i].bytes + 3u) & ~3u) - entries_out[i].bytes;
            if (pad) r = write_all(ops, zeros, pad, &stats);
        }
    }
    FxResult ocr = ops->out_close(ops->ctx);
    if (r == FX_OK && ocr != FX_OK) r = ocr;
    if (r != FX_OK) return r;
    if (stats.bytes_written != total_bytes) return FX_IO;

    /* Optional Pass 3: streaming read-back verification against header + digest. */
    if (have_verify) {
        r = ops->ver_open(ops->ctx);
        if (r != FX_OK) return r;
        FxSha256 vh;
        fx_sha256_init(&vh);
        uint32_t vseen = 0u;
        uint8_t vhbuf[FX_BPKG_HEADER_BYTES];
        uint32_t vhgot = 0u;
        for (;;) {
            if (ops->aborted && ops->aborted(ops->ctx)) { r = FX_INTERRUPTED; break; }
            uint32_t got = 0u;
            r = ops->ver_read(ops->ctx, scratch, scratch_bytes, &got);
            if (r == FX_OK && got > 0u) {
                ++stats.read_calls;
                stats.bytes_read += got;
            }
            if (r != FX_OK || got > scratch_bytes) { if (r == FX_OK) r = FX_IO; break; }
            if (got == 0u) break;
            uint32_t off = 0u;
            if (vhgot < FX_BPKG_HEADER_BYTES) {
                uint32_t take = FX_BPKG_HEADER_BYTES - vhgot;
                if (take > got) take = got;
                memcpy(vhbuf + vhgot, scratch, take);
                vhgot += take;
                off = take;
            }
            if (off < got && fx_sha256_update(&vh, scratch + off, got - off) != FX_OK) {
                r = FX_INTEGRITY;
                break;
            }
            if (vseen > FX_BPKG_LIMIT - got) { r = FX_INTEGRITY; break; }
            vseen += got;
        }
        FxResult vcr = ops->ver_close(ops->ctx);
        if (r == FX_OK && vcr != FX_OK) r = vcr;
        if (r != FX_OK) return r;
        if (vhgot < FX_BPKG_HEADER_BYTES || vseen != total_bytes) return FX_INTEGRITY;
        FxBootPackageHeader vhdr;
        r = fx_boot_package_parse_header(&vhdr, vhbuf, vhgot, identity);
        if (r != FX_OK) return r;
        if (vhdr.total_bytes != total_bytes || vhdr.entry_count != count ||
            vhdr.flags != flags || vhdr.selection_mask != hdr.selection_mask ||
            vhdr.source_count != hdr.source_count)
            return FX_INTEGRITY;
        uint8_t vdigest[32];
        fx_sha256_final(&vh, vdigest);
        if (memcmp(vdigest, vhdr.digest, 32u) || memcmp(vdigest, hdr.digest, 32u))
            return FX_INTEGRITY;
    }

    if (stats_out) *stats_out = stats;
    return FX_OK;
}
