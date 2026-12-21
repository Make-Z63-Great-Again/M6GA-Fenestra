#include "z63_nraw.h"
#include "../nraw.h"

static FxResult nraw_call(uint32_t op, uint32_t tier,
                          FxPlatformOwner *owner, uint64_t token,
                          uint64_t *cookie)
{
    if (!owner || !cookie || !token)
        return FX_ARGUMENT;
    if (!owner->owner || owner->owner > FX_MODULE_OWNER_LIMIT ||
        !owner->generation)
        return FX_ARGUMENT;
    if (*cookie != token)
        return FX_STALE;
    if (!(owner->capabilities & FX_SDK_BINDING))
        return FX_CAPABILITY;
    FxServiceRequest request = {0};
    FxServiceReply reply = {0};
    request.arg[2] = op;
    if (op == Z63_NRAW_SET)
        request.arg[3] = tier;
    return fx_z63_nraw_resource(FX_RESOURCE_CALL, owner, token, cookie,
                                &request, &reply);
}

FxResult z63_svc_nraw_tier(FxPlatformOwner *owner, uint64_t token,
                           uint64_t *cookie, uint32_t tier)
{
    if (tier > (uint32_t)FX_Z63_NRAW_HIGH)
        return FX_ARGUMENT;
    return nraw_call(Z63_NRAW_SET, tier, owner, token, cookie);
}

FxResult z63_svc_nraw_restore(FxPlatformOwner *owner, uint64_t token,
                              uint64_t *cookie)
{
    return nraw_call(Z63_NRAW_CLEAR, 0u, owner, token, cookie);
}

uint64_t z63_svc_nraw_budget(Z63NrawBudgetRequest *request, uint64_t a1,
                             uint64_t a2, uint64_t a3, uint64_t a4,
                             uint64_t a5, uint64_t a6, uint64_t a7)
{
    if (!request)
        return 0u;
    const uint64_t address = (uint64_t)(uintptr_t)request;
    if ((address & UINT64_C(7)) != 0u)
        return 0u;
#if defined(__aarch64__)
    if (address < UINT64_C(0xa00000000) ||
        address > UINT64_C(0xa40000000) - (uint64_t)Z63_NRAW_BUDGET_BYTES)
        return 0u;
#endif
    return fx_z63_nraw_budget(address, a1, a2, a3, a4, a5, a6, a7);
}
