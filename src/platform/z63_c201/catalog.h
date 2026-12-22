#ifndef FENESTRA_Z63_CATALOG_H
#define FENESTRA_Z63_CATALOG_H

#include "fenestra_services.h"
#include "boot_package_cache.h"

/* Caller serializes scans and stops retrying after FX_CLOSE. */
FxResult fx_z63_catalog_scan(uint32_t *el0_count);
FxResult fx_z63_catalog_collect(FxModuleInventory *);
/* Boot-package aware collection: enumerates the plugin directory once,
 * verifies BOOTPKG.BIN against the listing when present, and returns a
 * refcounted holder via *pkg_out (caller must release it). Falls back to
 * per-file header preflight on any mismatch, missing, corrupt or stale cache. */
FxResult fx_z63_catalog_collect_pkg(FxModuleInventory *, FxZ63BootPkgHolder **pkg_out);
/* 1 once discovery confirmed plugins live in FX_Z63_PLUGIN_FALLBACK_DIR. */
int fx_z63_catalog_uses_fallback(void);
/* 1 once discovery resolved either the primary or fallback directory. */
int fx_z63_catalog_known(void);

#endif
