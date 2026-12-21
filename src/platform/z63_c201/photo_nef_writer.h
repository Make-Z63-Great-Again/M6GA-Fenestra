#ifndef FENESTRA_Z63_PHOTO_NEF_WRITER_H
#define FENESTRA_Z63_PHOTO_NEF_WRITER_H

#include "fenestra_platform.h"
#include <stddef.h>
#include <stdint.h>

/* Stock C2.01 tag writers derive both crop records from the same 0x280
 * rectangle in the shot record:
 *   0x4071d868  MakerNote 0x0045 -> 8 bytes  left, top, width, height
 *   0x4071b0c0  NEFInfo  0x000B -> 16 bytes version[4], left, top, width,
 *                                 height, CRC-16/CCITT-FALSE over the first
 *                                 12 bytes, then 2 pad bytes.
 * Both are patched only from a fully staged copy after the stock writer has
 * emitted its record; a failed patch leaves the stock record untouched. */
#define FX_Z63_NEF_CROP45_BYTES 8u
#define FX_Z63_NEF_INFO0B_BYTES 16u
#define FX_Z63_NEF_INFO0B_CRC_AT 12u
#define FX_Z63_NEF_INFO0B_CRC_SPAN 12u

typedef struct {
    uint16_t x0;
    uint16_t y0;
    uint16_t width;
    uint16_t height;
} FxZ63PhotoCropRect;

uint16_t fx_z63_nef_crc16(const uint8_t *bytes, size_t length);

/* Both return FX_OK only when the whole record was written. */
FxResult fx_z63_nef_write_crop45(uint8_t *record,
                                 const FxZ63PhotoCropRect *rect);
FxResult fx_z63_nef_write_info0b(uint8_t *record,
                                 const FxZ63PhotoCropRect *rect);

/* Firmware entry adapters.  Each calls the stock handler through its
 * displaced-first-instruction stub, then patches the emitted record. */
void fx_z63_photo_nef45_hook(uint64_t a0, uint64_t a1, uint64_t a2);
void fx_z63_photo_nef0b_hook(uint64_t a0, uint64_t a1, uint64_t a2);
void fx_z63_photo_nefxmp_hook(uint64_t a0, uint64_t a1, uint64_t a2);

#endif
