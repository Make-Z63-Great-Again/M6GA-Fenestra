/* Match the installed branch and its phase-switch veneer to the generated PIE route. */
#ifndef FX_Z63_INSTALLED_ROUTE_H
#define FX_Z63_INSTALLED_ROUTE_H
#include <stddef.h>
#include "firmware.h"

typedef struct {
    uint64_t gate;
    uint32_t site, before, link, reserved;
} FxPortRoute;
#include "card_port_routes.h"

static inline int fw_installed_route(uint64_t site, uint32_t word, uint32_t stock, uint32_t link)
{
    if (word == stock || word >> 26 != (link ? 0x25u : 5u)) return 0;
    const int32_t delta = (int32_t)(word << 6) >> 4;
    const uint64_t target = (uint64_t)((int64_t)site + delta);
    if (target & 7u) return 0;
    const volatile uint32_t *v = (const volatile uint32_t *)fw_view(target, 24u);
    if (!v || v[0] != 0xa9bf47f0u || v[1] != 0x58000070u ||
        v[2] != 0xd61f0200u || v[3] != 0xd503201fu) return 0;
    const uint64_t gate = ((uint64_t)v[5] << 32) | v[4];
    /* build_card_fenestra emits the table in increasing site order. */
    size_t lo = 0u, hi = sizeof fx_card_port_routes / sizeof fx_card_port_routes[0];
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2u;
        const FxPortRoute *r = &fx_card_port_routes[mid];
        if (site < r->site) hi = mid;
        else if (site > r->site) lo = mid + 1u;
        else return gate && gate == r->gate && r->before == stock && r->link == link;
    }
    return 0;
}
#endif
