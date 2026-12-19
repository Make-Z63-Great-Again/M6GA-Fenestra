#ifndef FENESTRA_Z63_PHOTO_RAW_H
#define FENESTRA_Z63_PHOTO_RAW_H

#include "fenestra_platform.h"
#include "photo_crop.h"
#include <stddef.h>
#include <stdint.h>

struct FxZ63PortState;

int fx_z63_photo_raw_admitted(const struct FxZ63PortState *port);

/* When RAW uncropped is active the NEF keeps the full FX frame while the
 * compressed image, preview, live view and AF use the selected crop.
 * When it is inactive the NEF and compressed/image frames match. */
int fx_z63_photo_raw_frames(const struct FxZ63PortState *port,
                            FxZ63PhotoCropRect *nef,
                            FxZ63PhotoCropRect *compressed);

/* A fresh sidecar XMP packet (not an in-place NEF or existing-XMP updater)
 * is produced only for the three custom aspect crops with uncropped RAW on. */
size_t fx_z63_photo_raw_xmp_measure(const struct FxZ63PortState *port,
                                    const char *raw_name,
                                    size_t raw_name_len, FxResult *result);
FxResult fx_z63_photo_raw_xmp_write(const struct FxZ63PortState *port,
                                    const char *raw_name, size_t raw_name_len,
                                    char *out, size_t capacity);

#endif
