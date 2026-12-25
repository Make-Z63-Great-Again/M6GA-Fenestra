#ifndef FENESTRA_Z63_STABILIZER_GUIDE_INTERNAL_H
#define FENESTRA_Z63_STABILIZER_GUIDE_INTERNAL_H
#include "stabilizer_guide.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#include "card_boot_native.h"
static inline uint64_t sg_clock_ms(void) { return fx_card_boot_clock_ms(0); }
static inline FxResult sg_wait_ms(uint32_t ms) { return fx_card_boot_wait_ms(0, ms); }
#else
static inline uint64_t sg_clock_ms(void) { return 0u; }
static inline FxResult sg_wait_ms(uint32_t ms) { (void)ms; return FX_OK; }
#endif

typedef _Atomic uint32_t SgTry;
static inline int sg_try_lock(SgTry *l) { return !atomic_exchange_explicit(l, 1u, memory_order_acquire); }
static inline void sg_unlock(SgTry *l) { atomic_store_explicit(l, 0u, memory_order_release); }

enum { SG_NEW_BUFFER = 0u, SG_SAME_BUFFER = 1u };

extern _Atomic uint32_t sg_ov_changed;
extern uint32_t sg_ov_draws, sg_ov_refused;
extern uint64_t sg_ov_unit;

uint64_t sg_guard_enter(void);
void sg_guard_leave(uint64_t was);
void sg_ov_refresh(uint32_t what);
void sg_ov_clear(void);
void sg_ov_reset_stats(void);
FxResult sg_ov_set(const FxServiceRequest *q);

#endif
