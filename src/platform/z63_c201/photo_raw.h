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

#endif
