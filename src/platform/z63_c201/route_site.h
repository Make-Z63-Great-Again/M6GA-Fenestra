#ifndef FX_Z63_ROUTE_SITE_H
#define FX_Z63_ROUTE_SITE_H

#include <stdint.h>

/* Target of a B or BL, or 0 when the word is anything else. */
static inline uintptr_t fx_z63_call_target(const volatile uint32_t *at) {
    const uint32_t word = *at;
    if ((word & UINT32_C(0x7c000000)) != UINT32_C(0x14000000)) return 0u;
    int64_t words = (int64_t)(word & UINT32_C(0x03ffffff));
    if (words & (INT64_C(1) << 25)) words -= INT64_C(1) << 26;
    return (uintptr_t)((int64_t)(uintptr_t)at + words * 4);
}
/* The same for a B only. */
static inline uintptr_t fx_z63_branch_target(const volatile uint32_t *at) {
    return *at >> 31 ? 0u : fx_z63_call_target(at);
}

/* Does a route's branch, which goes to `target`, end at the Port's own `gate`?
 *   site:    b or bl veneer
 *   veneer:  stp x16,x17 / ldr x16 / br x16 / nop / 64-bit address
 *   wrapper: ldp x16,x17 / b gate */
static inline int fx_z63_route_leads_to(uintptr_t target, uintptr_t gate) {
    if (!target || !gate) return 0;
    if (target == gate) return 1;
    const volatile uint32_t *v = (const volatile uint32_t *)target;
    if (v[0] != UINT32_C(0xa9bf47f0) || v[1] != UINT32_C(0x58000070) ||
        v[2] != UINT32_C(0xd61f0200))
        return 0;
    const uint64_t next = ((uint64_t)v[5] << 32) | v[4];
    if (next == (uint64_t)gate) return 1;
    if (!next || (next & 3u)) return 0;
    const volatile uint32_t *w = (const volatile uint32_t *)(uintptr_t)next;
    return w[0] == UINT32_C(0xa8c147f0) && fx_z63_branch_target(&w[1]) == gate;
}

/* A stock leaf that this Port also routes no longer holds its stock word once
 * the Port is installed. Services that call such a leaf accept two states:
 * the stock word, or the installed route followed to the Port's own gate.
 * A branch to anything else is a foreign patch and stays refused. */
static inline int fx_z63_route_site_ok(const volatile uint32_t *site,
                                       uint32_t stock, uintptr_t gate) {
    return *site == stock || fx_z63_route_leads_to(fx_z63_branch_target(site), gate);
}

#endif
