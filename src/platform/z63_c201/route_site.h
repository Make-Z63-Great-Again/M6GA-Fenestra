#ifndef FX_Z63_ROUTE_SITE_H
#define FX_Z63_ROUTE_SITE_H

#include <stdint.h>

/* A stock leaf that this Port also routes no longer holds its stock word once
 * the Port is installed. Services that call such a leaf accept two states:
 * the stock word, or a branch that ends in the Port's own gate, either
 * directly or through the installer's veneer
 * (stp x16,x17 / ldr x16 / br x16 / nop / 64-bit gate address).
 * A branch to anything else is a foreign patch and stays refused. */
static inline int fx_z63_route_site_ok(const volatile uint32_t *site,
                                       uint32_t stock, uintptr_t gate) {
    const uint32_t word = *site;
    if (word == stock) return 1;
    if ((word & UINT32_C(0xfc000000)) != UINT32_C(0x14000000) || !gate) return 0;
    int64_t words = (int64_t)(word & UINT32_C(0x03ffffff));
    if (words & (INT64_C(1) << 25)) words -= INT64_C(1) << 26;
    const uintptr_t target = (uintptr_t)((int64_t)(uintptr_t)site + words * 4);
    if (target == gate) return 1;
    const volatile uint32_t *v = (const volatile uint32_t *)target;
    return v[0] == UINT32_C(0xa9bf47f0) && v[1] == UINT32_C(0x58000070) &&
           v[2] == UINT32_C(0xd61f0200) &&
           (((uint64_t)v[5] << 32) | v[4]) == (uint64_t)gate;
}

#endif
