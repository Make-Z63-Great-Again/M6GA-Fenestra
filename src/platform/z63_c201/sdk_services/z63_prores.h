#ifndef FENESTRA_Z63_SDK_PRO_RES_H
#define FENESTRA_Z63_SDK_PRO_RES_H

#include <stdint.h>
#include "fenestra_platform.h"

/*
 * z63.prores Port-internal service wrappers: APPLY, RESTORE and ROW_BPS.
 * Callers provide validated scalar values and trusted Port state; no raw
 * firmware address is accepted or exposed to EL0 modules.
 */
struct FxZ63PortState;

FxResult z63_svc_prores_apply(struct FxZ63PortState *port, uint32_t value,
                              uint32_t movie, int admitted);
FxResult z63_svc_prores_restore(struct FxZ63PortState *port, uint32_t movie);
uint64_t z63_svc_prores_row_bps(uint64_t row_key0, uint64_t row_key1,
                                uint64_t stock_bps);

#endif
