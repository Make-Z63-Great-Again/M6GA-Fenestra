#ifndef FENESTRA_BOOT_PACKAGE_H
#define FENESTRA_BOOT_PACKAGE_H

#include <stdint.h>
#include "fenestra.h"

/* Machine-independent boot package: a read-only cache that concatenates the
 * .wlm files discovery would otherwise open, read and close one by one. Every
 * entry keeps the exact bytes of its source file, so the per-module loader
 * still verifies the embedded body SHA-256 exactly as it does for a file.
 * The package is only ever a cache: the individual .wlm on the card stays the
 * single source of truth, and any mismatch falls back to per-file loading.
 *
 * Layout (all integers little-endian):
 *   128-byte header
 *   entry_count * 128-byte entries
 *   payload: entry data, back to back, each 4-byte aligned
 *
 * header.digest is SHA-256 over (entries || payload). */
#define FX_BPKG_MAGIC { 'F','X','B','P','K','G','0','1' }
enum {
    FX_BPKG_HEADER_BYTES = 128u,
    FX_BPKG_ENTRY_BYTES = 128u,
    FX_BPKG_NAME_BYTES = 32u,
    FX_BPKG_MAX_ENTRIES = 64u,
    FX_BPKG_VERSION = 1u,
    FX_BPKG_LIMIT = 64u * 1024u * 1024u,
    FX_BPKG_ENTRY_FLAG_MTIME = 1u,
    FX_BPKG_MTIME_NONE = 0u,
    FX_BPKG_MTIME_UNIX_S = 1u,
    FX_BPKG_MTIME_FAT_DOS = 2u,
    /* Optional header flags (v2 selection-filtered boot packages).
     * flags == 0 remains strictly compatible with v1 all-module caches. */
    FX_BPKG_FLAG_SELECTION = 1u,
    FX_BPKG_FLAG_MASTER_OFF = 2u,
};

typedef struct {
    uint32_t entry_count;
    uint32_t table_bytes;
    uint32_t total_bytes;
    uint32_t flags;
    uint8_t identity[32];
    uint8_t digest[32];
    uint64_t selection_mask; /* valid when (flags & FX_BPKG_FLAG_SELECTION) != 0 */
    uint32_t source_count;   /* total enabled modules seen when built */
} FxBootPackageHeader;

typedef struct {
    char name[FX_BPKG_NAME_BYTES];
    uint32_t offset, bytes;
    uint32_t flags, mtime_kind;
    uint64_t mtime;
    uint8_t sha256[32];
} FxBootPackageEntry;

/* Header wire layout (little-endian), decoded by offset in src/boot_package.c:
 *   +0   magic "FXBPKG01"
 *   +8   version (1)           +12 header_bytes (128)
 *   +16  entry_count           +20 entry_bytes (128)
 *   +24  table_bytes           +28 total_bytes (whole file)
 *   +32  flags (0 or FX_BPKG_FLAG_SELECTION [| FX_BPKG_FLAG_MASTER_OFF])
 *   +36  reserved (0)
 *   +40  target identity[32]   +72 SHA-256(entries || payload)[32]
 *   +104 selection_mask (u64, 0 unless SELECTION)
 *   +112 source_count (u32, 0 unless SELECTION)
 *   +116 reserved (0)
 * Entry wire layout: +0 name[32] NUL-padded, +32 offset, +36 bytes,
 * +40 flags (0 or HAS_MTIME), +44 mtime_kind (0/1/2), +48 mtime (u64),
 * +56 reserved (0), +64 SHA-256 of the entry bytes[32], +96 reserved (0). */

typedef struct {
    /* Whole package bytes, header included. Owned by the caller. */
    const uint8_t *data;
    uint32_t bytes;
    uint32_t flags;
    uint64_t selection_mask;
    uint32_t source_count;
    FxBootPackageEntry entries[FX_BPKG_MAX_ENTRIES];
    uint32_t count;
} FxBootPackage;

/* Decodes and validates only the 128-byte header (magic, version, sizes and
 * target identity) so a reader can reject a stale or corrupt package before
 * reading the rest of the file or allocating the full buffer. Returns FX_OK,
 * FX_ARGUMENT, FX_INTEGRITY, or FX_STALE when identity does not match. */
FxResult fx_boot_package_parse_header(FxBootPackageHeader *, const uint8_t *raw,
                                      uint32_t bytes, const uint8_t identity[32]);

/* Decodes and fully verifies a package image that has already been read into
 * memory. Returns FX_OK, FX_ARGUMENT, FX_INTEGRITY for any structural or
 * digest problem, or FX_STALE when identity does not match the running one.
 * Leaves *pkg zeroed on any error. Never reads or writes outside [data, data + bytes). */
FxResult fx_boot_package_parse(FxBootPackage *, const uint8_t *data, uint32_t bytes,
                               const uint8_t identity[32]);

/* Header and entry table only, from the first bytes of the file. The caller
 * reads the payload piecewise and must check hdr->digest itself: it covers
 * everything after the header. pkg->data stays NULL. */
FxResult fx_boot_package_parse_prefix(FxBootPackage *, FxBootPackageHeader *, const uint8_t *data,
                                      uint32_t bytes, const uint8_t identity[32]);

/* Entry for name (case-sensitive exact match), or NULL. */
const FxBootPackageEntry *fx_boot_package_find(const FxBootPackage *, const char *name);

/* Payload pointer and byte count for a validated entry. */
const uint8_t *fx_boot_package_data(const FxBootPackage *, const FxBootPackageEntry *,
                                    uint32_t *bytes);

/* Pure encoders for streaming writers. */
FxResult fx_boot_package_header_encode(uint8_t out[FX_BPKG_HEADER_BYTES],
                                       const FxBootPackageHeader *hdr);
FxResult fx_boot_package_entry_encode(uint8_t out[FX_BPKG_ENTRY_BYTES],
                                      const FxBootPackageEntry *entry);

/* Machine-independent streaming package builder and verifier. Never buffers
 * the full payload: operates strictly within caller-supplied scratch bytes
 * (minimum 1024 B) and entries[count]. Checks aborted() between every chunk
 * so shutdown or card-busy transitions stop immediately. */
typedef struct {
    const char *name; /* module id, ASCII, < FX_BPKG_NAME_BYTES */
    uint32_t flags;
    uint32_t mtime_kind;
    uint64_t mtime;
} FxBootPackageInput;

typedef struct {
    void *ctx;
    int (*aborted)(void *ctx);
    FxResult (*src_open)(void *ctx, uint32_t index);
    FxResult (*src_read)(void *ctx, uint32_t index, uint8_t *dst, uint32_t want, uint32_t *got);
    FxResult (*src_close)(void *ctx, uint32_t index);
    FxResult (*out_open)(void *ctx);
    FxResult (*out_write)(void *ctx, const uint8_t *src, uint32_t len);
    FxResult (*out_close)(void *ctx);
    /* Optional read-back verify callbacks (all three or all NULL). */
    FxResult (*ver_open)(void *ctx);
    FxResult (*ver_read)(void *ctx, uint8_t *dst, uint32_t want, uint32_t *got);
    FxResult (*ver_close)(void *ctx);
} FxBootPackageBuildOps;

typedef struct {
    uint32_t total_bytes;
    uint32_t write_calls;
    uint32_t bytes_written;
    uint32_t read_calls;
    uint32_t bytes_read;
    uint8_t digest[32];
} FxBootPackageBuildStats;

FxResult fx_boot_package_build_streaming(const FxBootPackageInput *inputs, uint32_t count,
                                         const uint8_t identity[32],
                                         uint32_t flags, uint64_t selection_mask,
                                         uint32_t source_count,
                                         const FxBootPackageBuildOps *ops,
                                         FxBootPackageEntry *entries_out,
                                         uint8_t *scratch, uint32_t scratch_bytes,
                                         FxBootPackageBuildStats *stats_out);

#endif
