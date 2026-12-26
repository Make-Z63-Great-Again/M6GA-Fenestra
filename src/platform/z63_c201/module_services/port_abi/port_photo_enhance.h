/* "camera.photo.enhance" version 2 wire ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/photo_enhance/include/fenestra_z63_sdk.h
 * byte-for-byte. All messages are little-endian without pointers. */
#ifndef PORT_PHOTO_ENHANCE_H
#define PORT_PHOTO_ENHANCE_H

#include <stdint.h>

#define FX_Z63_PHOTO_ENHANCE_BINDING       "camera.photo.enhance"
#define FX_Z63_PHOTO_ENHANCE_VERSION       2u
#define FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES  16u

#define FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED  1u
#define FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE 2u
#define FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY 4u
#define FX_Z63_PHOTO_ENHANCE_FLAG_BUSY     8u
#define FX_Z63_PHOTO_ENHANCE_FLAG_READY    16u

enum {
    FX_Z63_PHOTO_ENHANCE_STATUS = 0u,
    FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING = 1u,
    FX_Z63_PHOTO_ENHANCE_REPORT = 2u,
    FX_Z63_PHOTO_ENHANCE_CLEAR = 3u,
    FX_Z63_PHOTO_ENHANCE_CONFIG_READ = 4u,
    FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE = 5u
};

enum {
    FX_Z63_FLICKER_SMOOTH_OFF = 0u,
    FX_Z63_FLICKER_SMOOTH_LOW = 1u,
    FX_Z63_FLICKER_SMOOTH_HIGH = 2u,
    FX_Z63_FLICKER_SMOOTH_COUNT = 3u,
    FX_Z63_DARK_CURRENT_THRESHOLD_STOCK = 0u,
    FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED = 1u,
    FX_Z63_DARK_CURRENT_THRESHOLD_COUNT = 2u
};

#define FX_Z63_EXPOSURE_TRACKED_COUNT 3u

typedef struct {
    uint32_t level, reserved;
} FxZ63PhotoEnhanceRequest;

typedef struct {
    uint32_t flags, smoothing_stock, lenr_stock, release_stock;
} FxZ63PhotoEnhanceStatus;

typedef struct {
    uint32_t active, flicker_level, dark_level, flicker_limit_q8,
             lenr_units_floor, reserved;
} FxZ63PhotoEnhanceReport;

_Static_assert(sizeof(FxZ63PhotoEnhanceRequest) == 8u, "Z63 photo enhance request ABI");
_Static_assert(sizeof(FxZ63PhotoEnhanceStatus) == 16u, "Z63 photo enhance status ABI");
_Static_assert(sizeof(FxZ63PhotoEnhanceReport) == 24u, "Z63 photo enhance report ABI");

uint32_t fx_z63_photo_exposure_filter(uint32_t key, uint32_t value);
uint32_t fx_z63_photo_lenr_should_run(uint32_t stock_on, uint32_t exposure_units);
void fx_z63_photo_enhance_set_enabled(int enabled);

#endif
