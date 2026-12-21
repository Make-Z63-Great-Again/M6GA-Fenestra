#ifndef FENESTRA_Z63_SDK_RAW_PRECAPTURE_H
#define FENESTRA_Z63_SDK_RAW_PRECAPTURE_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* z63.raw.precapture service: return scalar policy and ring state only.
 * Strip/frame/metadata addresses never leave the Port. */
FxResult z63_svc_raw_precapture_status(struct FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status);
/* Read-only diagnostic snapshot for DIAG.TXT. */
void fx_z63_pc_diag(const struct FxZ63PortState *port, uint32_t *plan_valid,
                    uint32_t *frame_mode, uint32_t *mark_calls);

#endif
