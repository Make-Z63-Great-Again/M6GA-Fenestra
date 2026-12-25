#ifndef FENESTRA_Z63_DISPLAY_SCENE_ADAPTER_H
#define FENESTRA_Z63_DISPLAY_SCENE_ADAPTER_H
#include "fenestra_platform.h"

FxResult fx_z63_display_scene_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
                                       const FxServiceRequest *q, FxServiceReply *a);
void fx_z63_display_scene_off(const uint64_t *cookie);
void fx_z63_display_scene_stop_all(void);

#endif
