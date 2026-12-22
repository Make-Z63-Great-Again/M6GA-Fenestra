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
};

typedef struct {
    uint32_t entry_count;
    uint32_t table_bytes;
    uint32_t total_bytes;
    uint32_t flags;
    uint8_t identity[32];
    uint8_t digest[32];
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
 *   +32  flags (0)             +36 reserved (0)
 *   +40  target identity[32]   +72 SHA-256(entries || payload)[32]
 *   +104 reserved (0)
 * Entry wire layout: +0 name[32] NUL-padded, +32 offset, +36 bytes,
 * +40 flags (0 or HAS_MTIME), +44 mtime_kind (0/1/2), +48 mtime (u64),
 * +56 reserved (0), +64 SHA-256 of the entry bytes[32], +96 reserved (0). */

typedef struct {
    /* Whole package bytes, header included. Owned by the caller. */
    const uint8_t *data;
    uint32_t bytes;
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

/* Entry for name (case-sensitive exact match), or NULL. */
const FxBootPackageEntry *fx_boot_package_find(const FxBootPackage *, const char *name);

/* Payload pointer and byte count for a validated entry. */
const uint8_t *fx_boot_package_data(const FxBootPackage *, const FxBootPackageEntry *,
                                    uint32_t *bytes);

#endif
