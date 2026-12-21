#ifndef FENESTRA_Z63_SDK_TONE_H
#define FENESTRA_Z63_SDK_TONE_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

/*
 * z63.tone SDK service: whitelisted-key GET/SET over the existing
 * fx_z63_video_native_get/set pair. The key table is closed: a key that is
 * not listed here is rejected with FX_CAPABILITY and never reaches the
 * native accessor, so EL0 modules hold no raw setting-key capability.
 */
enum { Z63_TONE_KEY_COUNT = 7u };

/* Returns 1 when key is in the closed whitelist. */
int z63_svc_tone_key_allowed(uint32_t key);

/* Wire handler: q->arg[2] = FX_Z63_TONE_GET|FX_Z63_TONE_SET, q->data carries
 * {uint32 key, uint32 value}. GET replies with the value in data. Weak: a
 * build that links sdk.c without this object fails closed in sdk.c. */
FxResult z63_svc_tone_resource(const FxServiceRequest *q, FxServiceReply *a)
    __attribute__((weak));

#endif
