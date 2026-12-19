#ifndef FENESTRA_Z63_PHOTO_NEF_WRITER_H
#define FENESTRA_Z63_PHOTO_NEF_WRITER_H

#include "fenestra_platform.h"
#include "photo_crop.h"
#include <stddef.h>
#include <stdint.h>

struct FxZ63PortState;

/* Stock C2.01 tag writers derive both crop records from the same 0x280
 * rectangle in the shot record:
 *   0x4071d868  MakerNote 0x0045 -> 8 bytes  left, top, width, height
 *   0x4071b0c0  NEFInfo  0x000B -> 16 bytes version[4], left, top, width,
 *                                 height, CRC-16/CCITT-FALSE over the first
 *                                 12 bytes, then 2 pad bytes.
 * Both are patched in place after the stock writer has emitted its record,
 * so the version bytes and the surrounding IFD stay untouched. */
#define FX_Z63_NEF_CROP45_BYTES 8u
#define FX_Z63_NEF_INFO0B_BYTES 16u
#define FX_Z63_NEF_INFO0B_CRC_AT 12u
#define FX_Z63_NEF_INFO0B_CRC_SPAN 12u

uint16_t fx_z63_nef_crc16(const uint8_t *bytes, size_t length);

/* Both return FX_OK only when the whole record was written. */
FxResult fx_z63_nef_write_crop45(uint8_t *record,
                                 const FxZ63PhotoCropRect *rect);
FxResult fx_z63_nef_write_info0b(uint8_t *record,
                                 const FxZ63PhotoCropRect *rect);

/* Patch the stock-written records for an uncropped RAW shot.  Returns 1 when
 * a patch was applied and 0 when the feature is gated off or nothing changed. */
int fx_z63_nef_patch_crop45(struct FxZ63PortState *port, uint8_t *record);
int fx_z63_nef_patch_info0b(struct FxZ63PortState *port, uint8_t *record);

/* Embedded crs:Crop* packet for the NEF XMP tag.  The stock template at
 * 0x44b8f630 is 0x238 bytes of XMP Core skeleton with no crs properties, so
 * this builds a fresh packet with the same xpacket framing plus the crop.
 * Capacity is checked before any byte is written. */
size_t fx_z63_nef_xmp_measure(struct FxZ63PortState *port,
                              const char *raw_name, size_t raw_name_len,
                              FxResult *result);
FxResult fx_z63_nef_xmp_write(struct FxZ63PortState *port,
                              const char *raw_name, size_t raw_name_len,
                              uint8_t *dst, size_t capacity);

/* Firmware entry adapters.  Each calls the stock handler through its
 * displaced-first-instruction stub, then patches the emitted record. */
void fx_z63_photo_nef45_hook(uint64_t a0, uint64_t a1, uint64_t a2);
void fx_z63_photo_nef0b_hook(uint64_t a0, uint64_t a1, uint64_t a2);
void fx_z63_photo_nefxmp_hook(uint64_t a0, uint64_t a1, uint64_t a2);

#endif
