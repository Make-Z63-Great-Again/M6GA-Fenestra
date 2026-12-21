#ifndef FENESTRA_Z63_SDK_NRAW_H
#define FENESTRA_Z63_SDK_NRAW_H

#include <stdint.h>
#include "fenestra_platform.h"

/*
 * camera.video.codec_nraw Port-internal wrappers: TIER (SET), RESTORE (CLEAR) and
 * the stock-route BUDGET callback. TIER/RESTORE keep the existing lease
 * owner/token/cookie check. BUDGET takes a fixed-size typed request instead
 * of exposing a raw address argument; none of these are EL0 address APIs.
 */
#define Z63_NRAW_BUDGET_BYTES 0xC0u

typedef union Z63NrawBudgetRequest {
    uint64_t align;
    uint8_t bytes[Z63_NRAW_BUDGET_BYTES];
} Z63NrawBudgetRequest;

_Static_assert(sizeof(Z63NrawBudgetRequest) == Z63_NRAW_BUDGET_BYTES,
               "C2.01 N-RAW budget request size");

FxResult z63_svc_nraw_tier(FxPlatformOwner *owner, uint64_t token,
                           uint64_t *cookie, uint32_t tier);
FxResult z63_svc_nraw_restore(FxPlatformOwner *owner, uint64_t token,
                              uint64_t *cookie);
uint64_t z63_svc_nraw_budget(Z63NrawBudgetRequest *request, uint64_t a1,
                             uint64_t a2, uint64_t a3, uint64_t a4,
                             uint64_t a5, uint64_t a6, uint64_t a7);

#endif
