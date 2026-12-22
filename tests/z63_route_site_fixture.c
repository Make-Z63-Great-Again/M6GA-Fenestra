#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include "../src/platform/z63_c201/route_site.h"

#define STOCK UINT32_C(0x14337dbf)
static uint32_t code[32];
static uint32_t branch(int from, int to) {
    return UINT32_C(0x14000000) | ((uint32_t)(to - from) & UINT32_C(0x03ffffff));
}
static void veneer(int at, uintptr_t gate) {
    code[at] = UINT32_C(0xa9bf47f0); code[at + 1] = UINT32_C(0x58000070);
    code[at + 2] = UINT32_C(0xd61f0200); code[at + 3] = UINT32_C(0xd503201f);
    code[at + 4] = (uint32_t)gate; code[at + 5] = (uint32_t)((uint64_t)gate >> 32);
}
int main(void) {
    const uintptr_t gate = (uintptr_t)&code[24], other = (uintptr_t)&code[28];
    code[10] = STOCK;
    assert(fx_z63_route_site_ok(&code[10], STOCK, gate));
    veneer(16, gate);
    code[10] = branch(10, 16);
    assert(fx_z63_route_site_ok(&code[10], STOCK, gate));
    assert(!fx_z63_route_site_ok(&code[10], STOCK, other));
    assert(!fx_z63_route_site_ok(&code[10], STOCK, 0u));
    veneer(0, gate); /* backward branch */
    code[10] = branch(10, 0);
    assert(fx_z63_route_site_ok(&code[10], STOCK, gate));
    /* The shipped chain: site -> veneer -> pop wrapper -> gate. */
    veneer(0, (uintptr_t)&code[8]);
    code[8] = UINT32_C(0xa8c147f0); code[9] = branch(9, 24);
    assert(fx_z63_route_site_ok(&code[10], STOCK, gate));
    assert(!fx_z63_route_site_ok(&code[10], STOCK, other));
    code[8] = UINT32_C(0xd503201f);
    assert(!fx_z63_route_site_ok(&code[10], STOCK, gate));
    veneer(0, gate);
    code[0] = 0u;
    assert(!fx_z63_route_site_ok(&code[10], STOCK, gate));
    code[10] = branch(10, 24); /* direct */
    assert(fx_z63_route_site_ok(&code[10], STOCK, gate));
    code[10] = branch(10, 28);
    assert(!fx_z63_route_site_ok(&code[10], STOCK, gate));
    code[10] = UINT32_C(0xd503201f);
    assert(!fx_z63_route_site_ok(&code[10], STOCK, gate));
    return 0;
}
