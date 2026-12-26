#ifndef FX_PORT_CARD_DMA_H
#define FX_PORT_CARD_DMA_H

#include <stddef.h>
#include <stdint.h>
#include "fenestra_memory.h"

typedef uint32_t (*FxPortRawCardReadFn)(int32_t, void *, uint32_t, uint32_t *);

static inline void fx_port_dma_sync_buf(void *buf, uint32_t len) {
#if defined(__aarch64__) && (!defined(__STDC_HOSTED__) || !__STDC_HOSTED__ || defined(FX_FREESTANDING))
    if (!buf || !len) return;
    uintptr_t a = (uintptr_t)buf;
    uintptr_t end = a + len;
    __asm__ volatile("dsb sy" ::: "memory");
    for (uintptr_t p = a & ~(uintptr_t)63u; p < end; p += 64u)
        __asm__ volatile("dc civac, %0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
#else
    (void)buf;
    (void)len;
#endif
}

static inline uint32_t fx_port_card_read_bounced(FxPortRawCardReadFn raw_read, int32_t fd,
                                                 void *dst, uint32_t bytes, uint32_t *done) {
    if (!raw_read || !dst || !done) return UINT32_C(0x80000001);
    *done = 0u;
    if (!bytes) return 0u;
    uint8_t bounce[2048] __attribute__((aligned(512)));
    uint32_t total = 0u;
    while (total < bytes) {
        uint32_t rem = bytes - total;
        uint32_t chunk = rem > (uint32_t)sizeof(bounce) ? (uint32_t)sizeof(bounce) : rem;
        uint32_t got = 0u;
        fx_port_dma_sync_buf(bounce, chunk);
        uint32_t rc = raw_read(fd, bounce, chunk, &got);
        fx_port_dma_sync_buf(bounce, got <= chunk ? got : chunk);
        if (rc) {
            *done = total;
            return rc;
        }
        if (got > chunk) {
            *done = bytes + 1u;
            return UINT32_C(0x80000001);
        }
        if (got) memcpy((uint8_t *)dst + total, bounce, got);
        total += got;
        if (got < chunk) break;
    }
    *done = total;
    return 0u;
}

#endif
