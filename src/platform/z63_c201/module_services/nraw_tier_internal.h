/* Internal cross-TU interface for camera.video.codec_nraw v2 module service. */
#ifndef FX_Z63_NRAW_TIER_INTERNAL_H
#define FX_Z63_NRAW_TIER_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "nraw_tier_addrs.h"
#include "port_nraw_tier.h"
#include "fenestra_memory.h"
#include "fenestra_services.h"
#include <stdatomic.h>

#define NRAW_POLICY_WORDS ((uint32_t)(sizeof(FxZ63NrawPolicySet) / sizeof(uint32_t)))

typedef union {
    uint64_t align;
    uint8_t bytes[Z63_NRAW_REQUEST_SPAN];
} NrawRequestCopy;

typedef struct {
    _Atomic uint32_t phase, token, owner, generation, bound;
    _Atomic uint64_t choice;
    _Atomic uint64_t lease;
    _Atomic uint32_t last_type, last_dims, last_index, last_bytes;
    _Atomic uint32_t last_result, capped, source_index;
    _Atomic uint32_t lock;
    _Atomic uint32_t attach_ok, attach_busy, gate_copies;
} NrawState;

__attribute__((visibility("hidden"))) NrawState *fxi_nraw_state(void);
__attribute__((visibility("hidden"))) int fxi_nraw_hook_load(FxZ63NrawPolicySet *policy);
__attribute__((visibility("hidden"))) uint32_t fxi_nraw_bytes(
    const FxZ63NrawPolicySet *policy, uint32_t index, uint32_t dims);

#endif
