/* "z63.raw.precapture" version 1 ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/raw_precapture/include/fenestra_z63_sdk.h and
 * origin/thin-all-20261223 wire contract. */
#ifndef PORT_RAW_PRECAPTURE_H
#define PORT_RAW_PRECAPTURE_H

#include <stdint.h>
#include "fenestra_platform.h"

#define FX_Z63_RAW_PRECAPTURE_BINDING       "z63.raw.precapture"
#define FX_Z63_RAW_PRECAPTURE_VERSION       1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW_JPEG 0u
#define FX_Z63_RAW_PRECAPTURE_FRAME_RAW      1u
#define FX_Z63_RAW_PRECAPTURE_FRAME_JPEG     3u

#define FX_Z63_PC_KEY_RELEASE      UINT32_C(0x2026)
#define FX_Z63_PC_KEY_HDR          UINT32_C(0x2100)
#define FX_Z63_PC_KEY_RAW_LOSSLESS UINT32_C(0x208c)
#define FX_Z63_PC_KEY_QUALITY      UINT32_C(0x06000502)
#define FX_Z63_PC_KEY_COMPRESSION  UINT32_C(0x06000507)
#define FX_Z63_PC_KEY_JPEG_TIER    UINT32_C(0x06000503)
#define FX_Z63_PC_KEY_STAR         UINT32_C(0x06000504)
#define FX_Z63_PC_KEY_EFF_QUALITY  UINT32_C(0x2403)

enum {
    FX_Z63_RAW_PRECAPTURE_STATUS    = 0u,
    FX_Z63_RAW_PRECAPTURE_SNAPSHOT  = 1u,
    FX_Z63_RAW_PRECAPTURE_CONFIGURE = 2u,
};

typedef struct {
    uint32_t control_on, hdr_mode, raw_lossless, release;
    uint32_t quality, compression, jpeg_tier, star;
} FxZ63RawPrecaptureInputs;

typedef struct {
    uint32_t valid, control_on, hdr_mode, raw_lossless, release;
    uint32_t quality, compression, jpeg_tier, star;
    uint32_t hsfc_result, combo_enabled, display_valid, display_quality;
    uint32_t selected, selected_mode, status_hsfc, status_frame_mode, reserved;
} FxZ63RawPrecapturePlan;

typedef struct {
    uint32_t allowed, release, quality, compression, frame_mode, hsfc;
    uint32_t ring_used, ring_rejected, admitted, kept, published, refused, last_refused;
} FxZ63RawPrecaptureStatus;

_Static_assert(sizeof(FxZ63RawPrecaptureInputs) == 32u, "Z63 RAW pre-capture inputs ABI");
_Static_assert(sizeof(FxZ63RawPrecapturePlan) == 72u, "Z63 RAW pre-capture plan ABI");
_Static_assert(sizeof(FxZ63RawPrecaptureStatus) == 52u, "Z63 RAW pre-capture status ABI");

/* Frozen 8-slot pin ledger layout (owned inside raw_precapture.c .bss). */
enum { FX_Z63_PC_RING_SLOTS = 8u };

typedef struct {
    uintptr_t strip;
    uint64_t tag;
} FxZ63PcPin;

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

static inline void fx_z63_pc_ring_init(FxZ63PcRing *ring)
{
    if (!ring) return;
    ring->used = ring->rejected = 0u;
    ring->admitted = ring->kept = ring->published = ring->refused = 0u;
    ring->last_refused = 0u;
    for (uint32_t i = 0u; i < FX_Z63_PC_RING_SLOTS; ++i)
        ring->pins[i] = (FxZ63PcPin){0u, 0u};
}

FxZ63PcRing *fx_z63_pc_ring(void);
FxZ63PcRingResult fx_z63_pc_ring_pin(FxZ63PcRing *ring, uintptr_t strip, uint64_t tag);
uintptr_t fx_z63_pc_ring_unpin(FxZ63PcRing *ring, uintptr_t strip);
int fx_z63_pc_ring_holds(const FxZ63PcRing *ring, uintptr_t strip);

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

FxResult fx_z63_raw_pc_clear(void);
void fx_z63_pc_note_clear(uint32_t why);
void fx_z63_pc_diag(uint32_t *plan_valid, uint32_t *frame_mode, uint32_t *mark_calls);
void fx_z63_pc_diag_ex(uint32_t out[9]);
void fx_z63_pc_strip_diag(uint32_t out[4]);
uint32_t fx_z63_raw_pc_routes_check(int32_t *detail);

#endif
