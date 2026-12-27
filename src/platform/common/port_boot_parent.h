#ifndef FENESTRA_PORT_BOOT_PARENT_H
#define FENESTRA_PORT_BOOT_PARENT_H

#include <stdint.h>

/* Only these synchronous loader reads may share the lookup of their parent. */
enum { FX_PARENT_GATE = 1, FX_PARENT_CFG0, FX_PARENT_CFG1, FX_PARENT_PACKAGE, FX_PARENT_NVM, FX_PARENT_REPLAY };
typedef struct {
    uint64_t cluster, cursor[9], stamp;
    uint32_t volume, serial, request, previous, hits, lookups;
    uint32_t replay_limit, replay_opens;
} FxBootParent;

static inline int fx_boot_loader_stack(uintptr_t base, uintptr_t addr) {
    return base && addr >= base && addr - base < 65536u;
}

static inline FxBootParent *fx_boot_parent_begin(FxBootParent *p, uintptr_t stack, uint32_t request) {
    if (!p || !fx_boot_loader_stack(stack, (uintptr_t)&p) || p->request) return 0;
    if (request == FX_PARENT_REPLAY) {
        if (p->replay_opens >= p->replay_limit) return 0;
        request = FX_PARENT_NVM + ++p->replay_opens;
    }
    if (request != p->previous + 1u) p->cluster = 0u;
    p->request = request;
    return p;
}

static inline void fx_boot_parent_end(FxBootParent *p) {
    if (!p) return;
    if (p->request == FX_PARENT_NVM || p->request != p->previous ||
        p->request == FX_PARENT_NVM + p->replay_limit) p->cluster = 0u;
    p->request = 0u;
}
#endif
