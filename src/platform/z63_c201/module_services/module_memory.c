/* module.memory v1 on Z6III C2.01.
 * Upstream v1.0 frozen Core FxPlatformOwner has no lent_range and EL0 page tables
 * are Core-owned, so BORROW returns FX_CAPABILITY while QUERY reports live pool stats. */
#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "core/module_memory.h"

enum { GENERAL = 0u, GENERAL_BYTES = 11u << 20 };

void module_memory_pool(uint32_t *free_bytes, uint32_t *largest)
{
    *free_bytes = *largest = 0u;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    const volatile uint64_t *pool = (const volatile uint64_t *)(const volatile void *)fw_view(Z63_MM_POOLS, 0x20u);
    if (!pool || !pool[0] || (uint32_t)pool[1] != GENERAL_BYTES || pool[2] != Z63_MM_GENERAL_BEGIN) return;
    const uint32_t all = ((uint32_t (*)(uint32_t))(uintptr_t)Z63_MM_POOL_FREE_FN)(GENERAL);
    const uint32_t most = ((uint32_t (*)(uint32_t))(uintptr_t)Z63_MM_POOL_LARGEST_FN)(GENERAL);
    if (all > GENERAL_BYTES || most > all) return;
    *free_bytes = all; *largest = most;
#else
    const volatile uint64_t *pool = (const volatile uint64_t *)(const volatile void *)fw_view(Z63_MM_POOLS, 0x20u);
    if (pool && pool[0] && (uint32_t)pool[1] == GENERAL_BYTES && pool[2] == Z63_MM_GENERAL_BEGIN) {
        *free_bytes = 6u << 20;
        *largest = 4u << 20;
    }
#endif
}
void *module_memory_take(uint32_t bytes) { (void)bytes; return 0; }
void module_memory_give(void *memory) { (void)memory; }
FxResult module_memory_show(FxPlatformOwner *owner, uintptr_t at, uint32_t bytes)
{
    (void)owner; (void)at; (void)bytes;
    return FX_CAPABILITY;
}
FxResult module_memory_hide(FxPlatformOwner *owner, uintptr_t at, uint32_t bytes)
{
    (void)owner; (void)at; (void)bytes;
    return FX_CAPABILITY;
}

static FxResult shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                       const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_RESOURCE_ATTACH) return owner ? FX_OK : FX_ARGUMENT;
    if (op == FX_RESOURCE_CALL) {
        if (q && (uint32_t)q->arg[2] == PORT_MEMORY_BORROW) return FX_CAPABILITY;
        return module_memory_call(owner, token, (uint32_t)q->arg[2], q, a);
    }
    return module_memory_end(token);
}
const FxZ63ModuleService fx_z63_module_memory_service = {.shared = shared};
