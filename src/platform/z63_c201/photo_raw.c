#include "photo_raw.h"
#include "item51.h"
#include "port.h"
#include "photo_tools.h"

static int raw_uncropped_selectable(const FxZ63PortState *port) {
    return port && fx_z63_photo_tools_ordinary_mode(port) &&
           fx_z63_photo_tools_raw_uncropped(port) &&
           !fx_z63_item51_record_busy();
}

int fx_z63_photo_raw_admitted(const FxZ63PortState *port) {
    return raw_uncropped_selectable(port);
}

int fx_z63_photo_raw_frames(const FxZ63PortState *port,
                            FxZ63PhotoCropRect *nef,
                            FxZ63PhotoCropRect *compressed) {
    if (!port || !nef || !compressed) return 0;
    uint32_t area = fx_z63_photo_tools_image_area(port);
    FxZ63PhotoCropRect crop;
    if (!fx_z63_photo_crop_rect(area, &crop)) return 0;
    *compressed = crop;
    if (raw_uncropped_selectable(port) && area != FX_Z63_PHOTO_AREA_FX) {
        *nef = (FxZ63PhotoCropRect){ 0u, 0u, FX_Z63_PHOTO_FULL_WIDTH,
                                     FX_Z63_PHOTO_FULL_HEIGHT };
    } else {
        *nef = crop;
    }
    return 1;
}

static xmp_meta_status raw_xmp_request(const FxZ63PortState *port,
                                       xmp_meta_crop_request *request) {
    if (!port || !request) return XMP_META_INVALID;
    if (!raw_uncropped_selectable(port)) return XMP_META_INVALID;
    uint32_t area = fx_z63_photo_tools_image_area(port);
    xmp_meta_aspect aspect;
    if (!fx_z63_photo_crop_xmp_aspect(area, &aspect)) return XMP_META_INVALID;
    *request = (xmp_meta_crop_request){
        FX_Z63_PHOTO_FULL_WIDTH, FX_Z63_PHOTO_FULL_HEIGHT, aspect, 0u,
    };
    return XMP_META_OK;
}

size_t fx_z63_photo_raw_xmp_measure(const FxZ63PortState *port,
                                    const char *raw_name,
                                    size_t raw_name_len, FxResult *result) {
    xmp_meta_crop_request request;
    xmp_meta_status status = raw_xmp_request(port, &request);
    size_t required = 0u;
    if (status == XMP_META_OK)
        status = xmp_meta_measure(&request, raw_name, raw_name_len, &required);
    if (result)
        *result = status == XMP_META_OK ? FX_OK
                 : status == XMP_META_CAPACITY ? FX_BOUNDS : FX_CAPABILITY;
    return required;
}

FxResult fx_z63_photo_raw_xmp_write(const FxZ63PortState *port,
                                    const char *raw_name, size_t raw_name_len,
                                    char *out, size_t capacity) {
    if (!out || capacity == 0u) return FX_ARGUMENT;
    xmp_meta_crop_request request;
    xmp_meta_status status = raw_xmp_request(port, &request);
    if (status != XMP_META_OK) return FX_CAPABILITY;
    status = xmp_meta_write(&request, raw_name, raw_name_len, out, capacity);
    if (status == XMP_META_OK) return FX_OK;
    return status == XMP_META_CAPACITY ? FX_BOUNDS : FX_CAPABILITY;
}
