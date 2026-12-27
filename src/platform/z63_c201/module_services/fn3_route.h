/* Only the actual C2.01 Port route can authorize a report. */
#ifndef FX_Z63_FN3_ROUTE_H
#define FX_Z63_FN3_ROUTE_H
#include "fenestra_nvm_guard.h"

#include "installed_route.h"

_Static_assert(FN3_INPUT_ROUTE_ID == FX_Z63_FN3_INPUT_ROUTE_V1 &&
               FN3_INPUT_SITE == Z63_FN3_HOOK_SITE &&
               FN3_INPUT_STOCK == Z63_FN3_HOOK_STOCK && FN3_INPUT_CONSUME == Z63_FN3_REPORT_CONSUME &&
               FN3_INPUT_KEY_COUNT == 3u && FN3_INPUT_KEY_0 == Z63_FN3_KEY_F2 &&
               FN3_INPUT_KEY_1 == Z63_FN3_KEY_F3 && FN3_INPUT_KEY_2 == Z63_FN3_KEY_G2,
               "mismatched C2.01 input route");

static int fn3_route_owned(void)
{
    const uint64_t site = Z63_FN3_HOOK_SITE;
    const volatile uint32_t *p = (const volatile uint32_t *)fw_view(site - 4u, 8u);
    return p && p[0] == Z63_FN3_HOOK_PREV &&
           fw_installed_route(site, p[1], Z63_FN3_HOOK_STOCK, 0u);
}

extern FxResult fx_z63_fn3_choice(const FxPlatformOwner *owner, const FxServiceRequest *q,
                                  uint32_t *slot, uint32_t *index);
extern int fx_z63_fn3_callback_owned(const FxPlatformOwner *owner);

static int fn3_authorized(const FxPlatformOwner *owner)
{
    return fx_port_nvm_guard_active() && fx_z63_fn3_callback_owned(owner);
}
#endif
