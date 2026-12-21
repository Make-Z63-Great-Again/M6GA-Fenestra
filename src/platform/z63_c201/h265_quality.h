#ifndef FENESTRA_Z63_H265_QUALITY_H
#define FENESTRA_Z63_H265_QUALITY_H

#include "fenestra_platform.h"
#include <stdint.h>

/* C2.01 stock H.265 quality rows. The stock selector copies one 36-byte row
 * from Z63_H265_TABLE + 36 * index before the encoder reads it. Only rows
 * 13..60 carry the valid flag; the two 8K entries inside each 24-row block
 * are not part of the five-tier feature. */
#define Z63_H265_TABLE_ADDRESS UINT64_C(0x42ac02fc)
#define Z63_H265_ROW_BYTES 36u
#define Z63_H265_ROW_COUNT 61u
#define Z63_H265_FIRST_ROW 13u
#define Z63_H265_LAST_ROW 60u

/* Stock words this candidate replaces. The selector is a tail branch, so its
 * gate must preserve the caller's link register. The rate leaf returns to the
 * instruction after the original BL. */
#define Z63_H265_SELECTOR_SITE UINT64_C(0x402fbfcc)
#define Z63_H265_SELECTOR_WORD UINT32_C(0x144cfd7d)
#define Z63_H265_SELECTOR_TARGET UINT64_C(0x4163b5c0)
#define Z63_H265_RATE_SITE UINT64_C(0x402ff284)
#define Z63_H265_RATE_WORD UINT32_C(0x940001f1)
#define Z63_H265_RATE_TARGET UINT64_C(0x402ffa48)

/* Stock selector key word. The original menu sets it to 1 when an H.265
 * quality row is active; the threshold rule only runs for that row. */
#define Z63_H265_SELECTOR_KEY UINT64_C(0xa02fcd270)

#define Z63_H265_BINDING "camera.video.quality"
#define Z63_H265_BINDING_VERSION 1u

enum { Z63_H265_STATUS, Z63_H265_SET, Z63_H265_CLEAR };
enum {
    Z63_H265_TIER_100 = 0u,
    Z63_H265_TIER_60 = 1u,
    Z63_H265_TIER_45 = 2u,
    Z63_H265_TIER_30 = 3u,
    Z63_H265_TIER_20 = 4u,
    Z63_H265_TIER_COUNT = 5u,
};

#define Z63_H265_ACTIVE_BIT UINT32_C(0x80000000)

typedef struct {
    _Atomic uint32_t lock, revision, state;
    _Atomic uint32_t owner, generation, bound;
    _Atomic uint64_t lease;
    _Atomic uint32_t last_index, last_source_bps, last_target_bps, last_result, applied;
} FxZ63H265Quality;

typedef struct {
    uint32_t revision, readable, writable, tier, active;
    uint32_t last_index, last_source_bps, last_target_bps, last_result, applied;
} Z63H265Status;

typedef struct { uint32_t expected_revision, tier, reserved; } Z63H265Set;

_Static_assert(sizeof(Z63H265Status) == 40u, "Z63 H.265 status ABI");
_Static_assert(sizeof(Z63H265Set) == 12u, "Z63 H.265 set ABI");

/* active and tier are one atomic word so the selector can never combine an
 * old active flag with a new tier or the reverse. */
static inline uint32_t fx_z63_h265_state_pack(uint32_t tier, uint32_t active) {
    return (active ? Z63_H265_ACTIVE_BIT : 0u) | (tier & 7u);
}

static inline uint32_t fx_z63_h265_state_tier(uint32_t state) {
    return state & 7u;
}

static inline uint32_t fx_z63_h265_state_active(uint32_t state) {
    return (state & Z63_H265_ACTIVE_BIT) != 0u;
}

/* Pure row logic. Returns 1 when the row is one of the five-tier H.265 rows.
 * At tier 0 the row is left byte-identical; other tiers scale the target
 * bitrate word by 60/45/30/20 percent with integer truncation. */
int fx_z63_h265_quality_row(uint32_t index, uint32_t tier, uint32_t *row, uint32_t bytes);
uint32_t fx_z63_h265_target_bps(uint32_t bps, uint32_t tier);

/* Native menu size/rate codes to the stock row index. Size 7 (5.4K), 2 (UHD)
 * and 1 (FHD); type 2 is 8-bit and type 3 is 10-bit. Returns 0 when the pair
 * is outside the H.265 table. */
uint32_t fx_z63_h265_menu_index(uint32_t type, uint32_t size, uint32_t rate);

/* The stock leaf chooses divisor 800 when (rate >> 7) > 0x752 and 400
 * otherwise. The Z8 form used for 200/240p needs 800 inside that range; this
 * predicate names the two boundaries and the stock selector-key condition. */
int fx_z63_h265_rate_rule(uint32_t rate, uint32_t selector_key, uint32_t active);

int fx_z63_h265_label(uint32_t tier, char *out, uint32_t capacity);
int fx_z63_h265_source_ok(uint64_t input, uint64_t index);

/* Route helper: validate and scale a copied row, recording the receipt. */
int fx_z63_h265_apply(FxZ63H265Quality *quality, uint32_t index, uint32_t tier,
                      uint32_t *row, uint32_t bytes);

/* Gate bodies resolved by the Port linker. */
void *fx_z63_h265_stock_copy(void *, const void *, uint64_t);
uint64_t fx_z63_h265_stock_rate(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_h265_select(void *, const void *, uint64_t, uint64_t);
int fx_z63_h265_rate_rule_active(uint32_t);

FxResult fx_z63_h265_quality_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                                      const FxServiceRequest *, FxServiceReply *);

#endif
