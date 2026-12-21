#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../include/fenestra_platform.h"
#include "../src/platform/z63_c201/prores.h"
#include "../src/platform/z63_c201/sdk_services/z63_prores.h"

static FxZ63PortState host_port;

static int apply_calls;
static FxZ63PortState *apply_port;
static uint32_t apply_value, apply_movie;
static int apply_admitted;
static FxResult apply_result;

static int restore_calls;
static FxZ63PortState *restore_port;
static uint32_t restore_movie;
static FxResult restore_result;

static int row_calls;
static uint64_t row_seen[3];
static uint64_t row_stock_seen;
static uint64_t row_result;

FxResult fx_z63_prores_apply(FxZ63PortState *port, uint32_t value,
                             uint32_t movie, int admitted)
{
    apply_calls++;
    apply_port = port;
    apply_value = value;
    apply_movie = movie;
    apply_admitted = admitted;
    return apply_result;
}

FxResult fx_z63_prores_restore(FxZ63PortState *port, uint32_t movie)
{
    restore_calls++;
    restore_port = port;
    restore_movie = movie;
    return restore_result;
}

uint64_t fx_z63_prores_row_bps(const volatile uint64_t *row,
                               uint64_t stock_bps)
{
    row_calls++;
    row_seen[0] = row[0];
    row_seen[1] = row[1];
    row_seen[2] = row[2];
    row_stock_seen = stock_bps;
    return row_result;
}

static void test_prores(void)
{
    memset(&host_port, 0, sizeof(host_port));

    apply_result = FX_IO;
    assert(z63_svc_prores_apply(&host_port, FX_Z63_PRO_RES_422, 7u, 9) ==
           FX_IO);
    assert(apply_calls == 1 && apply_port == &host_port);
    assert(apply_value == FX_Z63_PRO_RES_422);
    assert(apply_movie == 1u && apply_admitted == 1);

    assert(z63_svc_prores_apply(0, FX_Z63_PRO_RES_HQ, 0u, 1) ==
           FX_ARGUMENT);
    assert(z63_svc_prores_apply(&host_port, 4u, 0u, 1) == FX_ARGUMENT);
    assert(apply_calls == 1);

    restore_result = FX_BUSY;
    assert(z63_svc_prores_restore(&host_port, 0x20u) == FX_BUSY);
    assert(restore_calls == 1 && restore_port == &host_port);
    assert(restore_movie == 1u);
    assert(z63_svc_prores_restore(0, 0u) == FX_ARGUMENT);
    assert(restore_calls == 1);

    row_result = UINT64_C(0x123456789abcdef0);
    assert(z63_svc_prores_row_bps(UINT64_C(0x11), UINT64_C(0x22),
                                  UINT64_C(0x33)) == row_result);
    assert(row_calls == 1);
    assert(row_seen[0] == UINT64_C(0x11) &&
           row_seen[1] == UINT64_C(0x22) &&
           row_seen[2] == UINT64_C(0x33));
    assert(row_stock_seen == UINT64_C(0x33));

    assert(z63_svc_prores_row_bps(0u, UINT64_C(0x22), UINT64_C(0x33)) ==
           UINT64_C(0x33));
    assert(z63_svc_prores_row_bps(UINT64_C(0x11), 0u, UINT64_C(0x33)) ==
           UINT64_C(0x33));
    assert(z63_svc_prores_row_bps(UINT64_C(0x11), UINT64_C(0x22), 0u) == 0u);
    assert(row_calls == 1);
}

int main(void)
{
    test_prores();
    puts("z63_prores_nraw_services_fixture: PASS");
    return 0;
}
