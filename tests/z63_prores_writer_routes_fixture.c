#include "../src/platform/z63_c201/prores_writer_routes.h"
#include "../src/platform/z63_c201/prores_writer.h"
#include "../src/platform/z63_c201/record_session.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_prores_type_mode, fx_test_z63_prores_type_range1;
uint32_t fx_test_z63_prores_type_range2, fx_test_z63_prores_type_value;
uint32_t fx_test_z63_prores_type_out;
uintptr_t fx_test_z63_prores_nctg_pointer = 0x40707038u;
uintptr_t fx_test_z63_prores_template_address;

static uint64_t stock_calls;
static uint64_t stock_template_pointer;
static uint8_t stock_template_copy[FX_Z63_PRO_RES_TEMPLATE_LEN];
static uint32_t stock_fourcc_value;

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
int fx_z63_port_admits_modules(void) { return 1; }

uint64_t fx_z63_prores_stock_type(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_calls;
    return a0 + 0x10u;
}

uint64_t fx_z63_prores_stock_template(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                      uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a0; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++stock_calls;
    stock_template_pointer = a1;
    memcpy(stock_template_copy, (const void *)(uintptr_t)a1, sizeof(stock_template_copy));
    return 0x22u;
}

uint64_t fx_z63_prores_stock_fourcc(uint64_t a0)
{
    (void)a0;
    ++stock_calls;
    return stock_fourcc_value;
}

uint64_t fx_z63_prores_stock_nctg(uint64_t a0, uint64_t a1)
{
    (void)a0; (void)a1;
    ++stock_calls;
    return 1u;
}

static void reset(void)
{
    memset(&host_port, 0, sizeof(host_port));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    host_port.prores_writer_ready = 1u;
    host_port.prores_writer_active = 1u;
    host_port.prores_grade = 0u;
    fx_test_z63_prores_type_mode = 0u;
    fx_test_z63_prores_type_range1 = 2u;
    fx_test_z63_prores_type_range2 = 2u;
    fx_test_z63_prores_type_value = 0u;
    fx_test_z63_prores_type_out = 0u;
    fx_test_z63_prores_nctg_pointer = 0x40707038u;
    stock_calls = 0u;
    stock_template_pointer = 0u;
    memset(stock_template_copy, 0, sizeof(stock_template_copy));
    stock_fourcc_value = 0u;
}

static void template_grade(uint32_t grade, char tail, uint8_t length, const char *name)
{
    host_port.prores_grade = grade;
    stock_template_pointer = 0u;
    uint64_t result = fx_z63_prores_template_route(1u, fx_test_z63_prores_template_address, 0x56u,
                                                   4u, 5u, 6u, 7u, 8u);
    assert(result == 0x22u);
    assert(stock_template_pointer != fx_test_z63_prores_template_address);
    assert(stock_template_copy[4] == 'a' && stock_template_copy[7] == (uint8_t)tail);
    assert(stock_template_copy[FX_Z63_PRO_RES_NAME_LEN_OFF] == length);
    assert(memcmp(stock_template_copy + FX_Z63_PRO_RES_NAME_OFF, name, length) == 0);
}

int main(void)
{
    reset();
    host_port.prores_grade = 2u;
    assert(fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 0xa03324e00u) == 0x11u);
    assert(fx_test_z63_prores_type_out == 2u && stock_calls == 1u);

    /* Fenestra master switch Off: every non-HQ rewrite is transparent. */
    reset();
    host_port.prores_grade = 2u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 0xa03324e00u);
    assert(fx_test_z63_prores_type_out == 0u && stock_calls == 1u);
    stock_fourcc_value = 0x6170636eu;
    assert(fx_z63_prores_fourcc_route(0u) == 0x6170636eu);
    uint8_t off_request[0x100] = {0}, off_out[0x100] = {0};
    *(uint32_t *)(off_request + 0x20u) = 4u;
    assert(fx_z63_prores_nctg_route((uint64_t)(uintptr_t)off_request,
                                    (uint64_t)(uintptr_t)off_out) == 1u);
    assert(*(uint32_t *)(off_out + 0xa8u) == 0u);

    reset();
    host_port.prores_grade = 0u;
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 0xa03324e00u);
    assert(fx_test_z63_prores_type_out == 0u);

    reset();
    host_port.prores_grade = 2u;
    fx_test_z63_prores_type_mode = 1u;
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 0xa03324e00u);
    assert(fx_test_z63_prores_type_out == 0u);

    reset();
    host_port.prores_grade = 2u;
    fx_test_z63_prores_type_out = 5u;
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 0xa03324e00u);
    assert(fx_test_z63_prores_type_out == 5u);

    reset();
    uint8_t stock[FX_Z63_PRO_RES_TEMPLATE_LEN];
    memset(stock, 0, sizeof(stock));
    memcpy(stock + 4, "apch", 4);
    stock[FX_Z63_PRO_RES_NAME_LEN_OFF] = 19u;
    memcpy(stock + FX_Z63_PRO_RES_NAME_OFF, "Apple ProRes 422 HQ", 19u);
    fx_test_z63_prores_template_address = (uintptr_t)stock;
    template_grade(1u, 'n', 16u, "Apple ProRes 422");
    template_grade(2u, 's', 19u, "Apple ProRes 422 LT");
    template_grade(3u, 'o', 22u, "Apple ProRes 422 Proxy");
    host_port.prores_grade = 0u;
    stock_template_pointer = 0u;
    fx_z63_prores_template_route(1u, fx_test_z63_prores_template_address, 0x56u, 4u, 5u, 6u, 7u, 8u);
    assert(stock_template_pointer == fx_test_z63_prores_template_address);

    reset();
    stock_fourcc_value = 0x6170636eu;
    assert(fx_z63_prores_fourcc_route(0u) == 0x61706368u);
    stock_fourcc_value = 0x61706373u;
    assert(fx_z63_prores_fourcc_route(0u) == 0x61706368u);
    stock_fourcc_value = 0x6170636fu;
    assert(fx_z63_prores_fourcc_route(0u) == 0x61706368u);
    host_port.prores_writer_ready = 0u;
    stock_fourcc_value = 0x6170636eu;
    assert(fx_z63_prores_fourcc_route(0u) == 0x6170636eu);

    reset();
    uint8_t request[0x100] = {0}, out[0x100] = {0};
    memset(request, 0, sizeof(request));
    memset(out, 0, sizeof(out));
    *(uint32_t *)(request + 0x20u) = 4u;
    *(uint32_t *)(out + 0xa8u) = 0u;
    host_port.prores_grade = 0u;
    assert(fx_z63_prores_nctg_route((uint64_t)(uintptr_t)request, (uint64_t)(uintptr_t)out) == 1u);
    assert(*(uint32_t *)(out + 0xa8u) == 1u);
    memset(out, 0, sizeof(out));
    host_port.prores_grade = 1u;
    fx_z63_prores_nctg_route((uint64_t)(uintptr_t)request, (uint64_t)(uintptr_t)out);
    assert(*(uint32_t *)(out + 0xa8u) == 0u);

    reset();
    host_port.prores_grade = 2u;
    host_port.prores_writer_active = 0u;
    assert(fx_z63_prores_writer_install(&host_port) == FX_OK);
    assert(host_port.prores_writer_ready == 1u && host_port.prores_writer_active == 1u &&
           host_port.prores_nctg_installed == 1u);
    assert(fx_test_z63_prores_nctg_pointer == (uintptr_t)fx_z63_prores_nctg_route);
    fx_z63_prores_writer_restore(&host_port);
    assert(fx_test_z63_prores_nctg_pointer == 0x40707038u &&
           host_port.prores_writer_ready == 1u && host_port.prores_writer_active == 0u &&
           host_port.prores_nctg_installed == 0u);

    reset();
    fx_test_z63_prores_nctg_pointer = 0x1234u;
    host_port.prores_writer_active = 0u;
    assert(fx_z63_prores_writer_install(&host_port) == FX_CAPABILITY);
    assert(fx_test_z63_prores_nctg_pointer == 0x1234u && host_port.prores_writer_ready == 0u &&
           host_port.prores_writer_active == 0u);

    reset();
    host_port.prores_writer_active = 0u;
    fx_z63_prores_writer_probe(&host_port);
    assert(host_port.prores_writer_ready == 1u && host_port.prores_writer_active == 0u);
    fx_test_z63_prores_nctg_pointer = 0x1234u;
    fx_z63_prores_writer_probe(&host_port);
    assert(host_port.prores_writer_ready == 0u);
    fx_test_z63_prores_nctg_pointer = (uintptr_t)fx_z63_prores_nctg_route;
    fx_z63_prores_writer_probe(&host_port);
    assert(host_port.prores_writer_ready == 1u);

    reset();
    host_port.prores_grade = 2u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    fx_z63_prores_type_route(1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 0xa03324e00u);
    assert(fx_test_z63_prores_type_out == 0u);
    fx_test_z63_prores_template_address = (uintptr_t)stock;
    stock_template_pointer = 0u;
    fx_z63_prores_template_route(1u, fx_test_z63_prores_template_address, 0x56u, 4u, 5u, 6u, 7u, 8u);
    assert(stock_template_pointer == fx_test_z63_prores_template_address);
    stock_fourcc_value = 0x6170636eu;
    assert(fx_z63_prores_fourcc_route(0u) == 0x6170636eu);
    uint8_t request_off[0x100] = {0}, out_off[0x100] = {0};
    *(uint32_t *)(request_off + 0x20u) = 4u;
    assert(fx_z63_prores_nctg_route((uint64_t)(uintptr_t)request_off,
                                    (uint64_t)(uintptr_t)out_off) == 1u);
    assert(*(uint32_t *)(out_off + 0xa8u) == 0u);

    puts("fixture: G4 writer routes type/template/fourcc/NCTG and NCTG pointer preimage");
    return 0;
}
