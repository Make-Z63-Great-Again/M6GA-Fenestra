#include "z63_tone.h"

#include "fenestra_memory.h"
#include "../port.h"
#include "../log_interlock.h"
#include "../item51.h"
#include "../view_assist_runtime.h"
#include "../photo_log.h"

#include <stdatomic.h>

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);

/* The public SDK constants must stay identical to the Port's own keys. */
_Static_assert(FX_Z63_TONE_KEY_FILE_TYPE == FX_Z63_LOG_FILE_TYPE_KEY, "z63.tone file-type key");
_Static_assert(FX_Z63_TONE_KEY_TONE_PRORES == FX_Z63_LOG_TONE_KEY_PRORES, "z63.tone ProRes tone key");
_Static_assert(FX_Z63_TONE_KEY_TONE_H265 == FX_Z63_LOG_TONE_KEY_H265, "z63.tone H.265 tone key");
_Static_assert(FX_Z63_TONE_KEY_VIEW_ASSIST == FX_Z63_VIEW_ASSIST_KEY, "z63.tone View Assist key");
_Static_assert(FX_Z63_TONE_KEY_PHOTO_CONTEXT == FX_Z63_PHOTO_CONTEXT_KEY,
               "camera.video.tone photo context key");
_Static_assert(FX_Z63_TONE_KEY_PHOTO_TONE == FX_Z63_PHOTO_TONE_KEY,
               "camera.video.tone photo tone key");

/* Closed key whitelist. Each entry is a scalar setting the Port already
 * reads or writes through the same native pair. */
static const uint32_t tone_keys[Z63_TONE_KEY_COUNT] = {
    FX_Z63_TONE_KEY_FILE_TYPE,
    FX_Z63_TONE_KEY_TONE_PRORES,
    FX_Z63_TONE_KEY_TONE_H265,
    FX_Z63_TONE_KEY_VIEW_ASSIST,
    FX_Z63_TONE_KEY_MONITOR_VOLUME,
    FX_Z63_TONE_KEY_NRAW_QUALITY,
    FX_Z63_TONE_KEY_NLOG_NR_LEVEL,
    FX_Z63_TONE_KEY_PHOTO_CONTEXT,
    FX_Z63_TONE_KEY_PHOTO_TONE,
};

static _Atomic uint32_t tone_generation[Z63_TONE_KEY_COUNT];
static _Atomic uint32_t tone_lock;

static int tone_index(uint32_t key)
{
    for (uint32_t i = 0u; i < Z63_TONE_KEY_COUNT; ++i)
        if (tone_keys[i] == key)
            return (int)i;
    return -1;
}

int z63_svc_tone_key_allowed(uint32_t key)
{
    return tone_index(key) >= 0;
}

static uint32_t tone_generation_get(uint32_t index)
{
    uint32_t gen = atomic_load_explicit(&tone_generation[index],
                                        memory_order_acquire);
    if (gen == 0u) {
        uint32_t zero = 0u, one = 1u;
        if (atomic_compare_exchange_strong_explicit(
                &tone_generation[index], &zero, one, memory_order_acq_rel,
                memory_order_acquire))
            gen = one;
        else
            gen = zero ? zero : 1u;
    }
    return gen;
}

FxResult z63_svc_tone_state(uint32_t key, uint32_t *value, uint32_t *generation)
{
    int index = tone_index(key);
    if (index < 0)
        return FX_CAPABILITY;
    if (!value)
        return FX_ARGUMENT;
    uint32_t observed = 0u;
    if (fx_z63_video_native_get(key, &observed) != 1u)
        return FX_IO;
    *value = observed;
    if (generation)
        *generation = tone_generation_get((uint32_t)index);
    return FX_OK;
}

FxResult z63_svc_tone_apply(uint32_t key, uint32_t value,
                            uint32_t expected_generation, int use_cas,
                            uint32_t *generation_out)
{
    int index = tone_index(key);
    if (index < 0)
        return FX_CAPABILITY;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_CAPABILITY;
    if (key == FX_Z63_TONE_KEY_NLOG_NR_LEVEL && fx_z63_item51_record_busy())
        return FX_BUSY;
    uint32_t idle = 0u;
    if (!atomic_compare_exchange_strong_explicit(
            &tone_lock, &idle, 1u, memory_order_acquire, memory_order_relaxed))
        return FX_BUSY;
    FxResult result = FX_OK;
    uint32_t gen = tone_generation_get((uint32_t)index);
    uint32_t old = 0u;
    if (use_cas && expected_generation != gen) {
        result = FX_STALE;
        goto done;
    }
    if (gen == UINT32_MAX) {
        result = FX_BUDGET;
        goto done;
    }
    if (fx_z63_video_native_get(key, &old) != 1u) {
        result = FX_IO;
        goto done;
    }
    if (fx_z63_video_native_set(key, value) != 1u) {
        result = FX_IO;
        goto done;
    }
    uint32_t observed = 0u;
    if (fx_z63_video_native_get(key, &observed) != 1u || observed != value) {
        if (observed != old)
            (void)fx_z63_video_native_set(key, old);
        result = FX_INTEGRITY;
        goto done;
    }
    gen += 1u;
    atomic_store_explicit(&tone_generation[index], gen, memory_order_release);
    if (generation_out)
        *generation_out = gen;
done:
    atomic_store_explicit(&tone_lock, 0u, memory_order_release);
    return result;
}

FxResult z63_svc_tone_resource(const FxServiceRequest *q, FxServiceReply *a)
{
    if (!q || !a || q->arg[3] || q->bytes != 8u)
        return FX_ARGUMENT;
    uint32_t kv[2];
    memcpy(&kv, q->data, sizeof(kv));
    if (!z63_svc_tone_key_allowed(kv[0]))
        return FX_CAPABILITY;
    if (q->arg[2] == FX_Z63_TONE_GET) {
        if (kv[1])
            return FX_ARGUMENT;
        uint32_t value = 0u;
        if (fx_z63_video_native_get(kv[0], &value) != 1u)
            return FX_IO;
        memcpy(a->data, &value, sizeof(value));
        a->bytes = sizeof(value);
        return FX_OK;
    }
    if (q->arg[2] == FX_Z63_TONE_SET) {
        /* A tone/file-type write must not race the Port's own
         * snapshot/restore paths before the application is live. */
        FxZ63PortState *port = fx_z63_port_state();
        if (!port || !atomic_load_explicit(&port->app_ready, memory_order_acquire))
            return FX_CAPABILITY;
        if (kv[0] == FX_Z63_TONE_KEY_NLOG_NR_LEVEL && fx_z63_item51_record_busy())
            return FX_BUSY;
        int index = tone_index(kv[0]);
        if (index < 0)
            return FX_CAPABILITY;
        uint32_t idle = 0u;
        if (!atomic_compare_exchange_strong_explicit(
                &tone_lock, &idle, 1u, memory_order_acquire, memory_order_relaxed))
            return FX_BUSY;
        FxResult result = FX_OK;
        if (fx_z63_video_native_set(kv[0], kv[1]) != 1u)
            result = FX_IO;
        else {
            uint32_t gen = tone_generation_get((uint32_t)index);
            if (gen != UINT32_MAX)
                atomic_store_explicit(&tone_generation[index], gen + 1u,
                                      memory_order_release);
        }
        atomic_store_explicit(&tone_lock, 0u, memory_order_release);
        if (result != FX_OK)
            return result;
        a->bytes = 0u;
        return FX_OK;
    }
    return FX_ARGUMENT;
}

FxResult z63_svc_video_tone_resource(uint32_t op, FxPlatformOwner *owner,
                                     uint64_t token, const FxServiceRequest *q,
                                     FxServiceReply *a)
{
    (void)token;
    if (op == FX_RESOURCE_ATTACH) {
        FxZ63PortState *port = fx_z63_port_state();
        return port && fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
        return FX_OK;
    if (op != FX_RESOURCE_CALL || !owner || !q || !a || q->arg[3] ||
        q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    uint32_t subop = (uint32_t)q->arg[2];
    a->bytes = 0u;
    uint32_t key = 0u, value = 0u, expected = 0u;
    int use_cas = 0;
    if (subop == FX_Z63_VIDEO_TONE_GET || subop == FX_Z63_VIDEO_TONE_SET) {
        if (q->bytes != (uint32_t)sizeof(FxZ63VideoToneRequest))
            return FX_ARGUMENT;
        FxZ63VideoToneRequest request;
        memcpy(&request, q->data, sizeof(request));
        key = request.key;
        value = request.value;
        if (subop == FX_Z63_VIDEO_TONE_GET && value != 0u)
            return FX_ARGUMENT;
    } else if (subop == FX_Z63_VIDEO_TONE_CAS) {
        if (q->bytes != (uint32_t)sizeof(FxZ63VideoToneCas))
            return FX_ARGUMENT;
        FxZ63VideoToneCas request;
        memcpy(&request, q->data, sizeof(request));
        if (request.reserved)
            return FX_ARGUMENT;
        key = request.key;
        value = request.value;
        expected = request.expected_generation;
        use_cas = 1;
    } else {
        return FX_ARGUMENT;
    }
    FxZ63VideoToneState state;
    memset(&state, 0, sizeof(state));
    FxResult result;
    if (subop == FX_Z63_VIDEO_TONE_GET) {
        result = z63_svc_tone_state(key, &state.value, &state.generation);
    } else {
        result = z63_svc_tone_apply(key, value, expected, use_cas,
                                    &state.generation);
        if (result == FX_OK) {
            uint32_t gen = 0u;
            FxResult read = z63_svc_tone_state(key, &state.value, &gen);
            if (read != FX_OK || state.value != value)
                result = read != FX_OK ? read : FX_INTEGRITY;
            else
                state.generation = gen;
        }
    }
    if (result == FX_OK) {
        memcpy(a->data, &state, sizeof(state));
        a->bytes = (uint32_t)sizeof(state);
    }
    return result;
}
