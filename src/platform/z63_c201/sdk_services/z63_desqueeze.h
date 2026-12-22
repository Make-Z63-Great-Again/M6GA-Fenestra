#ifndef FENESTRA_Z63_SDK_DESQUEEZE_H
#define FENESTRA_Z63_SDK_DESQUEEZE_H

#include "fenestra_platform.h"
#include "fenestra_weak.h"
#include "fenestra_z63_sdk.h"

FX_WEAK_DECL(FxResult, z63_svc_desqueeze_resource,
             (uint32_t op, FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,
              const FxServiceRequest *request, FxServiceReply *reply));

#endif
