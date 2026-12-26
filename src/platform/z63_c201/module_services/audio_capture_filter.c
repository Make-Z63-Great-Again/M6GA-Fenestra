/* camera.audio.capture_filter v1 on Z6III C2.01 (PIE-safe module_service).
 *
 * In-place Q2.30 biquad cascade on the stock 48 kHz stereo capture block.
 * The plugin owns the coefficients, switch and menu; this service keeps the
 * exclusive lease, seqlock-published coefficients, and fixed-point arithmetic.
 *
 * Runs synchronously in the stock audio-control task: no allocation, no lock,
 * no I/O, bounded by Z63_ACF_BLOCK_BYTES_MAX. Compiled with -mgeneral-regs-only
 * (__int128 is pure integer arithmetic). */
#include "services.h"
#include "firmware.h"
#include "audio_capture_filter_addrs.h"
#include "port_audio_capture_filter.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>

#define AF_FRAC 30
#define AF_ONE (INT64_C(1) << AF_FRAC)
#define AF_CHANNELS 2u
#define AF_WORDS (sizeof(AudioFilterSet) / sizeof(uint32_t))

typedef struct {
    int64_t x1, x2, y1, y2, rest;
} AfState;

static struct {
    _Atomic uint32_t lock, sequence, bound, revision, feature_on;
    _Atomic uint64_t lease;
    uint32_t owner, generation;
    _Atomic uint32_t words[AF_WORDS];
    _Atomic uint32_t blocks, filtered, refused;
} af = {
    .feature_on = 1u,
};

/* Only the stock audio-control task touches these two. */
static AfState af_state[AF_CHANNELS][AUDIO_FILTER_MAX_STAGES];
static uint32_t af_running;

void fx_z63_audio_filter_set_enabled(int enabled)
{
    atomic_store_explicit(&af.feature_on, enabled ? 1u : 0u, memory_order_release);
}

static int af_take(void)
{
    for (uint32_t tries = 0u; tries < 200000u; ++tries) {
        if (!atomic_exchange_explicit(&af.lock, 1u, memory_order_acquire))
            return 1;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 0;
}

static void af_give(void)
{
    atomic_store_explicit(&af.lock, 0u, memory_order_release);
}

static void af_publish(const AudioFilterSet *set)
{
    uint32_t raw[AF_WORDS];
    memset(raw, 0, sizeof(raw));
    if (set)
        memcpy(raw, set, sizeof(raw));
    const uint32_t next = (atomic_load_explicit(&af.sequence, memory_order_relaxed) + 2u) & ~1u;
    atomic_store_explicit(&af.sequence, next - 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    for (uint32_t i = 0u; i < AF_WORDS; ++i)
        atomic_store_explicit(&af.words[i], raw[i], memory_order_relaxed);
    atomic_store_explicit(&af.sequence, next, memory_order_release);
}

/* One consistent snapshot, or nothing: a block is never filtered with a mix. */
static int af_snapshot(AudioFilterSet *out, uint32_t *sequence)
{
    uint32_t raw[AF_WORDS];
    const uint32_t seq = atomic_load_explicit(&af.sequence, memory_order_acquire);
    if (seq & 1u)
        return 0;
    for (uint32_t i = 0u; i < AF_WORDS; ++i)
        raw[i] = atomic_load_explicit(&af.words[i], memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&af.sequence, memory_order_relaxed) != seq)
        return 0;
    memcpy(out, raw, sizeof(raw));
    *sequence = seq;
    return 1;
}

static int af_allowed(void)
{
    return fx_z63_service_master_allowed() &&
           atomic_load_explicit(&af.feature_on, memory_order_acquire) != 0u;
}

/* Refuse any stage with a pole on or outside the unit circle. */
static int af_valid(const AudioFilterSet *set)
{
    if (set->active > 1u || set->reserved != 0u || set->stages > AUDIO_FILTER_MAX_STAGES ||
        (set->active && !set->stages))
        return 0;
    for (uint32_t s = 0u; s < set->stages; ++s) {
        const int64_t a1 = set->coefficients[s][3];
        const int64_t a2 = set->coefficients[s][4];
        if (a2 >= AF_ONE || a2 <= -AF_ONE || a1 >= AF_ONE + a2 || -a1 >= AF_ONE + a2)
            return 0;
    }
    return 1;
}

static int64_t af_stage(const int32_t *c, AfState *st, int64_t x)
{
    /* 128-bit accumulator: full-scale 32-bit PCM overflows int64_t here. */
    const __int128 sum = (__int128)c[0] * x + (__int128)c[1] * st->x1 + (__int128)c[2] * st->x2
                       - (__int128)c[3] * st->y1 - (__int128)c[4] * st->y2 + st->rest;
    const int64_t y = (int64_t)(sum >> AF_FRAC);
    /* Carry the fractional remainder: truncation becomes a DC offset in low-cut. */
    st->rest = (int64_t)(sum & (AF_ONE - 1));
    st->x2 = st->x1;
    st->x1 = x;
    st->y2 = st->y1;
    st->y1 = y;
    return y;
}

static void af_filter(const AudioFilterSet *set, int32_t *pcm, uint32_t frames)
{
    for (uint32_t i = 0u; i < frames; ++i) {
        for (uint32_t ch = 0u; ch < AF_CHANNELS; ++ch) {
            int64_t x = pcm[i * AF_CHANNELS + ch];
            for (uint32_t s = 0u; s < set->stages; ++s)
                x = af_stage(set->coefficients[s], &af_state[ch][s], x);
            pcm[i * AF_CHANNELS + ch] = x > INT32_MAX ? INT32_MAX
                                      : x < INT32_MIN ? INT32_MIN
                                      : (int32_t)x;
        }
    }
}

void fx_z63_audio_filter_block(uint64_t message)
{
    AudioFilterSet set;
    uint32_t sequence = 0u;
    atomic_fetch_add_explicit(&af.blocks, 1u, memory_order_relaxed);
    if (!atomic_load_explicit(&af.bound, memory_order_acquire) || !af_allowed() ||
        !af_snapshot(&set, &sequence) || !set.active) {
        af_running = 0u;
        return;
    }
    /* Stock payload: { uint32_t index; uint32_t pad; uint64_t block; uint32_t bytes; } */
    const volatile uint8_t *msg_p = message ? fw_view(message + Z63_ACF_MSG_PAYLOAD_OFF, 8u) : 0;
    const uint64_t payload = msg_p ? *(const volatile uint64_t *)(const volatile void *)msg_p : 0u;
    const volatile uint8_t *pay_p = payload ? fw_view(payload + Z63_ACF_PAYLOAD_BLK_OFF, 12u) : 0;
    const uint64_t block = pay_p ? *(const volatile uint64_t *)(const volatile void *)pay_p : 0u;
    const uint32_t bytes = pay_p ? *(const volatile uint32_t *)(const volatile void *)(pay_p + (Z63_ACF_PAYLOAD_LEN_OFF - Z63_ACF_PAYLOAD_BLK_OFF)) : 0u;
    if (!block || (block & 3u) || !bytes || bytes > Z63_ACF_BLOCK_BYTES_MAX || (bytes & 7u) ||
        !fw_writable(block, bytes)) {
        atomic_fetch_add_explicit(&af.refused, 1u, memory_order_relaxed);
        af_running = 0u;
        return;
    }
    if (af_running != sequence) {
        memset(af_state, 0, sizeof(af_state));
        af_running = sequence;
    }
    af_filter(&set, (int32_t *)(uintptr_t)block, bytes / 8u);
    fw_flush(block, bytes);
    atomic_fetch_add_explicit(&af.filtered, 1u, memory_order_relaxed);
}

static FxResult af_call(FxPlatformOwner *owner, uint32_t command,
                        const FxServiceRequest *request, FxServiceReply *reply)
{
    (void)owner;
    if (!request || !reply)
        return FX_ARGUMENT;
    const uint32_t revision = atomic_load_explicit(&af.revision, memory_order_relaxed);
    if (command == AUDIO_FILTER_STATUS) {
        if (request->bytes)
            return FX_ARGUMENT;
        const AudioFilterStatus status = {
            .revision = revision,
            .active = atomic_load_explicit(&af.words[1], memory_order_relaxed),
            .writable = af_allowed() ? 1u : 0u,
            .blocks = atomic_load_explicit(&af.blocks, memory_order_relaxed),
            .filtered = atomic_load_explicit(&af.filtered, memory_order_relaxed),
            .refused = atomic_load_explicit(&af.refused, memory_order_relaxed),
        };
        memcpy(reply->data, &status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
        return FX_OK;
    }
    if (command == AUDIO_FILTER_CLEAR) {
        if (request->bytes)
            return FX_ARGUMENT;
        af_publish(0);
        atomic_store_explicit(&af.revision, revision + 1u, memory_order_relaxed);
        return FX_OK;
    }
    if (command != AUDIO_FILTER_SET || request->bytes != sizeof(AudioFilterSet))
        return FX_ARGUMENT;
    AudioFilterSet set;
    memcpy(&set, request->data, sizeof(set));
    if (!af_allowed())
        return FX_INTERRUPTED;
    if (set.revision != revision)
        return FX_STALE;
    if (!af_valid(&set))
        return FX_ARGUMENT;
    af_publish(&set);
    atomic_store_explicit(&af.revision, revision + 1u, memory_order_relaxed);
    return FX_OK;
}

static void af_stop(void)
{
    if (!af_take())
        return;
    atomic_store_explicit(&af.bound, 0u, memory_order_release);
    af_publish(0);
    atomic_store_explicit(&af.lease, 0u, memory_order_relaxed);
    af_give();
}

static FxResult af_shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                          const FxServiceRequest *request, FxServiceReply *reply)
{
    if (!owner || !token)
        return FX_ARGUMENT;
    if (!af_take())
        return FX_BUSY;
    FxResult result = FX_OK;
    const int mine = atomic_load_explicit(&af.bound, memory_order_relaxed) != 0u &&
                     atomic_load_explicit(&af.lease, memory_order_relaxed) == token &&
                     af.owner == owner->owner && af.generation == owner->generation;
    if (op == FX_RESOURCE_ATTACH) {
        if (!(owner->capabilities & FX_SDK_BINDING)) {
            result = FX_CAPABILITY;
        } else if (atomic_load_explicit(&af.bound, memory_order_relaxed) != 0u) {
            result = FX_BUSY;
        } else {
            af_publish(0);
            af.owner = owner->owner;
            af.generation = owner->generation;
            atomic_store_explicit(&af.revision, 1u, memory_order_relaxed);
            atomic_store_explicit(&af.lease, token, memory_order_relaxed);
            atomic_store_explicit(&af.bound, 1u, memory_order_release);
        }
    } else if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (mine) {
            atomic_store_explicit(&af.bound, 0u, memory_order_release);
            af_publish(0);
            atomic_store_explicit(&af.lease, 0u, memory_order_relaxed);
        }
    } else if (op != FX_RESOURCE_CALL || !request || !reply) {
        result = FX_ARGUMENT;
    } else {
        result = mine ? af_call(owner, (uint32_t)request->arg[2], request, reply) : FX_STALE;
    }
    af_give();
    return result;
}

const FxZ63ModuleService fx_z63_audio_capture_filter_service = {
    .call = af_call,
    .stop = af_stop,
    .shared = af_shared,
};
