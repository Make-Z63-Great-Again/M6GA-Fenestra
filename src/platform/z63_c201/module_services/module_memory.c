/* module.memory on the Z6III, C2.01: pieces of the General pool, 11 MiB at 0xa1742b000, from which the camera and
 * Fenestra take their memory too.
 *
 * Two functions of the firmware look at a pool under its own lock and change nothing: 0x40d32d9c returns the free
 * bytes, 0x40d32df0 the largest free piece. They read the table at 0xa0336ebe8 (0x20 bytes per pool: handle, size,
 * begin); it is checked first, so that a pool that is not what it should be only means that nothing is lent. */
#include "services.h"
#include "firmware.h"
#include "services/module_memory.h"
#include "card_boot_native.h"
#include "../module_worker.h"

#define POOLS UINT64_C(0xa0336ebe8)
#define GENERAL_BEGIN UINT64_C(0xa1742b000)
enum { GENERAL = 0u, GENERAL_BYTES = 11u << 20 };

void module_memory_pool(uint32_t *free_bytes, uint32_t *largest)
{
    *free_bytes = *largest = 0u;
    const volatile uint64_t *pool = (const volatile uint64_t *)(const volatile void *)fw_view(POOLS, 0x20u);
    if (!pool || !pool[0] || (uint32_t)pool[1] != GENERAL_BYTES || pool[2] != GENERAL_BEGIN) return;
    const uint32_t all = ((uint32_t (*)(uint32_t))(uintptr_t)UINT64_C(0x40d32d9c))(GENERAL);
    const uint32_t most = ((uint32_t (*)(uint32_t))(uintptr_t)UINT64_C(0x40d32df0))(GENERAL);
    if (all > GENERAL_BYTES || most > all) return;
    *free_bytes = all; *largest = most;
}
void *module_memory_take(uint32_t bytes) { return fx_card_boot_allocate(0, bytes); }
void module_memory_give(void *memory) { fx_card_boot_release(0, memory); }
FxResult module_memory_show(FxPlatformOwner *owner, uintptr_t at, uint32_t bytes) { return fx_z63_worker_lend(owner, at, bytes, 1); }
FxResult module_memory_hide(FxPlatformOwner *owner, uintptr_t at, uint32_t bytes) { return fx_z63_worker_lend(owner, at, bytes, 0); }

static FxResult shared(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_RESOURCE_ATTACH) return owner ? FX_OK : FX_ARGUMENT;
    if (op == FX_RESOURCE_CALL) return module_memory_call(owner, token, (uint32_t)q->arg[2], q, a);
    return module_memory_end(token);
}
const FxZ63ModuleService fx_z63_module_memory_service = {.shared = shared};
