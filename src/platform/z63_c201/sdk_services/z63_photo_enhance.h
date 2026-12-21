#ifndef FENESTRA_Z63_SDK_PHOTO_ENHANCE_H
#define FENESTRA_Z63_SDK_PHOTO_ENHANCE_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* camera.photo.enhance v2 primitives: stock observation/write, hook report,
 * raw config I/O. Selection and rollback policy live in the WLM. */
FxResult z63_svc_photo_enhance_status(struct FxZ63PortState *port,
                                      FxZ63PhotoEnhanceStatus *status);
FxResult z63_svc_photo_enhance_write_smoothing(struct FxZ63PortState *port,
                                               uint32_t stock_value);
FxResult z63_svc_photo_enhance_report(struct FxZ63PortState *port,
                                      const FxZ63PhotoEnhanceReport *report);
FxResult z63_svc_photo_enhance_clear(struct FxZ63PortState *port);
FxResult z63_svc_photo_enhance_config_read(struct FxZ63PortState *port,
                                           uint8_t *out, uint32_t *bytes);
FxResult z63_svc_photo_enhance_config_write(struct FxZ63PortState *port,
                                            const uint8_t *raw, uint32_t bytes);

#endif
