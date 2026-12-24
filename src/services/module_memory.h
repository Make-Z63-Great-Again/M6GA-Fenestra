/* module.memory: the part that knows no camera. */
#ifndef FENESTRA_SERVICES_MODULE_MEMORY_H
#define FENESTRA_SERVICES_MODULE_MEMORY_H
#include "fenestra_platform.h"
#include "port_module_memory.h"

/* What the camera's Port provides. All of it runs on the module's own task while the module waits. */
void module_memory_pool(uint32_t *free_bytes, uint32_t *largest);        /* 0, 0: not known, nothing is lent */
void *module_memory_take(uint32_t bytes);
void module_memory_give(void *memory);
/* shows whole pages to the module, or takes them away again */
FxResult module_memory_show(FxPlatformOwner *owner, uintptr_t address, uint32_t bytes);
FxResult module_memory_hide(FxPlatformOwner *owner, uintptr_t address, uint32_t bytes);

FxResult module_memory_call(FxPlatformOwner *owner, uint64_t user, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
FxResult module_memory_end(uint64_t user);
#endif
