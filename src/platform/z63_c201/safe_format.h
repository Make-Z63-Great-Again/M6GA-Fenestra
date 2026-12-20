#ifndef FENESTRA_Z63_C201_SAFE_FORMAT_H
#define FENESTRA_Z63_C201_SAFE_FORMAT_H

#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

/* Slot context rows, one per slot: [0xA0305DD28 + slot*0x90 + 8] is the storage
 * object passed in x0 at the format dispatch. Defined by the route source on
 * the camera and by the host fixture in tests. */
extern const uintptr_t fx_z63_safe_format_slot_rows[2];

typedef struct FxZ63SafeFormat {
    _Atomic uint32_t hits;       /* gate entered with the feature enabled */
    _Atomic uint32_t passes;     /* format handed to stock (slot 1, off, no A:\FENESTRA) */
    _Atomic uint32_t intercepts; /* stock format skipped, media dirs cleared */
    _Atomic uint32_t errors;     /* fail-closed refusal, stock format skipped */
    _Atomic uint32_t last_status;
} FxZ63SafeFormat;

/* Returns 1 when `context` is the slot-0 storage object, 0 otherwise. */
int fx_z63_safe_format_is_slot0(uint64_t context);
/* Route gate for the A:/SD format dispatch (site 0x40328388, BL 0x402e428c).
 * Returns the stock result when the format passes through, or the Safe
 * Format status when intercepted. Never calls stock format after an
 * intercept, including on error. */
uint64_t fx_z63_safe_format_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
#endif
