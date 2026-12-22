#ifndef FENESTRA_Z63_SDK_FN3_H
#define FENESTRA_Z63_SDK_FN3_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

FxResult z63_svc_fn3_call(struct FxZ63PortState *port,
                          const FxPlatformOwner *owner,
                          const FxServiceRequest *request,
                          FxServiceReply *reply) __attribute__((weak));
void fx_z63_fn3_callback(uint32_t kind, uint32_t timeout_ms);
void fx_z63_fn3_boot_if_attached(struct FxZ63PortState *port);

#endif
