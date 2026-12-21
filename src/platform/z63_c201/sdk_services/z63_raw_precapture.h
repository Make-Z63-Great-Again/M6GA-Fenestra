#ifndef FENESTRA_Z63_SDK_RAW_PRECAPTURE_H
#define FENESTRA_Z63_SDK_RAW_PRECAPTURE_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* z63.raw.precapture service: return scalar policy and ring state only.
 * Strip/frame/metadata addresses never leave the Port. */
FxResult z63_svc_raw_precapture_status(struct FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status);

#endif
