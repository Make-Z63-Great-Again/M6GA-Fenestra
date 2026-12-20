#ifndef FENESTRA_Z63_CATALOG_H
#define FENESTRA_Z63_CATALOG_H

#include "fenestra_resident.h"
#include "fenestra_services.h"

/* Caller serializes scans and stops retrying after FX_CLOSE. */
FxResult fx_z63_catalog_scan(uint32_t *el0_count);
FxResult fx_z63_catalog_collect(FxModuleInventory *);
int fx_z63_catalog_used_fallback(void);
uint64_t fx_z63_module_bit(const char *);
FxResult fx_z63_catalog_start_resident(FxResident **, const FxDiscoveredModule *,
                                       uint32_t owner, FxResidentHost);

#endif
