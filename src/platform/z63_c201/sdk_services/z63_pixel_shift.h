#ifndef FENESTRA_Z63_SDK_PIXEL_SHIFT_H
#define FENESTRA_Z63_SDK_PIXEL_SHIFT_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* camera.photo.pixel_shift service: bounded selection/state operations.
 * Framebuffers, file paths and the merge runner stay inside the Port. */
FxResult z63_svc_pixel_shift_status(struct FxZ63PortState *port,
                                    FxZ63PixelShiftStatus *status);
FxResult z63_svc_pixel_shift_cycle_size(struct FxZ63PortState *port);
FxResult z63_svc_pixel_shift_clear(struct FxZ63PortState *port);
FxResult z63_svc_pixel_shift_toggle(struct FxZ63PortState *port, uint32_t index);

#endif
