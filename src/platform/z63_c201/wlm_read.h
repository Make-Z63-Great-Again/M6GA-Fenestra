#ifndef FX_C201_WLM_READ_H
#define FX_C201_WLM_READ_H
#include "../../card_boot_native.h"
#include "fenestra_memory.h"
#ifdef FX_Z63_EMBEDDED
/* C2.01 FIO seek. Require the returned positions, including rewind. */
static inline int wlm_length(int32_t fd, uint32_t *bytes) {
    typedef int32_t (*Seek)(int32_t,int32_t,uint32_t,uint32_t *);
    Seek seek=(Seek)(uintptr_t)0x402e384cu;
    uint32_t end=UINT32_MAX,start=UINT32_MAX;
    seek(fd,0,2u,&end);
    seek(fd,0,0u,&start);
    if(end==UINT32_MAX || start!=0u)return 0;
    *bytes=end;
    return 1;
}
static inline void wlm_sync(void *p,uint32_t n) {
    __asm__ volatile("dsb sy" ::: "memory");
    for(uint32_t i=0;i<n;i+=64u)
        __asm__ volatile("dc civac,%0" :: "r"((uintptr_t)p+i) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
}
/* Per-call bounce buffer. Do not share cache lines with caller data or
 * invalidate a worker's output buffer. The caller retains the EOF check. */
static inline uint32_t wlm_read(int32_t fd,void *out,uint32_t bytes,uint32_t *actual) {
    _Alignas(512) uint8_t buf[2048];
    uint32_t n=bytes>sizeof(buf)?(uint32_t)sizeof(buf):bytes,got=0;
    *actual=0;
    wlm_sync(buf,n);
    uint32_t r=fx_card_boot_read_native(0,fd,buf,n,&got);
    wlm_sync(buf,n);
    if(r || got>n)return r?r:1u;
    memcpy(out,buf,got);
    *actual=got;
    return 0;
}
#endif
#endif
