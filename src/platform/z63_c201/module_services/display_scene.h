/* camera.display.scene on the Z6III, firmware C2.01: rectangles over live view. See src/services/display_scene.h. */
#ifndef FENESTRA_Z63_DISPLAY_SCENE_H
#define FENESTRA_Z63_DISPLAY_SCENE_H
#include "fenestra_platform.h"
#include "fenestra_weak.h"
FX_WEAK_DECL(FxResult, fx_z63_display_scene_resource, (uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                                       const FxServiceRequest *q, FxServiceReply *a));
/* The feature was switched off: takes the scene of this binding away. */
FX_WEAK_DECL(void, fx_z63_display_scene_off, (const uint64_t *cookie));
#endif
