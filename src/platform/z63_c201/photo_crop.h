#ifndef FENESTRA_Z63_PHOTO_CROP_H
#define FENESTRA_Z63_PHOTO_CROP_H

#include "xmp_meta_core.h"
#include <stdint.h>

/* Stock C2.01 FX active frame from the size table at 0x42bce4b0
 * ([0][0][0], 6048x4032), cross-checked against 0x42bce16c entry 0. */
#define FX_Z63_PHOTO_FULL_WIDTH 6048u
#define FX_Z63_PHOTO_FULL_HEIGHT 4032u

typedef struct {
    uint16_t width;
    uint16_t height;
} FxZ63PhotoCropDims;

/* Sensor rectangle in unrotated full-frame pixels, origin top-left. */
typedef struct {
    uint16_t x0;
    uint16_t y0;
    uint16_t width;
    uint16_t height;
} FxZ63PhotoCropRect;

/* All crops are centred and aligned to an 8-pixel sensor/YCbCr boundary. */
int fx_z63_photo_crop_dims(uint32_t area, uint32_t base_width,
                           uint32_t base_height, FxZ63PhotoCropDims *out);
int fx_z63_photo_crop_rect(uint32_t area, FxZ63PhotoCropRect *out);
int fx_z63_photo_crop_xmp_aspect(uint32_t area, xmp_meta_aspect *out);

/* Live-view display mapping for the centred wide crops (2.39:1, 65:24).  The
 * crop is fitted into the given view window preserving aspect; points and
 * heights map between display pixels and full-frame sensor pixels. */
typedef struct {
    FxZ63PhotoCropRect crop;
    uint32_t offset_x;
    uint32_t offset_y;
    uint32_t scale_q16; /* display pixels per sensor pixel, Q16.16 */
    uint32_t shown_width;
    uint32_t shown_height;
} FxZ63PhotoCropView;

int fx_z63_photo_crop_view(uint32_t area, uint32_t view_width,
                           uint32_t view_height, FxZ63PhotoCropView *out);
int fx_z63_photo_crop_view_to_sensor_y(const FxZ63PhotoCropView *view,
                                       uint16_t display_y, uint16_t *sensor_y);
int fx_z63_photo_crop_view_height_to_sensor(const FxZ63PhotoCropView *view,
                                            uint16_t display_height,
                                            uint16_t *sensor_height);

#endif
