/* AF, zoom, display size and lit AF points under open gate (N-RAW 6K/4K).
 *
 * Every adapter is the identity unless fx_z63_opengate_plan_kind() is nonzero
 * (the latched N-RAW open-gate plan in movie view; 0 in photo view and for
 * every other format). Then, as z63patch's open_gate_af does:
 *  - coordinate family 0x4105D31C(type, area): family 0 for area 4 and the
 *    latched size's plan types (10/12 at 6K, 11/13 at 4K);
 *  - AF local area, property 0x2024: an area 4 read becomes 0;
 *  - AF grid record 0x40F286AC(req, out): an area-4 request reads the area-0
 *    record where it exists (not all zero, kind <= 8);
 *  - zoom area, property 0x2024: 4 becomes 0;
 *  - zoom display bounds 0x403973A4: a 16:9 source rectangle gets full-height rows;
 *  - fallback display size 0x4105AA10(area, row): (4, 2) reads the area-0 entry;
 *  - lit AF points 0x40F1605C(area, w1): mode 4 (16:9 layout) for area 4, w1 != 6,
 *    becomes mode 0 (the photo layout).
 * Not ported (see docs): the area-alias producers/consumers of the AF
 * transforms and the AF class stores, which read the caller's frame. */
#include "opengate.h"
#include "item51.h"
#include "port.h"

extern uint32_t fx_z63_opengate_plan_kind(void);
extern uintptr_t fx_z63_opengate_host_base;

extern uint64_t fx_z63_af_stock_family(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_af_stock_prop(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_af_stock_grid(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_af_stock_zoom_get(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_af_stock_bounds(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_af_stock_disp(uint64_t, uint64_t, uint64_t, uint64_t,
                                     uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_af_stock_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);

#define AF_GRID_KINDS UINT64_C(0xA02B91E08)

static uintptr_t af_addr(uintptr_t address) {
    return fx_z63_opengate_host_base && address >= UINT64_C(0xA02980000) &&
                   address < UINT64_C(0xA04B00000)
               ? fx_z63_opengate_host_base + (address - UINT64_C(0xA02980000))
               : address;
}

static uint32_t af_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)af_addr(address);
}

static uint64_t af_ld64(uintptr_t address) {
    return *(const volatile uint64_t *)af_addr(address);
}

static int af_rule(const FxZ63OpenGatePolicy *p, uint32_t kind, uint32_t type, uint32_t area) {
    if (!p || area != p->plan_area || type >= 32u) return 0;
    uint32_t bit = 1u << type;
    return (kind == FX_Z63_NRAW_OPENGATE_6K && (bit & p->af_6k_mask) != 0u) ||
           (kind == FX_Z63_NRAW_OPENGATE_4K && (bit & p->af_4k_mask) != 0u);
}

uint64_t fx_z63_af_family(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint32_t kind = fx_z63_opengate_plan_kind();
    FxZ63OpenGatePolicy p;
    if (kind && fx_z63_opengate_policy_snapshot(&p) &&
        af_rule(&p, kind, (uint32_t)a0, (uint32_t)a1))
        return 0u;
    return fx_z63_af_stock_family(a0, a1, a2, a3, a4, a5, a6, a7);
}

/* Property read (1, &key, &out): with success (w0 bit 0), key 0x2024 and an
 * area 4 in out, the area becomes 0. */
uint64_t fx_z63_af_area(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_af_stock_prop(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!fx_z63_opengate_plan_kind() || !(result & 1u) || !a1 || !a2 ||
        af_ld32((uintptr_t)a1) != 0x2024u || af_ld32((uintptr_t)a2) != 4u)
        return result;
    *(volatile uint32_t *)(uintptr_t)a2 = 0u;
    return result;
}

/* Kind > 8 only on the path (type & ~1) == 0xC: kind = table 0xA02B91E08
 * [req+8 - 1] (76 entries), else 0. */
static int af_grid_kind_ok(uintptr_t req) {
    if ((af_ld32(req) & ~1u) != 0xCu) return 1;
    uint32_t kind = af_ld32(req + 8u) - 1u;
    if (kind > 0x4Bu) return 1;
    return af_ld64(AF_GRID_KINDS + 8u * kind) <= 8u;
}

/* The record is table + kind * 0xFC + area * 0x1C, copied (0x1C bytes) to
 * out; the function reads req +0..+0x1B and stores only to out. */
uint64_t fx_z63_af_grid(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t req = (uintptr_t)a0, out = (uintptr_t)a1;
    if (!fx_z63_opengate_plan_kind() || !req || !out ||
        af_ld32(req + 0xCu) != 4u || !af_grid_kind_ok(req))
        return fx_z63_af_stock_grid(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t copy[8], record[8];
    for (uint32_t i = 0u; i < 7u; ++i) copy[i] = af_ld32(req + 4u * i);
    copy[3] = 0u;
    (void)fx_z63_af_stock_grid((uint64_t)(uintptr_t)copy, (uint64_t)(uintptr_t)record,
                               a2, a3, a4, a5, a6, a7);
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < 7u; ++i) any |= record[i];
    if (!any) return fx_z63_af_stock_grid(a0, a1, a2, a3, a4, a5, a6, a7);
    return fx_z63_af_stock_grid((uint64_t)(uintptr_t)copy, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_af_zoom(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_af_stock_zoom_get(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uint32_t)a0 == 0x2024u && (uint32_t)result == 4u && fx_z63_opengate_plan_kind())
        return 0u;
    return result;
}

/* Record u16: +0 w, +2 h, +4 x0, +6 y0, +8 x1, +0xA y1. */
static void af_bounds(volatile uint16_t *b, uint32_t w, uint32_t h, uint32_t x0, uint32_t y0,
                      uint32_t x1, uint32_t y1, uint32_t ny0, uint32_t ny1, uint32_t *done) {
    if (*done || b[0] != w || b[1] != h || b[2] != x0 || b[3] != y0 || b[4] != x1 || b[5] != y1)
        return;
    b[3] = (uint16_t)ny0;
    b[5] = (uint16_t)ny1;
    *done = 1u;
}

uint64_t fx_z63_af_bounds(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_af_stock_bounds(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63OpenGatePolicy p;
    if (!a0 || !fx_z63_opengate_plan_kind() || !fx_z63_opengate_policy_snapshot(&p))
        return result;
    volatile uint16_t *b = (volatile uint16_t *)(uintptr_t)a0;
    uint32_t done = 0u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        const FxZ63OpenGateAfBound *r = &p.af_bounds[i];
        if (!r->w || !r->h) continue;
        af_bounds(b, r->w, r->h, r->x0, r->y0, r->x1, r->y1, r->ny0, r->ny1, &done);
    }
    return result;
}

uint64_t fx_z63_af_disp(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_af_stock_disp(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uint32_t)a0 == 4u && (uint32_t)a1 == 2u && fx_z63_opengate_plan_kind())
        return fx_z63_af_stock_disp(0u, 2u, a2, a3, a4, a5, a6, a7);
    return result;
}

uint64_t fx_z63_af_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                       uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = fx_z63_af_stock_lit(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uint32_t)result == 4u && (uint32_t)a0 == 4u && (uint32_t)a1 != 6u &&
        fx_z63_opengate_plan_kind())
        return 0u;
    return result;
}
