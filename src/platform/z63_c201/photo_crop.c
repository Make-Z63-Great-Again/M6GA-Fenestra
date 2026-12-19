#include "photo_crop.h"
#include "photo_tools.h"

#include <stddef.h>

static uint32_t round8(uint64_t numerator, uint64_t denominator) {
    if (denominator == 0u) return 0u;
    uint64_t value = (numerator + denominator / 2u) / denominator;
    value = (value + 4u) / 8u * 8u;
    return value > UINT32_C(0xffff) ? UINT32_C(0xffff) : (uint32_t)value;
}

int fx_z63_photo_crop_dims(uint32_t area, uint32_t base_width,
                           uint32_t base_height, FxZ63PhotoCropDims *out) {
    if (!out || base_width == 0u || base_height == 0u ||
        base_width > UINT32_C(0xffff) || base_height > UINT32_C(0xffff))
        return 0;
    uint32_t width = base_width;
    uint32_t height = base_height;
    switch (area) {
    case FX_Z63_PHOTO_AREA_FX:
        break;
    case FX_Z63_PHOTO_AREA_DX:
        width = round8((uint64_t)base_width * 2u, 3u);
        height = round8((uint64_t)base_height * 2u, 3u);
        break;
    case FX_Z63_PHOTO_AREA_43:
        width = round8((uint64_t)base_height * 4u, 3u);
        if (width > base_width) width = base_width;
        break;
    case FX_Z63_PHOTO_AREA_239:
        height = round8((uint64_t)base_width * 100u, 239u);
        if (height > base_height) height = base_height;
        break;
    case FX_Z63_PHOTO_AREA_6524:
        height = round8((uint64_t)base_width * 24u, 65u);
        if (height > base_height) height = base_height;
        break;
    case FX_Z63_PHOTO_AREA_169:
        height = round8((uint64_t)base_width * 9u, 16u);
        if (height > base_height) height = base_height;
        break;
    case FX_Z63_PHOTO_AREA_11:
        width = base_width < base_height ? round8(base_width, 1u)
                                         : round8(base_height, 1u);
        height = width;
        break;
    default:
        return 0;
    }
    if (width == 0u || height == 0u) return 0;
    out->width = (uint16_t)width;
    out->height = (uint16_t)height;
    return 1;
}

int fx_z63_photo_crop_rect(uint32_t area, FxZ63PhotoCropRect *out) {
    if (!out) return 0;
    FxZ63PhotoCropDims dims;
    if (!fx_z63_photo_crop_dims(area, FX_Z63_PHOTO_FULL_WIDTH,
                                FX_Z63_PHOTO_FULL_HEIGHT, &dims))
        return 0;
    out->x0 = (uint16_t)((FX_Z63_PHOTO_FULL_WIDTH - dims.width) / 2u);
    out->y0 = (uint16_t)((FX_Z63_PHOTO_FULL_HEIGHT - dims.height) / 2u);
    out->width = dims.width;
    out->height = dims.height;
    return 1;
}

int fx_z63_photo_crop_xmp_aspect(uint32_t area, xmp_meta_aspect *out) {
    if (!out) return 0;
    switch (area) {
    case FX_Z63_PHOTO_AREA_43: *out = XMP_META_ASPECT_4_3; return 1;
    case FX_Z63_PHOTO_AREA_239: *out = XMP_META_ASPECT_239_100; return 1;
    case FX_Z63_PHOTO_AREA_6524: *out = XMP_META_ASPECT_65_24; return 1;
    default: return 0;
    }
}

int fx_z63_photo_crop_view(uint32_t area, uint32_t view_width,
                           uint32_t view_height, FxZ63PhotoCropView *out) {
    if (!out || view_width == 0u || view_height == 0u ||
        view_width > UINT32_C(0xffff) || view_height > UINT32_C(0xffff))
        return 0;
    if (area != FX_Z63_PHOTO_AREA_239 && area != FX_Z63_PHOTO_AREA_6524)
        return 0;
    FxZ63PhotoCropRect crop;
    if (!fx_z63_photo_crop_rect(area, &crop)) return 0;
    uint64_t sx = ((uint64_t)view_width << 16) / crop.width;
    uint64_t sy = ((uint64_t)view_height << 16) / crop.height;
    uint32_t scale = (uint32_t)(sx < sy ? sx : sy);
    if (scale == 0u) return 0;
    uint32_t shown_w = (uint32_t)(((uint64_t)crop.width * scale) >> 16);
    uint32_t shown_h = (uint32_t)(((uint64_t)crop.height * scale) >> 16);
    if (shown_w == 0u || shown_h == 0u) return 0;
    out->crop = crop;
    out->scale_q16 = scale;
    out->shown_width = shown_w;
    out->shown_height = shown_h;
    out->offset_x = (view_width - shown_w) / 2u;
    out->offset_y = (view_height - shown_h) / 2u;
    return 1;
}

int fx_z63_photo_crop_view_to_sensor_y(const FxZ63PhotoCropView *view,
                                       uint16_t display_y, uint16_t *sensor_y) {
    if (!view || !sensor_y || view->scale_q16 == 0u) return 0;
    if ((uint32_t)display_y < view->offset_y) return 0;
    uint32_t rel = (uint32_t)display_y - view->offset_y;
    if (rel >= view->shown_height) return 0;
    uint64_t native = ((uint64_t)rel << 16) / view->scale_q16;
    if (native >= view->crop.height) native = view->crop.height - 1u;
    uint32_t total = view->crop.y0 + (uint32_t)native;
    if (total > UINT32_C(0xffff)) return 0;
    *sensor_y = (uint16_t)total;
    return 1;
}

int fx_z63_photo_crop_view_height_to_sensor(const FxZ63PhotoCropView *view,
                                            uint16_t display_height,
                                            uint16_t *sensor_height) {
    if (!view || !sensor_height || view->scale_q16 == 0u) return 0;
    uint64_t native = (((uint64_t)display_height << 16) +
                       view->scale_q16 / 2u) / view->scale_q16;
    if (native == 0u) native = 1u;
    if (native > view->crop.height) native = view->crop.height;
    if (native > UINT32_C(0xffff)) return 0;
    *sensor_height = (uint16_t)native;
    return 1;
}
