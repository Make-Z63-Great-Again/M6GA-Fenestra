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
    FX_BPKG_FLAG_MENU_CACHE = 4u,
};

/* Optional menu declaration cache appended after module payloads when
 * FX_BPKG_FLAG_MENU_CACHE is set in header.flags. Covered by header.digest.
 * Stores one compact record per plugin on card so unloaded plugins can still
 * display a generic toggle row via z63.gate and keep their feature_id mapping
 * without hardcoding tables in the Port. */
#define FX_BPKG_MENU_MAGIC { 'F','X','M','C','0','1','\0','\0' }
enum {
    FX_BPKG_MENU_VERSION = 1u,
    FX_BPKG_MENU_HEADER_BYTES = 24u,
    FX_BPKG_MENU_ENTRY_BYTES = 384u,
    FX_BPKG_MENU_FLAG_HAS_MENU = 1u,
    FX_BPKG_MENU_FLAG_ALWAYS_KEEP = 2u,
    FX_BPKG_MENU_MOD_BYTES = 16u,
    FX_BPKG_MENU_FID_BYTES = 32u,
    FX_BPKG_MENU_ROW_BYTES = 32u,
    FX_BPKG_MENU_TITLE_UTF16 = 24u,
    FX_BPKG_MENU_HELP_UTF16 = 48u,
};

typedef struct {
    char mod_id[FX_BPKG_MENU_MOD_BYTES];
    char feature_id[FX_BPKG_MENU_FID_BYTES];
    char row_id[FX_BPKG_MENU_ROW_BYTES];
    uint32_t place;
    int32_t order;
    uint32_t flags;
    uint16_t title_zh[FX_BPKG_MENU_TITLE_UTF16];
    uint16_t title_en[FX_BPKG_MENU_TITLE_UTF16];
    uint16_t help_zh[FX_BPKG_MENU_HELP_UTF16];
    uint16_t help_en[FX_BPKG_MENU_HELP_UTF16];
} FxBootMenuCacheEntry;

typedef struct {
    uint32_t entry_count;
    uint32_t table_bytes;
    uint32_t total_bytes;
    uint32_t flags;
    uint8_t identity[32];
    uint8_t digest[32];
    uint64_t selection_mask; /* valid when (flags & FX_BPKG_FLAG_SELECTION) != 0 */
    uint32_t source_count;   /* total enabled modules seen when built */
    uint32_t menu_offset;    /* valid when (flags & FX_BPKG_FLAG_MENU_CACHE) != 0 */
    uint32_t menu_bytes;     /* valid when (flags & FX_BPKG_FLAG_MENU_CACHE) != 0 */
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
 *   +116 menu_offset (u32, 0 unless MENU_CACHE)
 *   +120 menu_bytes  (u32, 0 unless MENU_CACHE)
 *   +124 reserved (0)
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
    uint32_t menu_offset;
    uint32_t menu_bytes;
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

/* Raw menu declaration cache slice for a validated package with
 * FX_BPKG_FLAG_MENU_CACHE, or NULL when absent. */
const uint8_t *fx_boot_package_menu_data(const FxBootPackage *, uint32_t *bytes);

/* IEEE CRC-32 used by the FXMC01 menu declaration cache. */
uint32_t fx_boot_menu_cache_crc32(const uint8_t *data, uint32_t bytes);

/* Encode count entries into out (must hold FX_BPKG_MENU_HEADER_BYTES +
 * count * FX_BPKG_MENU_ENTRY_BYTES bytes). Sets *bytes_out. */
FxResult fx_boot_menu_cache_encode(const FxBootMenuCacheEntry *entries, uint32_t count,
                                   uint8_t *out, uint32_t cap, uint32_t *bytes_out);

/* Strictly decode and CRC-verify an FXMC01 blob. Returns FX_OK, FX_ARGUMENT,
 * or FX_INTEGRITY. Leaves *count_out = 0 on any error. */
FxResult fx_boot_menu_cache_parse(const uint8_t *raw, uint32_t bytes,
                                  FxBootMenuCacheEntry *out, uint32_t cap,
                                  uint32_t *count_out);

/* Lookup feature_id/flags for a card short name from a verified FXMC01 blob. */
int fx_boot_menu_cache_lookup_mod(const uint8_t *raw, uint32_t bytes,
                                  const char *mod_id,
                                  char feature_id_out[FX_BPKG_MENU_FID_BYTES],
                                  uint32_t *flags_out);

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

FxResult fx_boot_package_build_streaming_ex(const FxBootPackageInput *inputs, uint32_t count,
                                            const uint8_t identity[32],
                                            uint32_t flags, uint64_t selection_mask,
                                            uint32_t source_count,
                                            const uint8_t *menu_blob, uint32_t menu_bytes,
                                            const FxBootPackageBuildOps *ops,
                                            FxBootPackageEntry *entries_out,
                                            uint8_t *scratch, uint32_t scratch_bytes,
                                            FxBootPackageBuildStats *stats_out);

FxResult fx_boot_package_build_streaming(const FxBootPackageInput *inputs, uint32_t count,
                                         const uint8_t identity[32],
                                         uint32_t flags, uint64_t selection_mask,
                                         uint32_t source_count,
                                         const FxBootPackageBuildOps *ops,
                                         FxBootPackageEntry *entries_out,
                                         uint8_t *scratch, uint32_t scratch_bytes,
                                         FxBootPackageBuildStats *stats_out);

#endif
