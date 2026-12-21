#ifndef FENESTRA_Z63_SDK_PHOTO_ENHANCE_H
#define FENESTRA_Z63_SDK_PHOTO_ENHANCE_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* camera.photo.enhance service: bounded flicker/dark-current selection,
 * scalar state and rollback through the existing photo-enhance runtime. */
FxResult z63_svc_photo_enhance_status(struct FxZ63PortState *port,
                                      FxZ63PhotoEnhanceStatus *status);
FxResult z63_svc_photo_enhance_select_flicker(struct FxZ63PortState *port, uint32_t level);
FxResult z63_svc_photo_enhance_select_dark_current(struct FxZ63PortState *port, uint32_t level);
FxResult z63_svc_photo_enhance_restore(struct FxZ63PortState *port);

#endif
