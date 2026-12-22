#ifndef FENESTRA_Z63_SDK_TONE_H
#define FENESTRA_Z63_SDK_TONE_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_weak.h"
#include "z63_platform.h"

/*
 * z63.tone / camera.video.tone SDK services: whitelisted-key GET/SET over the existing
 * fx_z63_video_native_get/set pair. The key table is closed: a key that is
 * not listed here is rejected with FX_CAPABILITY and never reaches the
 * native accessor, so EL0 modules hold no raw setting-key capability.
 * Each key carries a Port-owned generation that advances on every
 * successful write; camera.video.tone CAS refuses a stale generation.
 */
enum { Z63_TONE_KEY_COUNT = 9u };

/* Returns 1 when key is in the closed whitelist. */
int z63_svc_tone_key_allowed(uint32_t key);

/* Wire handler: q->arg[2] = FX_Z63_TONE_GET|FX_Z63_TONE_SET, q->data carries
 * {uint32 key, uint32 value}. GET replies with the value in data. Weak: a
 * build that links sdk.c without this object fails closed in sdk.c. */
FX_WEAK_DECL(FxResult, z63_svc_tone_resource,
             (const FxServiceRequest *q, FxServiceReply *a));

/* Read the current value and generation of a whitelisted key. */
FxResult z63_svc_tone_state(uint32_t key, uint32_t *value, uint32_t *generation);

/* Strict setter used by camera.video.color Commit and rollback: requires
 * APP_READY, optionally checks expected_generation, writes the native key,
 * reads it back, and advances the generation only on a verified write. */
FxResult z63_svc_tone_apply(uint32_t key, uint32_t value,
                            uint32_t expected_generation, int use_cas,
                            uint32_t *generation_out);

/* Full camera.video.tone resource dispatcher (ATTACH/DETACH/PANIC/CALL). */
FxResult z63_svc_video_tone_resource(uint32_t op, FxPlatformOwner *owner,
                                     uint64_t token, const FxServiceRequest *q,
                                     FxServiceReply *a);

#endif
