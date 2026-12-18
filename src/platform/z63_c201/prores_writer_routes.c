#include "prores_writer_routes.h"
#include "prores_writer.h"
#include "item51.h"

#define TYPE_MODE_ADDR UINT64_C(0xa03324d6c)
#define TYPE_RANGE1_ADDR UINT64_C(0xa03324d74)
#define TYPE_RANGE2_ADDR UINT64_C(0xa03324d70)
#define TYPE_VALUE_ADDR UINT64_C(0xa03324d68)
#define TYPE_OUT_ADDR UINT64_C(0xa03324df4)
#define TYPE_PASSED UINT64_C(0xa03324e00)
#define TEMPLATE_LEN 0x56u
#define NCTG_POINTER UINT64_C(0xa02993530)
#define NCTG_STOCK UINT64_C(0x40707038)
#define NCTG_REQUEST_TYPE_OFF 0x20u
#define NCTG_REQUEST_GUARD_OFF 0xecu
#define NCTG_CLASS_OFF 0xa8u

#if defined(__aarch64__)
#define NCTG_RANGE_OK(a) ((a) >= UINT64_C(0xa00000000) && (a) < UINT64_C(0xa40000000))
#else
#define NCTG_RANGE_OK(a) ((a) != 0u)
#endif

extern uint64_t fx_z63_prores_stock_type(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_prores_stock_template(uint64_t, uint64_t, uint64_t, uint64_t,
                                             uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_prores_stock_fourcc(uint64_t);
extern uint64_t fx_z63_prores_stock_nctg(uint64_t, uint64_t);

/* Every non-HQ rewrite is bounded by the Fenestra master switch: with it Off
 * the routes are transparent and the stock ProRes HQ writer runs unchanged. */
static int writer_active(const FxZ63PortState *p)
{
    return p && p->prores_writer_ready && p->prores_writer_active &&
           fx_z63_item51_master(&p->item51);
}

#if defined(__aarch64__)
#define TEMPLATE_ADDR UINT64_C(0x42b7145a)
#define TYPE_MODE (*(volatile uint32_t *)(uintptr_t)TYPE_MODE_ADDR)
#define TYPE_RANGE1 (*(volatile uint32_t *)(uintptr_t)TYPE_RANGE1_ADDR)
#define TYPE_RANGE2 (*(volatile uint32_t *)(uintptr_t)TYPE_RANGE2_ADDR)
#define TYPE_VALUE (*(volatile uint32_t *)(uintptr_t)TYPE_VALUE_ADDR)
#define TYPE_OUT (*(volatile uint32_t *)(uintptr_t)TYPE_OUT_ADDR)
#define NCTG_SLOT (*(volatile uintptr_t *)(uintptr_t)NCTG_POINTER)
#else
extern uintptr_t fx_test_z63_prores_template_address;
#define TEMPLATE_ADDR fx_test_z63_prores_template_address
extern uint32_t fx_test_z63_prores_type_mode, fx_test_z63_prores_type_range1;
extern uint32_t fx_test_z63_prores_type_range2, fx_test_z63_prores_type_value;
extern uint32_t fx_test_z63_prores_type_out;
extern uintptr_t fx_test_z63_prores_nctg_pointer;
#define TYPE_MODE fx_test_z63_prores_type_mode
#define TYPE_RANGE1 fx_test_z63_prores_type_range1
#define TYPE_RANGE2 fx_test_z63_prores_type_range2
#define TYPE_VALUE fx_test_z63_prores_type_value
#define TYPE_OUT fx_test_z63_prores_type_out
#define NCTG_SLOT fx_test_z63_prores_nctg_pointer
#endif

uint64_t fx_z63_prores_type_route(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7,
                                  uint64_t x8)
{
    FxZ63PortState *p = fx_z63_port_state();
    if (writer_active(p) &&
        p->prores_grade >= 1u && p->prores_grade <= 3u &&
        TYPE_MODE == 0u &&
        (uint32_t)(TYPE_RANGE1 - 1u) < 3u && (uint32_t)(TYPE_RANGE2 - 1u) < 3u &&
        TYPE_VALUE == 0u && x8 == TYPE_PASSED && TYPE_OUT == 0u)
        TYPE_OUT = p->prores_grade;
    return fx_z63_prores_stock_type(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_prores_template_route(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    FxZ63PortState *p = fx_z63_port_state();
    if (writer_active(p) &&
        p->prores_grade >= 1u && p->prores_grade <= 3u &&
        a1 == TEMPLATE_ADDR && (uint32_t)a2 == TEMPLATE_LEN) {
        uint8_t copy[FX_Z63_PRO_RES_TEMPLATE_LEN];
        if (fx_z63_prores_writer_template((const uint8_t *)(uintptr_t)a1, copy,
                                          TEMPLATE_LEN, p->prores_grade))
            return fx_z63_prores_stock_template(a0, (uint64_t)(uintptr_t)copy, a2, a3,
                                                a4, a5, a6, a7);
    }
    return fx_z63_prores_stock_template(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_prores_fourcc_route(uint64_t a0)
{
    uint64_t result = fx_z63_prores_stock_fourcc(a0);
    FxZ63PortState *p = fx_z63_port_state();
    if (writer_active(p))
        return fx_z63_prores_writer_fourcc((uint32_t)result);
    return result;
}

uint64_t fx_z63_prores_type_route_frame(const uint64_t *frame)
{
    return fx_z63_prores_type_route(frame[0], frame[1], frame[2], frame[3],
                                    frame[4], frame[5], frame[6], frame[7], frame[8]);
}

uint64_t fx_z63_prores_fourcc_route_frame(const uint64_t *frame)
{
    return fx_z63_prores_fourcc_route(frame[0]);
}

uint64_t fx_z63_prores_nctg_route(uint64_t a0, uint64_t a1)
{
    uint64_t result = fx_z63_prores_stock_nctg(a0, a1);
    FxZ63PortState *p = fx_z63_port_state();
    if (writer_active(p) && p->prores_grade == 0u &&
        (uint32_t)result == 1u &&
        NCTG_RANGE_OK(a0) && NCTG_RANGE_OK(a1) &&
        *(const volatile uint8_t *)(uintptr_t)(a0 + NCTG_REQUEST_GUARD_OFF) == 0u &&
        *(const volatile uint32_t *)(uintptr_t)(a0 + NCTG_REQUEST_TYPE_OFF) == 4u &&
        *(const volatile uint32_t *)(uintptr_t)(a1 + NCTG_CLASS_OFF) == 0u) {
        volatile uint8_t *out = (volatile uint8_t *)(uintptr_t)(a1 + NCTG_CLASS_OFF);
        out[0] = 1u;
        out[1] = 0u;
        out[2] = 0u;
        out[3] = 0u;
    }
    return result;
}

void fx_z63_prores_writer_probe(FxZ63PortState *port)
{
    if (!port) return;
    port->prores_writer_active = 0u;
    port->prores_writer_ready =
        NCTG_SLOT == (uintptr_t)NCTG_STOCK ||
        NCTG_SLOT == (uintptr_t)fx_z63_prores_nctg_route ? 1u : 0u;
}

FxResult fx_z63_prores_writer_install(FxZ63PortState *port)
{
    if (!port) return FX_ARGUMENT;
    if (NCTG_SLOT == (uintptr_t)fx_z63_prores_nctg_route) {
        port->prores_nctg_installed = 1u;
        port->prores_writer_ready = 1u;
        port->prores_writer_active = 1u;
        return FX_OK;
    }
    if (NCTG_SLOT != (uintptr_t)NCTG_STOCK) {
        port->prores_writer_ready = 0u;
        port->prores_writer_active = 0u;
        return FX_CAPABILITY;
    }
    NCTG_SLOT = (uintptr_t)fx_z63_prores_nctg_route;
    if (NCTG_SLOT == (uintptr_t)fx_z63_prores_nctg_route) {
        port->prores_nctg_installed = 1u;
        port->prores_writer_ready = 1u;
        port->prores_writer_active = 1u;
        return FX_OK;
    }
    port->prores_writer_ready = 0u;
    port->prores_writer_active = 0u;
    return FX_INTEGRITY;
}

void fx_z63_prores_writer_restore(FxZ63PortState *port)
{
    if (!port) return;
    if (port->prores_nctg_installed && NCTG_SLOT == (uintptr_t)fx_z63_prores_nctg_route)
        NCTG_SLOT = (uintptr_t)NCTG_STOCK;
    port->prores_nctg_installed = 0u;
    port->prores_writer_active = 0u;
}

int fx_z63_prores_writer_route_available(FxZ63PortState *port)
{
    if (!port || !port->prores_writer_ready) return 0;
    /* Consult the live slot, not just the attach-time probe: a preimage that
     * moved since attach must not keep advertising the non-HQ grades. */
    return NCTG_SLOT == (uintptr_t)NCTG_STOCK ||
           NCTG_SLOT == (uintptr_t)fx_z63_prores_nctg_route ? 1 : 0;
}
