#ifndef FENESTRA_Z63_SDK_FN3_H
#define FENESTRA_Z63_SDK_FN3_H

#include "fenestra_platform.h"
#include "fenestra_weak.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

FX_WEAK_DECL(FxResult, z63_svc_fn3_call, (struct FxZ63PortState *port,
                          const FxPlatformOwner *owner,
                          const FxServiceRequest *request,
                          FxServiceReply *reply));
/* Put back every data word the plugin changed through STORE_WORDS. */
FX_WEAK_DECL(void, z63_svc_fn3_detach, (const FxPlatformOwner *owner));
void fx_z63_fn3_boot_if_attached(struct FxZ63PortState *port);

#endif
