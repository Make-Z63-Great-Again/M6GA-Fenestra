/* Only the actual C2.01 Port route can authorize a report. */
#ifndef FX_Z63_FN3_ROUTE_H
#define FX_Z63_FN3_ROUTE_H
#include "fenestra_nvm_guard.h"

typedef struct {
    uint64_t gate;
    uint32_t site, before, link, reserved;
} FxPortRoute;
#include "card_port_routes.h"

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
    if (!p || p[0] != Z63_FN3_HOOK_PREV) return 0;
    uint32_t branch = p[1];
    if (branch == Z63_FN3_HOOK_STOCK || branch >> 26 != 5u) return 0;
    int32_t delta = (int32_t)(branch << 6) >> 4;
    uint64_t address = (uint64_t)((int64_t)site + delta);
    if (address & 7u) return 0;
    const volatile uint32_t *v = (const volatile uint32_t *)fw_view(address, 24u);
    if (!v || v[0] != 0xa9bf47f0u || v[1] != 0x58000070u ||
        v[2] != 0xd61f0200u || v[3] != 0xd503201fu) return 0;
    uint64_t dest = v[4] | ((uint64_t)v[5] << 32);
    for (size_t i = 0; i < sizeof(fx_card_port_routes) / sizeof(fx_card_port_routes[0]); ++i) {
        const FxPortRoute *r = &fx_card_port_routes[i];
        if (r->site == site)
            return dest && r->gate == dest && !r->link && r->before == Z63_FN3_HOOK_STOCK;
    }
    return 0;
}

extern int fx_z63_fn3_callback_owned(const FxPlatformOwner *owner);

static int fn3_authorized(const FxPlatformOwner *owner)
{
    return fx_port_nvm_guard_active() && fx_z63_fn3_callback_owned(owner);
}
#endif
