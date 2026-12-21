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
