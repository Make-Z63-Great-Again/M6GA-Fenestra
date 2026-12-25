/* How the services look at the firmware. Tests on a PC provide the fx_test_ functions instead. */
#ifndef FENESTRA_Z63_SERVICE_FIRMWARE_H
#define FENESTRA_Z63_SERVICE_FIRMWARE_H
#include <stdint.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
/* the address when the whole range is ordinary memory this task may read, else 0: asks the MMU page by page, so
 * a wrong address is noticed instead of stopping the camera */
static inline const volatile uint8_t *fw_view(uint64_t at, uint64_t bytes)
{
    if (!at || !bytes || at + bytes < at || at + bytes > UINT64_C(1) << 40) return 0;
    for (uint64_t p = at & ~UINT64_C(4095); p < at + bytes; p += 4096u) {
        uint64_t par, daif;
        __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1"
                         : "=&r"(par), "=&r"(daif) : "r"(p) : "memory");
        if ((par & 1u) || !(par >> 60)) return 0;                  /* a fault, or device memory */
    }
    return (const volatile uint8_t *)(uintptr_t)at;
}
/* is this register, or this memory for writing, mapped for the running task? Asks the MMU, touches nothing */
static inline int fw_register(uint64_t at)
{
    uint64_t par, daif;
    __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1"
                     : "=&r"(par), "=&r"(daif) : "r"(at) : "memory");
    return !(par & 1u);
}
static inline int fw_writable(uint64_t at, uint64_t bytes)
{
    for (uint64_t p = at & ~UINT64_C(4095); p < at + bytes; p += 4096u) {
        uint64_t par, daif;
        __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1w, %2; isb; mrs %0, par_el1; msr daif, %1"
                         : "=&r"(par), "=&r"(daif) : "r"(p) : "memory");
        if ((par & 1u) || !(par >> 60)) return 0;
    }
    return 1;
}
static inline uint64_t fw_ticks(void) { uint64_t c; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(c)); return c; }
static inline uint64_t fw_rate(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 24000000u; }
/* writes back and drops the cached lines: for memory that DMA or a DSP reads or writes */
static inline void fw_flush(uint64_t at, uint64_t bytes)
{
    for (uint64_t a = at & ~UINT64_C(63); a < at + bytes; a += 64u) __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}
/* the running task may use the floating point registers */
static inline int fw_float(void) { uint64_t c; __asm__ volatile("mrs %0, cpacr_el1" : "=r"(c)); return (c >> 20 & 3u) == 3u; }
#else
const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes);
uint64_t fx_test_ticks(void);
static inline const volatile uint8_t *fw_view(uint64_t at, uint64_t bytes) { return fx_test_view(at, bytes); }
static inline int fw_register(uint64_t at) { return fx_test_view(at, 4u) != 0; }
static inline int fw_writable(uint64_t at, uint64_t bytes) { return fx_test_view(at, bytes) != 0; }
static inline uint64_t fw_ticks(void) { return fx_test_ticks(); }
static inline uint64_t fw_rate(void) { return 24000000u; }
static inline void fw_flush(uint64_t at, uint64_t bytes) { (void)at; (void)bytes; }
static inline int fw_float(void) { return 1; }
#endif

/* for addresses of the firmware's own image and data, which are always there */
#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define FW_AT(type, at) (*(const volatile type *)(uintptr_t)(at))
#else
#define FW_AT(type, at) (*(const volatile type *)(const volatile void *)fx_test_view(at, sizeof(type)))
#endif

/* Is the Port's branch at this place? The three answers are the `reason` of every service. */
enum { FW_ROUTE_READY = 0u, FW_ROUTE_TAKEN = 1u, FW_ROUTE_FAILED = 2u };
static inline uint32_t fw_route(uint64_t site, uint32_t stock)
{
    const uint32_t word = FW_AT(uint32_t, site);
    if (word == stock) return FW_ROUTE_FAILED;
    return (word >> 26 & 0x1fu) == 5u ? FW_ROUTE_READY : FW_ROUTE_TAKEN;   /* b or bl */
}
#endif
