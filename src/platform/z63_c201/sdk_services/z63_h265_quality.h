#ifndef FENESTRA_Z63_SDK_H265_QUALITY_H
#define FENESTRA_Z63_SDK_H265_QUALITY_H

#include <stdatomic.h>
#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

/* Fixed C2.01 hook facts. Row eligibility, shares, labels and menu mapping
 * belong to the h265_quality WLM and arrive through the v2 SET request. */
#define Z63_H265_TABLE_ADDRESS UINT64_C(0x42ac02fc)
#define Z63_H265_ROW_BYTES 36u
#define Z63_H265_ROW_COUNT 61u
#define Z63_H265_ACTIVE_BIT UINT32_C(0x80000000)
#define Z63_H265_BINDING FX_Z63_H265_QUALITY_BINDING
#define Z63_H265_LEGACY_BINDING FX_Z63_H265_LEGACY_BINDING
#define Z63_H265_BINDING_VERSION FX_Z63_H265_QUALITY_VERSION

enum { Z63_H265_STATUS = FX_Z63_H265_STATUS, Z63_H265_SET = FX_Z63_H265_SET,
       Z63_H265_CLEAR = FX_Z63_H265_CLEAR };
enum { Z63_H265_TIER_100 = FX_Z63_H265_TIER_100,
       Z63_H265_TIER_60 = FX_Z63_H265_TIER_60,
       Z63_H265_TIER_45 = FX_Z63_H265_TIER_45,
       Z63_H265_TIER_30 = FX_Z63_H265_TIER_30,
       Z63_H265_TIER_20 = FX_Z63_H265_TIER_20,
       Z63_H265_TIER_COUNT = FX_Z63_H265_TIER_COUNT };
typedef FxZ63H265QualityStatus Z63H265Status;
typedef FxZ63H265QualitySet Z63H265Set;

/* Existing Port state layout is part of the hook ABI. Do not reorder or
 * grow this struct; new hook parameters live in FxZ63H265Hook below. */
typedef struct {
    _Atomic uint32_t lock, revision, state;
    _Atomic uint32_t owner, generation, bound;
    _Atomic uint64_t lease;
    _Atomic uint32_t last_index, last_source_bps, last_target_bps, last_result, applied;
} FxZ63H265Quality;

/* Appended at the tail of FxZ63PortState. The sequence is an even/odd
 * seqlock; zero means "no policy published, stock path". */
typedef struct {
    _Atomic uint32_t sequence, active;
    _Atomic uint32_t scale_numerator, scale_denominator;
    _Atomic uint32_t rate_min_inclusive, rate_max_exclusive, selector_key_expected;
    _Atomic uint64_t eligible_rows;
} FxZ63H265Hook;

static inline uint32_t fx_z63_h265_state_pack(uint32_t tier, uint32_t active) {
    return (active ? Z63_H265_ACTIVE_BIT : 0u) | (tier & 7u);
}
static inline uint32_t fx_z63_h265_state_tier(uint32_t state) {
    return state & 7u;
}
static inline uint32_t fx_z63_h265_state_active(uint32_t state) {
    return (state & Z63_H265_ACTIVE_BIT) != 0u;
}

struct FxZ63PortState;
void fx_z63_h265_hook_reset(struct FxZ63PortState *port);
void *fx_z63_h265_select(void *, const void *, uint64_t, uint64_t);
int fx_z63_h265_rate_rule_active(uint32_t);
uint32_t fx_z63_h265_hook_selector_key(void);
void *fx_z63_h265_stock_copy(void *, const void *, uint64_t);
uint64_t fx_z63_h265_stock_rate(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);

FxResult fx_z63_h265_quality_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                      const FxServiceRequest *, FxServiceReply *);

#endif
