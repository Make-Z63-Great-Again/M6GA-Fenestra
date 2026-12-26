/* AF, zoom, display size and lit AF points under latched open-gate plan
 * (N-RAW 6K/4K) for Nikon Z6III C2.01.
 * Ported from origin/thin-all-20261223 (opengate_af.c).
 * All firmware hex addresses live solely in opengate_addrs.h (R-ARCH-11). */
#include "opengate_addrs.h"
#include "port_opengate.h"

typedef uint64_t (*AfStockFn)(uint64_t, uint64_t, uint64_t, uint64_t,
                              uint64_t, uint64_t, uint64_t, uint64_t);

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define AF_CALL_STOCK(addr, a0, a1, a2, a3, a4, a5, a6, a7) \
    (((AfStockFn)(uintptr_t)(addr))(a0, a1, a2, a3, a4, a5, a6, a7))
static uint64_t stock_family(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_FAMILY, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_prop(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_PROP, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_grid(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_GRID, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_zoom_get(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_ZOOM_GET, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_bounds(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_BOUNDS, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_disp(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_DISP, a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint64_t stock_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return AF_CALL_STOCK(Z63_AF_STOCK_LIT, a0, a1, a2, a3, a4, a5, a6, a7);
}
#else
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
#define stock_family   fx_z63_af_stock_family
#define stock_prop     fx_z63_af_stock_prop
#define stock_grid     fx_z63_af_stock_grid
#define stock_zoom_get fx_z63_af_stock_zoom_get
#define stock_bounds   fx_z63_af_stock_bounds
#define stock_disp     fx_z63_af_stock_disp
#define stock_lit      fx_z63_af_stock_lit
#endif

static uintptr_t af_addr(uintptr_t address) {
    return fx_z63_opengate_host_base && address >= Z63_OG_HOST_SPAN_BEGIN &&
                   address < Z63_OG_HOST_SPAN_END
               ? fx_z63_opengate_host_base + (address - Z63_OG_HOST_SPAN_BEGIN)
               : address;
}

static uint32_t af_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)af_addr(address);
}

static uint64_t af_ld64(uintptr_t address) {
    return *(const volatile uint64_t *)af_addr(address);
}

static int af_rule(const FxZ63OpenGatePolicy *p, uint32_t kind, uint32_t type, uint32_t area) {
    if (!p || area != p->plan_area || type >= 32u)
        return 0;
    uint32_t bit = 1u << type;
    return (kind == FX_Z63_OG_KIND_6K && (bit & p->af_6k_mask) != 0u) ||
           (kind == FX_Z63_OG_KIND_4K && (bit & p->af_4k_mask) != 0u);
}

uint64_t fx_z63_af_family(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint32_t kind = fx_z63_opengate_plan_kind();
    FxZ63OpenGatePolicy p;
    if (kind && fx_z63_opengate_policy_snapshot(&p) &&
        af_rule(&p, kind, (uint32_t)a0, (uint32_t)a1))
        return 0u;
    return stock_family(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_af_area(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_prop(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!fx_z63_opengate_plan_kind() || !(result & 1u) || !a1 || !a2 ||
        af_ld32((uintptr_t)a1) != 0x2024u || af_ld32((uintptr_t)a2) != 4u)
        return result;
    *(volatile uint32_t *)(uintptr_t)a2 = 0u;
    return result;
}

static int af_grid_kind_ok(uintptr_t req) {
    if ((af_ld32(req) & ~1u) != 0x0cu)
        return 1;
    uint32_t kind = af_ld32(req + 8u) - 1u;
    if (kind > 0x4bu)
        return 1;
    return af_ld64(Z63_OG_AF_GRID_KINDS + 8u * kind) <= 8u;
}

uint64_t fx_z63_af_grid(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t req = (uintptr_t)a0, out = (uintptr_t)a1;
    if (!fx_z63_opengate_plan_kind() || !req || !out ||
        af_ld32(req + 0x0cu) != 4u || !af_grid_kind_ok(req))
        return stock_grid(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t copy[8], record[8];
    for (uint32_t i = 0u; i < 7u; ++i)
        copy[i] = af_ld32(req + 4u * i);
    copy[3] = 0u;
    (void)stock_grid((uint64_t)(uintptr_t)copy, (uint64_t)(uintptr_t)record,
                     a2, a3, a4, a5, a6, a7);
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < 7u; ++i)
        any |= record[i];
    if (!any)
        return stock_grid(a0, a1, a2, a3, a4, a5, a6, a7);
    return stock_grid((uint64_t)(uintptr_t)copy, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_af_zoom(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_zoom_get(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uint32_t)a0 == 0x2024u && (uint32_t)result == 4u && fx_z63_opengate_plan_kind())
        return 0u;
    return result;
}

static void af_bounds(volatile uint16_t *b, uint32_t w, uint32_t h,
                      uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1,
                      uint32_t ny0, uint32_t ny1, uint32_t *done) {
    if (*done || b[0] != w || b[1] != h || b[2] != x0 ||
        b[3] != y0 || b[4] != x1 || b[5] != y1)
        return;
    b[3] = (uint16_t)ny0;
    b[5] = (uint16_t)ny1;
    *done = 1u;
}

uint64_t fx_z63_af_bounds(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_bounds(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63OpenGatePolicy p;
    if (!a0 || !fx_z63_opengate_plan_kind() || !fx_z63_opengate_policy_snapshot(&p))
        return result;
    volatile uint16_t *b = (volatile uint16_t *)(uintptr_t)a0;
    uint32_t done = 0u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        const FxZ63OpenGateAfBound *r = &p.af_bounds[i];
        if (!r->w || !r->h)
            continue;
        af_bounds(b, r->w, r->h, r->x0, r->y0, r->x1, r->y1, r->ny0, r->ny1, &done);
    }
    return result;
}

uint64_t fx_z63_af_disp(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                        uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_disp(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uint32_t)a0 == 4u && (uint32_t)a1 == 2u && fx_z63_opengate_plan_kind())
        return stock_disp(0u, 2u, a2, a3, a4, a5, a6, a7);
    return result;
}

uint64_t fx_z63_af_lit(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                       uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_lit(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uint32_t)result == 4u && (uint32_t)a0 == 4u && (uint32_t)a1 != 6u &&
        fx_z63_opengate_plan_kind())
        return 0u;
    return result;
}
