#ifndef FENESTRA_Z63_SDK_PHOTO_TOOLS_H
#define FENESTRA_Z63_SDK_PHOTO_TOOLS_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* z63.photo.tools service: bounded still-photo selections and scalar state. */
FxResult z63_svc_photo_tools_status(struct FxZ63PortState *port,
                                    FxZ63PhotoToolsStatus *status);
FxResult z63_svc_photo_tools_select_sdr(struct FxZ63PortState *port, uint32_t mode);
FxResult z63_svc_photo_tools_select_area(struct FxZ63PortState *port, uint32_t area);
FxResult z63_svc_photo_tools_toggle_raw(struct FxZ63PortState *port);
FxResult z63_svc_photo_tools_restore(struct FxZ63PortState *port);

#endif
