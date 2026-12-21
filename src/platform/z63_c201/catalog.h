#ifndef FENESTRA_Z63_CATALOG_H
#define FENESTRA_Z63_CATALOG_H

#include "fenestra_services.h"

/* Caller serializes scans and stops retrying after FX_CLOSE. */
FxResult fx_z63_catalog_scan(uint32_t *el0_count);
FxResult fx_z63_catalog_collect(FxModuleInventory *);
/* 1 once discovery confirmed plugins live in FX_Z63_PLUGIN_FALLBACK_DIR. */
int fx_z63_catalog_uses_fallback(void);

#endif
