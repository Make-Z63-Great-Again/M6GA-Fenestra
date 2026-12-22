#ifndef FENESTRA_Z63_SDK_CALLBACKS_H
#define FENESTRA_Z63_SDK_CALLBACKS_H

#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_weak.h"

FX_WEAK_DECL(FxResult, z63_svc_callbacks_call, (const FxPlatformOwner *owner, const FxServiceRequest *request, FxServiceReply *reply));
/* The owner is gone: frees its slots and answers a waiting caller. */
FX_WEAK_DECL(void, z63_svc_callbacks_release, (const FxPlatformOwner *owner));
int fx_z63_callback_attached(uint32_t feature);
FxResult fx_z63_callback_call(uint32_t feature, uint32_t kind,
                              uint32_t arg0, uint32_t arg1, uint32_t timeout_ms);
/* Split form for callers that must not block: post once, poll the result. */
int32_t fx_z63_callback_post(uint32_t feature, uint32_t kind,
                             uint32_t arg0, uint32_t arg1);
FxResult fx_z63_callback_result(uint32_t feature, uint32_t sequence);

#endif
