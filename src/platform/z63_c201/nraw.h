#ifndef FENESTRA_Z63_NRAW_H
#define FENESTRA_Z63_NRAW_H

#include "fenestra_platform.h"
#include "fenestra_nraw_service.h"
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define Z63_NRAW_BINDING FX_Z63_NRAW_BINDING
#define Z63_NRAW_BINDING_VERSION FX_Z63_NRAW_VERSION

enum { Z63_NRAW_STATUS = FX_Z63_NRAW_STATUS, Z63_NRAW_SET = FX_Z63_NRAW_SET,
       Z63_NRAW_CLEAR = FX_Z63_NRAW_CLEAR };
enum { FX_Z63_NRAW_BASIC = FX_Z63_NRAW_TIER_BASIC,
       FX_Z63_NRAW_FINE = FX_Z63_NRAW_TIER_FINE,
       FX_Z63_NRAW_NORMAL = FX_Z63_NRAW_TIER_NORMAL,
       FX_Z63_NRAW_HIGH = FX_Z63_NRAW_TIER_HIGH };
enum { FX_Z63_NRAW_IDLE, FX_Z63_NRAW_ACTIVE };

/* The gate never writes the caller's shared request. When the plan lowers the
 * factor it hands stock a per-call copy (0xC0 bytes cover every field stock
 * reads) and copies back the single 32-bit field stock writes at +0x88. */
typedef struct {
    _Atomic uint32_t phase, token, owner, generation, bound;
    _Atomic uint32_t tier;
    _Atomic uint64_t lease;
    _Atomic uint32_t last_type, last_dims, last_index, last_bytes, last_result, capped;
    _Atomic uint32_t source_index;
    _Atomic uint32_t lock;
    _Atomic uint32_t attach_ok, attach_busy;
    _Atomic uint32_t gate_copies;
} FxZ63Nraw;

/* Appended at the tail of FxZ63PortState. Sequence is an even/odd seqlock;
 * zero means no WLM policy is published. The hook never takes the service
 * lock, so a policy can be applied before or after it independently. */
typedef struct {
    _Atomic uint32_t sequence, valid, revision;
    _Atomic uint32_t words[sizeof(FxZ63NrawPolicySet) / sizeof(uint32_t)];
} FxZ63NrawHook;

struct FxZ63PortState;
void fx_z63_nraw_init(FxZ63Nraw *);
void fx_z63_nraw_hook_reset(struct FxZ63PortState *) __attribute__((weak));
FxResult fx_z63_nraw_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                              const FxServiceRequest *, FxServiceReply *);
uint64_t fx_z63_nraw_budget(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t fx_z63_r3d_nraw_row_bps(uint32_t row_index, uint64_t stock_bps);
uint32_t fx_z63_nraw_stock_row_word(uint32_t row, uint32_t word);

#endif
