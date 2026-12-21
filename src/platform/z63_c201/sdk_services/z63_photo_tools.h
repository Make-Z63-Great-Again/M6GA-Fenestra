#ifndef FENESTRA_Z63_SDK_PHOTO_TOOLS_H
#define FENESTRA_Z63_SDK_PHOTO_TOOLS_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* camera.photo.tools v2: Port-side trust boundary for the plugin-owned
 * still-photo policy. The service observes the environment, applies stock
 * write primitives and validates published configuration; it never decides. */
FxResult z63_svc_photo_tools_status(struct FxZ63PortState *port,
                                    FxZ63PhotoToolsStatus *status);
FxResult z63_svc_photo_tools_write_area(struct FxZ63PortState *port, uint32_t area);
FxResult z63_svc_photo_tools_write_tone(struct FxZ63PortState *port, uint32_t mode);
FxResult z63_svc_photo_tools_restore(struct FxZ63PortState *port);
FxResult z63_svc_photo_tools_report(struct FxZ63PortState *port,
                                    const FxZ63PhotoToolsReport *report);
FxResult z63_svc_photo_tools_routeb_config(struct FxZ63PortState *port,
                                           const FxZ63PhotoToolsRouteB *config);
FxResult z63_svc_photo_tools_xmp_chunk(struct FxZ63PortState *port,
                                       const FxZ63PhotoToolsXmpChunk *chunk,
                                       uint32_t bytes);
FxResult z63_svc_photo_tools_xmp_commit(struct FxZ63PortState *port,
                                        const FxZ63PhotoToolsXmpChunk *commit);

#endif
