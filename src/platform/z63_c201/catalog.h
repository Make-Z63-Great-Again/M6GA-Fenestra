#ifndef FENESTRA_Z63_CATALOG_H
#define FENESTRA_Z63_CATALOG_H

#include "fenestra_services.h"
#include "boot_package_cache.h"

/* Caller serializes scans and stops retrying after FX_CLOSE. */
FxResult fx_z63_catalog_scan(uint32_t *el0_count);
FxResult fx_z63_catalog_collect(FxModuleInventory *);
/* Boot-package aware collection: tries a 3-op direct read (open+read+close,
 * zero directory calls) of BOOTPKG.BIN first so priority module 0 (rawprec)
 * starts immediately; caller then calls fx_z63_catalog_verify_deferred() after
 * priority entry to detect 22-vs-23 / .disabled / size / mtime mismatches.
 * Falls back immediately to directory scan + .BAK + per-file preflight when
 * BOOTPKG.BIN is missing, corrupt, stale or too large. */
FxResult fx_z63_catalog_collect_pkg(FxModuleInventory *, FxZ63BootPkgHolder **pkg_out);
/* 1 if the last fx_z63_catalog_collect_pkg loaded directly from BOOTPKG.BIN
 * without scanning the directory yet. */
int fx_z63_catalog_needs_dir_verify(void);
/* Performs the single deferred directory scan after rawprec enters. Updates
 * boot-package metadata; on mismatch/overflow sets *matched_out=0, marks
 * FX_Z63_BPKG_MISMATCH, and populates *fallback_out for per-file fallback. */
FxResult fx_z63_catalog_verify_deferred(FxZ63BootPkgHolder *holder,
                                        FxModuleInventory *fallback_out,
                                        int *matched_out);
/* Runtime plugin replacement (hot_load.c). Settings worker only. */
typedef struct {
    char id[FX_MODULE_ID_BYTES];
    char file[FX_MODULE_FILE_BYTES];
    uint32_t bytes;
} FxZ63CatalogFile;
/* The enabled .wlm files on the card now; names that occur twice are left out. */
FxResult fx_z63_catalog_list(FxZ63CatalogFile *out, uint32_t capacity, uint32_t *count);
/* Reads one whole package into RAM and checks header, target, capabilities and
 * the embedded SHA-256. *out holds the bytes, *entry what starts them. */
FxResult fx_z63_catalog_read(const FxZ63CatalogFile *, FxDiscoveredModule *entry, FxZ63BootPkgHolder **out);
/* The same package from BOOTPKG.BIN or BOOTPKG.BAK, found by its digest: the
 * copy that is running, after its own file was replaced. FX_EMPTY if neither
 * package has it. */
FxResult fx_z63_catalog_read_kept(const char *id, const uint8_t digest[32], uint32_t bytes,
                                  FxZ63BootPkgHolder **out);
/* 1 once discovery confirmed plugins live in FX_Z63_PLUGIN_FALLBACK_DIR. */
int fx_z63_catalog_uses_fallback(void);
/* 1 once discovery resolved either the primary or fallback directory. */
int fx_z63_catalog_known(void);

#endif
