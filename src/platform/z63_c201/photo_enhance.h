#ifndef FENESTRA_Z63_PHOTO_ENHANCE_H
#define FENESTRA_Z63_PHOTO_ENHANCE_H

#include "fenestra_platform.h"
#include <stdint.h>

#define FX_Z63_PHOTO_ENHANCE_FEATURE "photo_enhance"

#define FX_Z63_KEY_EXPOSURE_SMOOTHING      UINT32_C(0x2000437)
#define FX_Z63_KEY_LONG_EXPOSURE_NR        UINT32_C(0x07000f15)
#define FX_Z63_KEY_SHUTTER_SPEED           UINT32_C(0x07000208)
#define FX_Z63_KEY_ISO                     UINT32_C(0x07000f08)
#define FX_Z63_KEY_FNUMBER                 UINT32_C(0x07000f09)

#define FX_Z63_EXPOSURE_TRACKED_COUNT 3u
#define FX_Z63_DARK_CURRENT_LENR_FLOOR 192u

enum {
    FX_Z63_FLICKER_SMOOTH_OFF = 0u,
    FX_Z63_FLICKER_SMOOTH_LOW = 1u,
    FX_Z63_FLICKER_SMOOTH_HIGH = 2u,
    FX_Z63_FLICKER_SMOOTH_COUNT = 3u,
    FX_Z63_DARK_CURRENT_THRESHOLD_STOCK = 0u,
    FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED = 1u,
    FX_Z63_DARK_CURRENT_THRESHOLD_COUNT = 2u,
};

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t stock_captured;
    _Atomic uint32_t flicker_smooth;
    _Atomic uint32_t dark_current_extended;
    _Atomic uint32_t flicker_stock;
    _Atomic uint32_t dark_current_stock;
    _Atomic uint32_t applied_flicker;
    _Atomic uint32_t applied_dark_current;
    _Atomic uint32_t selected;
    _Atomic uint32_t exposure_seen[FX_Z63_EXPOSURE_TRACKED_COUNT];
    _Atomic uint32_t exposure_desired[FX_Z63_EXPOSURE_TRACKED_COUNT];
    _Atomic uint32_t exposure_applied[FX_Z63_EXPOSURE_TRACKED_COUNT];
    _Atomic uint32_t exposure_sample[FX_Z63_EXPOSURE_TRACKED_COUNT];
} FxZ63PhotoEnhance;

struct FxZ63PortState;

void fx_z63_photo_enhance_init(FxZ63PhotoEnhance *photo);
void fx_z63_photo_enhance_reset(struct FxZ63PortState *port);

uint32_t fx_z63_photo_exposure_filter(uint32_t key, uint32_t value);
uint32_t fx_z63_photo_lenr_should_run(uint32_t stock_on, uint32_t exposure_units);

#endif
