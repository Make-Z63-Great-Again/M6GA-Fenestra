#ifndef FENESTRA_Z63_C201_SAFE_FORMAT_H
#define FENESTRA_Z63_C201_SAFE_FORMAT_H

#include <stdatomic.h>
#include <stdint.h>

struct FxZ63PortState;

/* CardService mount arguments: the addresses of its volume pointer table
 * (0xA0305DB30) and media driver pointer table (0xA0305DB60), one pointer a
 * slot. Defined by the route source on the camera and by the host fixture in
 * tests. */
extern const uintptr_t fx_z63_safe_format_volume[2];

typedef struct FxZ63SafeFormat {
    _Atomic uint32_t hits;       /* gate entered with the feature enabled */
    _Atomic uint32_t passes;     /* format handed to stock (unformatted, or no FENESTRA folder) */
    _Atomic uint32_t intercepts; /* stock format skipped, media dirs cleared */
    _Atomic uint32_t errors;     /* fail-closed refusal, stock format skipped */
    _Atomic uint32_t last_status;
} FxZ63SafeFormat;

/* Slot 0 = "A:" (CFexpress), slot 1 = "B:" (SD). Each card is judged alone: it
 * is protected when it holds a FENESTRA folder, whichever card the Port was
 * started from. */

/* Returns 1 when `context`, the drive name passed to the format, is that of
 * `slot`. */
int fx_z63_safe_format_is_drive(uint64_t context, uint32_t slot);
/* Route gates for the two format dispatches: CFexpress (site 0x403284f4, BL
 * 0x402e3d28) and SD (site 0x40328388, BL 0x402e428c).
 * Return the stock result when the format passes through, or the Safe Format
 * status when intercepted. Never call stock format after an intercept,
 * including on error. */
uint64_t fx_z63_safe_format_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_safe_format_sd_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
/* Route gate for the whole-card erase of "full format" (site 0x40327e78,
 * BL 0x40328aa4), which CardService runs before the format dispatch. Skips the
 * erase of a card with a FENESTRA folder; the format gate then clears the media
 * folders as for a quick format. The SD slot has no such erase in C2.01. */
uint64_t fx_z63_safe_format_erase_gate(uint32_t slot, uint32_t *card_state);
#endif
