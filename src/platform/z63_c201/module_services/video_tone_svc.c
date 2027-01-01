/* camera.video.tone v1 (+ z63.tone v1 compatibility) PIE-safe module service
 * for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 (sdk_services/z63_tone.c). */
#include "services.h"
#include "color_observe.h"
#include "video_color_addrs.h"
#include "port_video_color.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint32_t vc_native_get(uint32_t key, uint32_t *value)
{
    return ((uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_VC_VIDEO_GET)(key, value);
}
static uint32_t vc_native_set(uint32_t key, uint32_t value)
{
    return ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_VC_VIDEO_SET)(key, value);
}
#else
extern uint32_t fx_z63_vc_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_vc_native_set(uint32_t key, uint32_t value);
static uint32_t vc_native_get(uint32_t key, uint32_t *value)
{
    return fx_z63_vc_native_get(key, value);
}
static uint32_t vc_native_set(uint32_t key, uint32_t value)
{
    return fx_z63_vc_native_set(key, value);
}
#endif

static const uint32_t k_tone_keys[Z63_TONE_KEY_COUNT] = {
    FX_Z63_TONE_KEY_FILE_TYPE,
    FX_Z63_TONE_KEY_TONE_PRORES,
    FX_Z63_TONE_KEY_TONE_H265,
    FX_Z63_TONE_KEY_VIEW_ASSIST,
    FX_Z63_TONE_KEY_MONITOR_VOLUME,
    FX_Z63_TONE_KEY_NRAW_QUALITY,
    FX_Z63_TONE_KEY_PHOTO_CONTEXT,
    FX_Z63_TONE_KEY_PHOTO_TONE,
};

static _Atomic uint32_t s_tone_gen[Z63_TONE_KEY_COUNT];
static _Atomic uint32_t s_tone_lock;

static int tone_index(uint32_t key)
{
    for (uint32_t i = 0u; i < Z63_TONE_KEY_COUNT; ++i) {
        if (k_tone_keys[i] == key)
            return (int)i;
    }
    return -1;
}

int fx_z63_tone_key_allowed(uint32_t key)
{
    return tone_index(key) >= 0;
}

static uint32_t tone_gen_get(uint32_t index)
{
    uint32_t gen = atomic_load_explicit(&s_tone_gen[index], memory_order_acquire);
    if (gen == 0u) {
        uint32_t zero = 0u, one = 1u;
        if (atomic_compare_exchange_strong_explicit(
                &s_tone_gen[index], &zero, one,
                memory_order_acq_rel, memory_order_acquire))
            gen = one;
        else
            gen = zero ? zero : 1u;
    }
    return gen;
}

FxResult fx_z63_tone_state(uint32_t key, uint32_t *value, uint32_t *generation)
{
    const int index = tone_index(key);
    if (index < 0)
        return FX_CAPABILITY;
    if (!value)
        return FX_ARGUMENT;
    uint32_t observed = 0u;
    if (vc_native_get(key, &observed) != 1u)
        return FX_IO;
    /* The display hook can stop firing once native View Assist is off.
     * Keep the report current using the verified native setting as well. */
    if (key == FX_Z63_TONE_KEY_VIEW_ASSIST) {
        CO_SET(CO_VA_NATIVE, 512u | (observed & 255u));
        if (observed != 1u)
            CO_SET(CO_VA_HASH, 0u);
    }
    *value = observed;
    if (generation)
        *generation = tone_gen_get((uint32_t)index);
    return FX_OK;
}

FxResult fx_z63_tone_apply(uint32_t key, uint32_t value,
                           uint32_t expected_generation, int use_cas,
                           uint32_t *generation_out)
{
    const int index = tone_index(key);
    if (index < 0)
        return FX_CAPABILITY;
    if (!fx_z63_service_master_allowed())
        return FX_INTERRUPTED;
    uint32_t idle = 0u;
    if (!atomic_compare_exchange_strong_explicit(
            &s_tone_lock, &idle, 1u,
            memory_order_acquire, memory_order_relaxed))
        return FX_BUSY;

    FxResult result = FX_OK;
    uint32_t gen = tone_gen_get((uint32_t)index);
    uint32_t old = 0u;
    if (use_cas && expected_generation != gen) {
        result = FX_STALE;
        goto done;
    }
    if (gen == UINT32_MAX) {
        result = FX_BUDGET;
        goto done;
    }
    if (vc_native_get(key, &old) != 1u) {
        result = FX_IO;
        goto done;
    }
    if (vc_native_set(key, value) != 1u) {
        result = FX_IO;
        goto done;
    }
    uint32_t observed = 0u;
    if (vc_native_get(key, &observed) != 1u || observed != value) {
        if (observed != old)
            (void)vc_native_set(key, old);
        result = FX_INTEGRITY;
        goto done;
    }
    gen += 1u;
    atomic_store_explicit(&s_tone_gen[index], gen, memory_order_release);
    if (generation_out)
        *generation_out = gen;
done:
    atomic_store_explicit(&s_tone_lock, 0u, memory_order_release);
    return result;
}

FxResult fx_z63_tone_compat_call(uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (!q || !a || q->bytes != 8u)
        return FX_ARGUMENT;
    uint32_t kv[2];
    memcpy(kv, q->data, sizeof(kv));
    if (!fx_z63_tone_key_allowed(kv[0]))
        return FX_CAPABILITY;
    a->bytes = 0u;
    if (op == FX_Z63_TONE_GET) {
        if (kv[1])
            return FX_ARGUMENT;
        uint32_t value = 0u;
        if (vc_native_get(kv[0], &value) != 1u)
            return FX_IO;
        memcpy(a->data, &value, sizeof(value));
        a->bytes = (uint32_t)sizeof(value);
        return FX_OK;
    }
    if (op == FX_Z63_TONE_SET) {
        if (!fx_z63_service_master_allowed())
            return FX_INTERRUPTED;
        const int index = tone_index(kv[0]);
        if (index < 0)
            return FX_CAPABILITY;
        uint32_t idle = 0u;
        if (!atomic_compare_exchange_strong_explicit(
                &s_tone_lock, &idle, 1u,
                memory_order_acquire, memory_order_relaxed))
            return FX_BUSY;
        FxResult result = FX_OK;
        if (vc_native_set(kv[0], kv[1]) != 1u) {
            result = FX_IO;
        } else {
            const uint32_t gen = tone_gen_get((uint32_t)index);
            if (gen != UINT32_MAX)
                atomic_store_explicit(&s_tone_gen[index], gen + 1u, memory_order_release);
        }
        atomic_store_explicit(&s_tone_lock, 0u, memory_order_release);
        return result;
    }
    return FX_ARGUMENT;
}

static FxResult video_tone_call(FxPlatformOwner *owner, uint32_t op,
                                const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a)
        return FX_ARGUMENT;
    a->bytes = 0u;
    uint32_t key = 0u, value = 0u, expected = 0u;
    int use_cas = 0;

    if (op == FX_Z63_VIDEO_TONE_GET || op == FX_Z63_VIDEO_TONE_SET) {
        if (q->bytes != (uint32_t)sizeof(FxZ63VideoToneRequest))
            return FX_ARGUMENT;
        FxZ63VideoToneRequest req;
        memcpy(&req, q->data, sizeof(req));
        key = req.key;
        value = req.value;
        if (op == FX_Z63_VIDEO_TONE_GET && value != 0u)
            return FX_ARGUMENT;
    } else if (op == FX_Z63_VIDEO_TONE_CAS) {
        if (q->bytes != (uint32_t)sizeof(FxZ63VideoToneCas))
            return FX_ARGUMENT;
        FxZ63VideoToneCas req;
        memcpy(&req, q->data, sizeof(req));
        if (req.reserved)
            return FX_ARGUMENT;
        key = req.key;
        value = req.value;
        expected = req.expected_generation;
        use_cas = 1;
    } else {
        return FX_ARGUMENT;
    }

    FxZ63VideoToneState state;
    memset(&state, 0, sizeof(state));
    FxResult result;
    if (op == FX_Z63_VIDEO_TONE_GET) {
        result = fx_z63_tone_state(key, &state.value, &state.generation);
    } else {
        result = fx_z63_tone_apply(key, value, expected, use_cas, &state.generation);
        if (result == FX_OK) {
            uint32_t gen = 0u;
            const FxResult rd = fx_z63_tone_state(key, &state.value, &gen);
            if (rd != FX_OK || state.value != value)
                result = rd != FX_OK ? rd : FX_INTEGRITY;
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

static void video_tone_stop(void)
{
    /* No latched native override is held by camera.video.tone itself. */
}

void fx_z63_video_tone_reset(void)
{
    atomic_store_explicit(&s_tone_lock, 0u, memory_order_release);
    for (uint32_t i = 0u; i < Z63_TONE_KEY_COUNT; ++i)
        atomic_store_explicit(&s_tone_gen[i], 0u, memory_order_release);
}

const FxZ63ModuleService fx_z63_video_tone_service = {
    .call = video_tone_call,
    .stop = video_tone_stop,
};
