#ifndef FENESTRA_Z63_RAW_QUALITY_H
#define FENESTRA_Z63_RAW_QUALITY_H

#include <stdint.h>

/* C2.01 Port device. Use FX_BIND_CALL with arg[3] = 0. GET takes no payload;
 * SET takes FxZ63RawQualitySet. Successful replies contain FxZ63RawQuality. */
#define FX_Z63_RAW_QUALITY_BINDING "camera.photo.raw_quality"
#define FX_Z63_RAW_QUALITY_VERSION 1u
#define FX_Z63_RAW_QUALITY_MAX_INDEX 12u
enum { FX_Z63_RAW_QUALITY_GET, FX_Z63_RAW_QUALITY_SET };

typedef struct {
    uint32_t index;        /* Nikon ordinary quality index, 6 is RAW only. */
    uint32_t quality_type; /* 0: RAW+JPEG, 1: RAW, 3: JPEG. */
    uint32_t release_mode; /* Effective Nikon release setting. */
    uint32_t writable;
} FxZ63RawQuality;

typedef struct {
    uint32_t expected_index; /* From GET. A different current index returns FX_STALE. */
    uint32_t index;
} FxZ63RawQualitySet;

_Static_assert(sizeof(FxZ63RawQuality) == 16u, "Z63 RAW quality reply ABI");
_Static_assert(sizeof(FxZ63RawQualitySet) == 8u, "Z63 RAW quality request ABI");

#endif
