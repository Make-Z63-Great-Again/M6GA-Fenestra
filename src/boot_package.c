#include "fenestra_boot_package.h"
#include "fenestra_sha256.h"
#include "fenestra_memory.h"

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t rd64(const uint8_t *p) {
    return (uint64_t)rd32(p) | (uint64_t)rd32(p + 4u) << 32;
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
    if (flags != 0u || rd32(raw + 36u) != 0u) return FX_INTEGRITY;
    if (count == 0u || count > FX_BPKG_MAX_ENTRIES) return FX_INTEGRITY;
    if (table_bytes != count * FX_BPKG_ENTRY_BYTES) return FX_INTEGRITY;
    if (total_bytes > FX_BPKG_LIMIT || total_bytes < FX_BPKG_HEADER_BYTES + table_bytes)
        return FX_INTEGRITY;
    for (uint32_t i = 104u; i < FX_BPKG_HEADER_BYTES; ++i) if (raw[i]) return FX_INTEGRITY;
    /* Identity is the one thing a rebuild cannot repair in place: a package
     * built for another target must never be used, even if it parses. */
    if (memcmp(raw + 40u, identity, 32u)) return FX_STALE;
    out->entry_count = count;
    out->table_bytes = table_bytes;
    out->total_bytes = total_bytes;
    out->flags = flags;
    memcpy(out->identity, raw + 40u, 32u);
    memcpy(out->digest, raw + 72u, 32u);
    return FX_OK;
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
    uint32_t payload_at = FX_BPKG_HEADER_BYTES + hdr.table_bytes;
    if (payload_at > bytes) return FX_INTEGRITY;
    fx_sha256_init(&hash);
    if (fx_sha256_update(&hash, data + FX_BPKG_HEADER_BYTES,
                         bytes - FX_BPKG_HEADER_BYTES) != FX_OK) return FX_INTEGRITY;
    fx_sha256_final(&hash, digest);
    if (memcmp(digest, hdr.digest, 32u)) return FX_INTEGRITY;
    uint32_t expect = payload_at;
    for (uint32_t i = 0u; i < hdr.entry_count; ++i) {
        FxBootPackageEntry *e = &pkg->entries[i];
        FxResult r = decode_entry(e, data + FX_BPKG_HEADER_BYTES + i * FX_BPKG_ENTRY_BYTES);
        if (r != FX_OK) {
            memset(pkg, 0, sizeof(*pkg));
            return r;
        }
        /* Reject duplicate module names inside the same package table. */
        for (uint32_t j = 0u; j < i; ++j) {
            if (names_equal(pkg->entries[j].name, e->name)) {
                memset(pkg, 0, sizeof(*pkg));
                return FX_INTEGRITY;
            }
        }
        /* Entries are stored in payload order and packed without gaps, so
         * the table cannot alias one entry onto another's bytes. */
        if (e->offset != expect || !e->bytes || e->bytes > bytes - payload_at || (expect & 3u)) {
            memset(pkg, 0, sizeof(*pkg));
            return FX_INTEGRITY;
        }
        expect += e->bytes;
        expect = (expect + 3u) & ~3u;
        if (expect > bytes) {
            memset(pkg, 0, sizeof(*pkg));
            return FX_INTEGRITY;
        }
    }
    if ((expect < bytes ? bytes - expect : 0u) > 3u) {
        memset(pkg, 0, sizeof(*pkg));
        return FX_INTEGRITY;
    }
    pkg->data = data;
    pkg->bytes = bytes;
    pkg->count = hdr.entry_count;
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
