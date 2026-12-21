#ifndef FENESTRA_Z63_RAW_PRECAPTURE_H
#define FENESTRA_Z63_RAW_PRECAPTURE_H

#include <stddef.h>
#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

#define FX_Z63_RAW_PRECAPTURE_FEATURE_ID "raw_precapture"
#define FX_Z63_PC_KEY_RELEASE 0x2026u
#define FX_Z63_PC_KEY_QUALITY 0x06000502u
#define FX_Z63_PC_KEY_COMPRESSION 0x06000507u
#define FX_Z63_PC_KEY_JPEG_TIER 0x06000503u

/* Frozen pin ledger layout embedded in FxZ63PortState. */
enum { FX_Z63_PC_RING_SLOTS = 8u };
typedef struct { uintptr_t strip; uint64_t tag; } FxZ63PcPin;
typedef struct {
    FxZ63PcPin pins[FX_Z63_PC_RING_SLOTS];
    uint32_t used, rejected, admitted, kept, published, refused, last_refused;
} FxZ63PcRing;
typedef enum {
    FX_Z63_PC_RING_OK = 0,
    FX_Z63_PC_RING_DUPLICATE,
    FX_Z63_PC_RING_FULL,
    FX_Z63_PC_RING_INVALID,
} FxZ63PcRingResult;
static inline void fx_z63_pc_ring_init(FxZ63PcRing *ring) {
    uint32_t i;
    if (!ring) return;
    ring->used = ring->rejected = 0u;
    ring->admitted = ring->kept = ring->published = ring->refused = 0u;
    ring->last_refused = 0u;
    for (i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        ring->pins[i] = (FxZ63PcPin){0u, 0u};
}
FxZ63PcRingResult fx_z63_pc_ring_pin(FxZ63PcRing *ring,
                                     uintptr_t strip, uint64_t tag);
uintptr_t fx_z63_pc_ring_unpin(FxZ63PcRing *ring, uintptr_t strip);
int fx_z63_pc_ring_holds(const FxZ63PcRing *ring, uintptr_t strip);

uint32_t fx_z63_raw_setting_get(uint32_t key);

int fx_z63_pc_combo_enabled(uint32_t release, const volatile uint32_t *shadow);
uint32_t fx_z63_pc_hsfc(void);
uint32_t fx_z63_pc_quality_read(uint32_t key);
int32_t fx_z63_pc_quality_batch(const uint32_t *keys, int32_t *values, uint32_t count);
uint64_t fx_z63_pc_mark(uint64_t req, uint64_t ids, uint64_t q,
                        uint64_t a3, uint64_t a4, uint64_t a5,
                        uint64_t a6, uint64_t a7);
uint64_t fx_z63_pc_keep(uint64_t strip, uint64_t frame, uint64_t slot);
uint64_t fx_z63_pc_restore(uint64_t slot, uint64_t frame);
uint64_t fx_z63_pc_fill(uint64_t kind, uint64_t frame, uint64_t y,
                        uint64_t a3, uint64_t a4, uint64_t entry,
                        uint64_t a6, uint64_t a7);

FxZ63PcRing *fx_z63_pc_ring(void);
FxResult z63_svc_raw_precapture_snapshot(
    struct FxZ63PortState *port, FxZ63RawPrecaptureInputs *inputs);
FxResult z63_svc_raw_precapture_configure(
    struct FxZ63PortState *port, const FxZ63RawPrecapturePlan *plan);
FxResult z63_svc_raw_precapture_clear(struct FxZ63PortState *port);
FxResult z63_svc_raw_precapture_status(struct FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status);

#endif
