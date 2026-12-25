/* Shared basics for the rewritten features. Written from the behaviour specs only.
 * Target build: freestanding, -mgeneral-regs-only. Host build: define RW_HOST. */
#ifndef RW_BASE_H
#define RW_BASE_H
#include <stddef.h>
#include <stdint.h>
#include <stdatomic.h>

/* The Port already has FxResult (public SDK, fenestra.h). Only define it when
 * that header is not in the build. Include fenestra.h BEFORE this file. */
#ifndef FENESTRA_H
typedef enum {
    FX_OK, FX_ARGUMENT, FX_STATE, FX_CAPABILITY, FX_BUDGET, FX_BUSY,
    FX_STALE, FX_TIMEOUT, FX_IO, FX_BOUNDS, FX_INTEGRITY, FX_CLOSE, FX_EMPTY,
    FX_INTERRUPTED
} FxResult;
#endif

/* Every access to a fixed firmware address goes through rw_at(), so host tests
 * can back it with ordinary memory and see every touch. */
#if defined(__aarch64__) && defined(FX_FREESTANDING)
static inline void *rw_at(uint64_t address, uint32_t bytes) { (void)bytes; return (void *)(uintptr_t)address; }
#elif defined(RW_HOST)
void *rw_at(uint64_t address, uint32_t bytes);   /* supplied by the test */
#else
extern const volatile uint8_t *fx_test_view(uint64_t at, uint64_t bytes);
static inline void *rw_at(uint64_t address, uint32_t bytes) {
    return (void *)(uintptr_t)fx_test_view(address, bytes);
}
#endif
static inline uint32_t rw_read32(uint64_t a) { return *(volatile uint32_t *)rw_at(a, 4u); }
static inline uint64_t rw_read64(uint64_t a) { return *(volatile uint64_t *)rw_at(a, 8u); }
static inline uint16_t rw_read16(uint64_t a) { return *(volatile uint16_t *)rw_at(a, 2u); }
static inline uint8_t  rw_read8 (uint64_t a) { return *(volatile uint8_t  *)rw_at(a, 1u); }
static inline void rw_write32(uint64_t a, uint32_t v) { *(volatile uint32_t *)rw_at(a, 4u) = v; }
static inline void rw_write8 (uint64_t a, uint8_t  v) { *(volatile uint8_t  *)rw_at(a, 1u) = v; }

static inline uint32_t rw_sat_inc(uint32_t v) { return v == UINT32_MAX ? v : v + 1u; }

/* General registers as seen at a patched instruction (filled by rw_veneer.inc). */
typedef struct {
    uint64_t x[31];      /* x0..x30 at the site */
    uint64_t sp;         /* sp at the site, read only */
    uint64_t nzcv;       /* flags at the site */
    uint64_t reserved;
} RwRegs;
_Static_assert(sizeof(RwRegs) == 272u, "RwRegs matches rw_veneer.inc");
#endif
