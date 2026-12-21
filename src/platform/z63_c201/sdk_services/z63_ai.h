#ifndef FENESTRA_Z63_SDK_AI_H
#define FENESTRA_Z63_SDK_AI_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

FxResult z63_svc_ai_call(struct FxZ63PortState *port, uint64_t token,
                         const FxServiceRequest *request,
                         FxServiceReply *reply) __attribute__((weak));
int fx_z63_ai_rollback(struct FxZ63PortState *port);

#endif
