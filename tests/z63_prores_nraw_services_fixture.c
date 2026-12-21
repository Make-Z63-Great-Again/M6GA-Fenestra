#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../include/fenestra_platform.h"
#include "../src/platform/z63_c201/prores.h"
#include "../src/platform/z63_c201/nraw.h"
#include "../src/platform/z63_c201/sdk_services/z63_prores.h"
#include "../src/platform/z63_c201/sdk_services/z63_nraw.h"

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

typedef struct {
    uint32_t resource_op;
    FxPlatformOwner *owner;
    uint64_t token;
    uint64_t *cookie;
    uint64_t cookie_value;
    int has_request, has_reply;
    uint64_t op, tier, bytes;
} NrawResourceSeen;

static NrawResourceSeen resource_seen[8];
static int resource_calls;
static FxResult resource_result;

FxResult fx_z63_nraw_resource(uint32_t resource_op, FxPlatformOwner *owner,
                              uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *request,
                              FxServiceReply *reply)
{
    assert(resource_calls < (int)(sizeof(resource_seen) /
                                  sizeof(resource_seen[0])));
    NrawResourceSeen *seen = &resource_seen[resource_calls++];
    memset(seen, 0, sizeof(*seen));
    seen->resource_op = resource_op;
    seen->owner = owner;
    seen->token = token;
    seen->cookie = cookie;
    if (cookie)
        seen->cookie_value = *cookie;
    seen->has_request = request != 0;
    seen->has_reply = reply != 0;
    if (request) {
        seen->op = request->arg[2];
        seen->tier = request->arg[3];
        seen->bytes = request->bytes;
    }
    return resource_result;
}

static int budget_calls;
static uint64_t budget_args[8];
static uint64_t budget_result;

uint64_t fx_z63_nraw_budget(uint64_t a0, uint64_t a1, uint64_t a2,
                            uint64_t a3, uint64_t a4, uint64_t a5,
                            uint64_t a6, uint64_t a7)
{
    budget_calls++;
    budget_args[0] = a0;
    budget_args[1] = a1;
    budget_args[2] = a2;
    budget_args[3] = a3;
    budget_args[4] = a4;
    budget_args[5] = a5;
    budget_args[6] = a6;
    budget_args[7] = a7;
    return budget_result;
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

static void test_nraw(void)
{
    FxPlatformOwner owner;
    memset(&owner, 0, sizeof(owner));
    owner.owner = 7u;
    owner.generation = 1u;
    owner.capabilities = FX_SDK_BINDING;
    const uint64_t token = UINT64_C(0x1000000010001);
    uint64_t cookie = token;

    resource_result = FX_BUSY;
    assert(z63_svc_nraw_tier(&owner, token, &cookie, FX_Z63_NRAW_HIGH) ==
           FX_BUSY);
    assert(resource_calls == 1);
    const NrawResourceSeen *seen = &resource_seen[0];
    assert(seen->resource_op == FX_RESOURCE_CALL);
    assert(seen->owner == &owner && seen->token == token);
    assert(seen->cookie == &cookie && seen->cookie_value == token);
    assert(seen->has_request && seen->has_reply);
    assert(seen->op == Z63_NRAW_SET && seen->tier == FX_Z63_NRAW_HIGH);
    assert(seen->bytes == 0u);

    assert(z63_svc_nraw_tier(&owner, token, &cookie, 4u) == FX_ARGUMENT);
    assert(z63_svc_nraw_tier(0, token, &cookie, FX_Z63_NRAW_FINE) ==
           FX_ARGUMENT);
    assert(z63_svc_nraw_tier(&owner, token, 0, FX_Z63_NRAW_FINE) ==
           FX_ARGUMENT);
    assert(z63_svc_nraw_tier(&owner, 0u, &cookie, FX_Z63_NRAW_FINE) ==
           FX_ARGUMENT);
    owner.owner = 0u;
    assert(z63_svc_nraw_tier(&owner, token, &cookie, FX_Z63_NRAW_FINE) ==
           FX_ARGUMENT);
    owner.owner = FX_MODULE_OWNER_LIMIT + 1u;
    assert(z63_svc_nraw_tier(&owner, token, &cookie, FX_Z63_NRAW_FINE) ==
           FX_ARGUMENT);
    owner.owner = 7u;
    owner.generation = 0u;
    assert(z63_svc_nraw_tier(&owner, token, &cookie, FX_Z63_NRAW_FINE) ==
           FX_ARGUMENT);
    owner.generation = 1u;
    assert(resource_calls == 1);

    uint64_t stale = token ^ 1u;
    assert(z63_svc_nraw_tier(&owner, token, &stale, FX_Z63_NRAW_FINE) ==
           FX_STALE);
    owner.capabilities = 0u;
    assert(z63_svc_nraw_tier(&owner, token, &cookie, FX_Z63_NRAW_FINE) ==
           FX_CAPABILITY);
    assert(resource_calls == 1);
    owner.capabilities = FX_SDK_BINDING;

    resource_result = FX_OK;
    assert(z63_svc_nraw_restore(&owner, token, &cookie) == FX_OK);
    assert(resource_calls == 2);
    seen = &resource_seen[1];
    assert(seen->resource_op == FX_RESOURCE_CALL);
    assert(seen->owner == &owner && seen->token == token);
    assert(seen->cookie == &cookie && seen->cookie_value == token);
    assert(seen->has_request && seen->has_reply);
    assert(seen->op == Z63_NRAW_CLEAR && seen->tier == 0u);
    assert(seen->bytes == 0u);

    assert(z63_svc_nraw_restore(0, token, &cookie) == FX_ARGUMENT);
    assert(z63_svc_nraw_restore(&owner, 0u, &cookie) == FX_ARGUMENT);
    assert(z63_svc_nraw_restore(&owner, token, 0) == FX_ARGUMENT);
    assert(resource_calls == 2);

    Z63NrawBudgetRequest request;
    memset(&request, 0, sizeof(request));
    request.bytes[0] = 10u;
    budget_result = UINT64_C(0xfeedface1234);
    assert(z63_svc_nraw_budget(&request, 1u, 2u, 3u, 4u, 5u, 6u, 7u) ==
           budget_result);
    assert(budget_calls == 1);
    assert(budget_args[0] == (uint64_t)(uintptr_t)&request);
    for (uint32_t i = 1u; i < 8u; i++)
        assert(budget_args[i] == (uint64_t)i);

    assert(z63_svc_nraw_budget(0, 1u, 2u, 3u, 4u, 5u, 6u, 7u) == 0u);
    Z63NrawBudgetRequest *misaligned =
        (Z63NrawBudgetRequest *)(void *)((uint8_t *)&request + 1u);
    assert(z63_svc_nraw_budget(misaligned, 1u, 2u, 3u, 4u, 5u, 6u, 7u) ==
           0u);
    assert(budget_calls == 1);

    /* Non-N-RAW stock requests remain a delegated pass-through. */
    request.bytes[0] = 3u;
    budget_result = 42u;
    assert(z63_svc_nraw_budget(&request, 0u, 0u, 0u, 0u, 0u, 0u, 0u) == 42u);
    assert(budget_calls == 2 && request.bytes[0] == 3u);
}

int main(void)
{
    test_prores();
    test_nraw();
    puts("z63_prores_nraw_services_fixture: PASS");
    return 0;
}
