#ifndef FENESTRA_Z63_PRO_RES_H
#define FENESTRA_Z63_PRO_RES_H

#include "fenestra_platform.h"
#include "fenestra_prores_service.h"
#include <stdatomic.h>
#include <stdint.h>
#include "fenestra_weak.h"

#define FX_Z63_PRO_RES_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define FX_Z63_PRO_RES_TONE_KEY UINT32_C(0x06000f3d)
#define FX_Z63_PRO_RES_TYPE UINT32_C(4)
#define FX_Z63_PRO_RES_HQ FX_Z63_PRO_RES_GRADE_HQ

#ifndef FX_Z63_PRO_RES_WRITER
#define FX_Z63_PRO_RES_WRITER 0
#endif

/* Appended at the tail of FxZ63PortState. words[] stores the WLM policy in a
 * seqlock; Port keeps no grade/template/FourCC/rate table of its own. */
typedef struct {
    _Atomic uint32_t sequence, valid, revision;
    _Atomic uint32_t bound, owner, generation, last_result;
    _Atomic uint64_t lease;
    _Atomic uint32_t words[sizeof(FxZ63ProResPolicySet) / sizeof(uint32_t)];
} FxZ63ProResHook;

struct FxZ63PortState;
FX_WEAK_DECL(void, fx_z63_prores_hook_reset, (struct FxZ63PortState *));
int fx_z63_prores_hook_load(const struct FxZ63PortState *, FxZ63ProResPolicySet *);
FxResult fx_z63_prores_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                const FxServiceRequest *, FxServiceReply *);
uint32_t fx_z63_prores_movie_state(void);
int fx_z63_prores_bridge_read(struct FxZ63PortState *, uint32_t *value,
                              uint32_t *readable, uint32_t *writable,
                              uint32_t movie);
uint64_t fx_z63_prores_row_bps(const volatile uint64_t *row, uint64_t stock_bps);
uint32_t fx_z63_prores_stock_rate_word(uint32_t row, uint32_t word);
void fx_z63_prores_master_off(struct FxZ63PortState *);
/* Synchronous stock-menu pick on behalf of the lease holder (see .c). */
FxResult fx_z63_prores_menu_apply(struct FxZ63PortState *, uint32_t grade);
/* DIAG counters: stock page picks that applied [0] and were refused [1]. */
void fx_z63_prores_menu_stats(uint32_t out[2]);
void fx_z63_prores_stop_drained(struct FxZ63PortState *, uint32_t movie);
void fx_z63_prores_service_locked(struct FxZ63PortState *);
void fx_z63_prores_service(struct FxZ63PortState *);

#endif
