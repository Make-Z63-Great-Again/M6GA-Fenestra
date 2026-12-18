#ifndef FENESTRA_Z63_CATALOG_H
#define FENESTRA_Z63_CATALOG_H

#include "fenestra_services.h"
#include "fenestra_resident.h"

/* Caller serializes scans and stops retrying after FX_CLOSE. */
FxResult fx_z63_catalog_scan(uint32_t *el0_count);
FxResult fx_z63_catalog_collect(FxModuleInventory *);
/* Start one discovered native resident (.wlm v4) module through the shared
 * Core loader, reading its package from the same card directory. */
FxResult fx_z63_catalog_start_resident(FxResident **out, const FxDiscoveredModule *entry,
                                       uint32_t owner, FxResidentHost host);

#endif
