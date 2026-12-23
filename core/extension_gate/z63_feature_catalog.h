#ifndef Z63_FEATURE_CATALOG_H
#define Z63_FEATURE_CATALOG_H

#include <stddef.h>
#include "z63_extension_gate.h"

#ifdef __cplusplus
extern "C" {
#endif

#define Z63_FEATURE_CATALOG_COUNT 35u

enum z63_feature_code {
    Z63_FEATURE_BATTERY_GUARD = 1,
    Z63_FEATURE_CFGMENU,
    Z63_FEATURE_COMPOSE,
    Z63_FEATURE_FALSE_COLOR,
    Z63_FEATURE_GYRO_GCSV,
    Z63_FEATURE_RETIRED_6 = 6, /* was H.265 bit rate tiers; do not reuse */
    Z63_FEATURE_AI_MODEL_SWITCH,
    Z63_FEATURE_NRAW_TIER,
    Z63_FEATURE_PAIRED_HDR,
    Z63_FEATURE_PHOTO_PRESETS,
    Z63_FEATURE_RETIRED_11 = 11, /* was prores_ctrl; do not reuse */
    Z63_FEATURE_R3D_NE,
    Z63_FEATURE_RAW_QUALITY,
    Z63_FEATURE_VIDEO_COLOR_LUT,
    Z63_FEATURE_ZH_FONT,
    Z63_FEATURE_RETIRED_16 = 16, /* was RAW pre-capture; do not reuse */
    Z63_FEATURE_WAV_SHUTTER = 17,
    Z63_FEATURE_RETIRED_18 = 18, /* was N-Log high ISO noise reduction; do not reuse */
    Z63_FEATURE_LOG_TYPE = 19,
    Z63_FEATURE_VIEW_ASSIST = 20,
    Z63_FEATURE_PHOTO_TOOLS = 21,
    Z63_FEATURE_AF_SUBJECT_OVERLAY = 22,
    Z63_FEATURE_RETIRED_23 = 23, /* was anamorphic desqueeze; do not reuse */
    Z63_FEATURE_DEBUG_BRIDGE = 24,
    Z63_FEATURE_PIXEL_SHIFT = 25,
    Z63_FEATURE_PHOTO_ENHANCE = 26,
    Z63_FEATURE_3D_LUT = 27,
    Z63_FEATURE_RETIRED_28 = 28, /* was black level; do not reuse */
    Z63_FEATURE_THERMAL_STOP = 29,
    Z63_FEATURE_RETIRED_30 = 30, /* was 3:2 recording; do not reuse */
    Z63_FEATURE_CARD_WRITE = 31,
    Z63_FEATURE_SAFE_FORMAT = 32,
    Z63_FEATURE_DEHAZE = 33,
    Z63_FEATURE_NOISEFLT = 34,
    Z63_FEATURE_BURST_C40 = 35
};

/* A removed feature: an old plugin file for it is neither packed nor loaded. */
static inline int z63_feature_is_retired(uint32_t code)
{
    switch (code) {
    case Z63_FEATURE_RETIRED_23:
    case Z63_FEATURE_RETIRED_28:
    case Z63_FEATURE_RETIRED_6:
    case Z63_FEATURE_RETIRED_16:
    case Z63_FEATURE_RETIRED_18:
    case Z63_FEATURE_RETIRED_11:
    case Z63_FEATURE_RETIRED_30:
        return 1;
    default:
        return 0;
    }
}

const z63_extension_desc_t *z63_feature_catalog(size_t *count);
/* Resolve a plugin manifest feature_id (e.g. "org.m6ga.video_color_lut") to
 * its catalog id_code, or 0 if not mapped. */
uint32_t z63_feature_code_for_manifest_id(const char *feature_id);

#ifdef __cplusplus
}
#endif

#endif /* Z63_FEATURE_CATALOG_H */
