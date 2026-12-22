/* camera.audio.capture_filter: in-place biquad cascade on the stock 48 kHz
 * capture block. The plugin owns the coefficients, the switch and the menu;
 * this file keeps the lease, the published coefficients and the arithmetic.
 *
 * The filter runs synchronously in the stock audio-control task: no
 * allocation, no lock, no I/O, bounded by the block size. */
#include "audio_capture_filter.h"

#include "fenestra_memory.h"
#include "item51.h"
#include "port.h"

#include <stdatomic.h>
#include <stddef.h>

#define AF_FRAC 30
#define AF_ONE (INT64_C(1) << AF_FRAC)
#define AF_CHANNELS 2u
#define AF_WORDS (sizeof(FxZ63AudioFilterSet) / sizeof(uint32_t))

typedef struct {
    int64_t x1, x2, y1, y2, rest;
} AfState;

static struct {
    _Atomic uint32_t lock, sequence, bound, revision;
    _Atomic uint64_t lease;
    uint32_t owner, generation;
    _Atomic uint32_t words[AF_WORDS];
    _Atomic uint32_t blocks, filtered, refused;
} af;
/* Only the audio-control task touches these two. */
static AfState af_state[AF_CHANNELS][FX_Z63_AUDIO_FILTER_STAGES];
static uint32_t af_running;

extern int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id);

static int af_take(void)
{
    for (uint32_t tries = 0u; tries < 200000u; ++tries) {
        if (!atomic_exchange_explicit(&af.lock, 1u, memory_order_acquire)) return 1;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 0;
}

static void af_give(void) { atomic_store_explicit(&af.lock, 0u, memory_order_release); }

static void af_publish(const FxZ63AudioFilterSet *set)
{
    uint32_t raw[AF_WORDS];
    memset(raw, 0, sizeof(raw));
    if (set) memcpy(raw, set, sizeof(raw));
    const uint32_t next = (atomic_load_explicit(&af.sequence, memory_order_relaxed) + 2u) & ~1u;
    atomic_store_explicit(&af.sequence, next - 1u, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    for (uint32_t i = 0u; i < AF_WORDS; ++i)
        atomic_store_explicit(&af.words[i], raw[i], memory_order_relaxed);
    atomic_store_explicit(&af.sequence, next, memory_order_release);
}

/* One consistent copy, or nothing: a block is never filtered with a mix. */
static int af_snapshot(FxZ63AudioFilterSet *out, uint32_t *sequence)
{
    uint32_t raw[AF_WORDS];
    const uint32_t seq = atomic_load_explicit(&af.sequence, memory_order_acquire);
    if (seq & 1u) return 0;
    for (uint32_t i = 0u; i < AF_WORDS; ++i)
        raw[i] = atomic_load_explicit(&af.words[i], memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    if (atomic_load_explicit(&af.sequence, memory_order_relaxed) != seq) return 0;
    memcpy(out, raw, sizeof(raw));
    *sequence = seq;
    return 1;
}

static int af_allowed(const FxZ63PortState *port)
{
    return port && atomic_load_explicit(&port->app_ready, memory_order_acquire) &&
        fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_AUDIO_FILTER_FEATURE);
}

/* Refuse any stage with a pole on or outside the unit circle. */
static int af_valid(const FxZ63AudioFilterSet *set)
{
    if (set->active > 1u || set->reserved || set->stages > FX_Z63_AUDIO_FILTER_STAGES ||
        (set->active && !set->stages))
        return 0;
    for (uint32_t s = 0u; s < set->stages; ++s) {
        const int64_t a1 = set->coefficients[s][3], a2 = set->coefficients[s][4];
        if (a2 >= AF_ONE || a2 <= -AF_ONE || a1 >= AF_ONE + a2 || -a1 >= AF_ONE + a2) return 0;
    }
    return 1;
}

static int64_t af_stage(const int32_t *c, AfState *st, int64_t x)
{
    /* 128 bits: a full-scale 32-bit word overflows a 64-bit sum here. */
    const __int128 sum = (__int128)c[0] * x + (__int128)c[1] * st->x1 + (__int128)c[2] * st->x2
                       - (__int128)c[3] * st->y1 - (__int128)c[4] * st->y2 + st->rest;
    const int64_t y = (int64_t)(sum >> AF_FRAC);
    /* Carry the fraction: plain truncation becomes a DC offset in the low cut. */
    st->rest = (int64_t)(sum & (AF_ONE - 1));
    st->x2 = st->x1; st->x1 = x;
    st->y2 = st->y1; st->y1 = y;
    return y;
}

static void af_filter(const FxZ63AudioFilterSet *set, int32_t *pcm, uint32_t frames)
{
    for (uint32_t i = 0u; i < frames; ++i)
        for (uint32_t ch = 0u; ch < AF_CHANNELS; ++ch) {
            int64_t x = pcm[i * AF_CHANNELS + ch];
            for (uint32_t s = 0u; s < set->stages; ++s)
                x = af_stage(set->coefficients[s], &af_state[ch][s], x);
            pcm[i * AF_CHANNELS + ch] = x > INT32_MAX ? INT32_MAX : x < INT32_MIN ? INT32_MIN : (int32_t)x;
        }
}

static void af_clean(uint64_t at, uint32_t bytes)
{
#if defined(__aarch64__) && !defined(FX_Z63_AUDIO_FILTER_HOST)
    for (uint64_t p = at & ~UINT64_C(63); p < at + bytes; p += 64u)
        __asm__ volatile("dc cvac,%0" :: "r"(p) : "memory");
    __asm__ volatile("dsb sy" ::: "memory");
#else
    (void)at; (void)bytes;
#endif
}

void fx_z63_audio_filter_block(uint64_t message)
{
    FxZ63AudioFilterSet set;
    uint32_t sequence = 0u;
    atomic_fetch_add_explicit(&af.blocks, 1u, memory_order_relaxed);
    if (!atomic_load_explicit(&af.bound, memory_order_acquire) || !af_allowed(fx_z63_port_state()) ||
        !af_snapshot(&set, &sequence) || !set.active) {
        af_running = 0u;
        return;
    }
    /* Stock payload: { u32 index; void *block; u32 bytes; } */
    const uint64_t payload = message ? *(const uint64_t *)(uintptr_t)(message + 0x28u) : 0u;
    const uint64_t block = payload ? *(const uint64_t *)(uintptr_t)(payload + 8u) : 0u;
    const uint32_t bytes = payload ? *(const uint32_t *)(uintptr_t)(payload + 16u) : 0u;
    if (!block || (block & 3u) || !bytes || bytes > FX_Z63_AUDIO_FILTER_BLOCK_BYTES || (bytes & 7u)) {
        atomic_fetch_add_explicit(&af.refused, 1u, memory_order_relaxed);
        af_running = 0u;
        return;
    }
    if (af_running != sequence) {
        memset(af_state, 0, sizeof(af_state));
        af_running = sequence;
    }
    af_filter(&set, (int32_t *)(uintptr_t)block, bytes / 8u);
    af_clean(block, bytes);
    atomic_fetch_add_explicit(&af.filtered, 1u, memory_order_relaxed);
}

static FxResult af_call(const FxServiceRequest *request, FxServiceReply *reply)
{
    const uint32_t command = (uint32_t)request->arg[2];
    const uint32_t revision = atomic_load_explicit(&af.revision, memory_order_relaxed);
    if (command == FX_Z63_AUDIO_FILTER_STATUS) {
        if (request->bytes) return FX_ARGUMENT;
        const FxZ63AudioFilterStatus status = {
            .revision = revision,
            .active = atomic_load_explicit(&af.words[1], memory_order_relaxed),
            .writable = af_allowed(fx_z63_port_state()) ? 1u : 0u,
            .blocks = atomic_load_explicit(&af.blocks, memory_order_relaxed),
            .filtered = atomic_load_explicit(&af.filtered, memory_order_relaxed),
            .refused = atomic_load_explicit(&af.refused, memory_order_relaxed),
        };
        memcpy(reply->data, &status, sizeof(status));
        reply->bytes = (uint32_t)sizeof(status);
        return FX_OK;
    }
    if (command == FX_Z63_AUDIO_FILTER_CLEAR) {
        if (request->bytes) return FX_ARGUMENT;
        af_publish(0);
        atomic_store_explicit(&af.revision, revision + 1u, memory_order_relaxed);
        return FX_OK;
    }
    if (command != FX_Z63_AUDIO_FILTER_SET || request->bytes != sizeof(FxZ63AudioFilterSet)) return FX_ARGUMENT;
    FxZ63AudioFilterSet set;
    memcpy(&set, request->data, sizeof(set));
    if (!af_allowed(fx_z63_port_state())) return FX_INTERRUPTED;
    if (set.revision != revision) return FX_STALE;
    if (!af_valid(&set)) return FX_ARGUMENT;
    af_publish(&set);
    atomic_store_explicit(&af.revision, revision + 1u, memory_order_relaxed);
    return FX_OK;
}

FxResult fx_z63_audio_filter_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                      uint64_t *cookie, const FxServiceRequest *request,
                                      FxServiceReply *reply)
{
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (!af_take()) return FX_BUSY;
    FxResult result = FX_OK;
    const int mine = atomic_load_explicit(&af.bound, memory_order_relaxed) &&
        atomic_load_explicit(&af.lease, memory_order_relaxed) == token && *cookie == token &&
        af.owner == owner->owner && af.generation == owner->generation;
    if (op == FX_RESOURCE_ATTACH) {
        if (!(owner->capabilities & FX_SDK_BINDING)) result = FX_CAPABILITY;
        else if (*cookie || atomic_load_explicit(&af.bound, memory_order_relaxed)) result = FX_BUSY;
        else {
            af_publish(0);
            af.owner = owner->owner;
            af.generation = owner->generation;
            atomic_store_explicit(&af.revision, 1u, memory_order_relaxed);
            atomic_store_explicit(&af.lease, token, memory_order_relaxed);
            atomic_store_explicit(&af.bound, 1u, memory_order_release);
            *cookie = token;
        }
    } else if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (mine) {
            atomic_store_explicit(&af.bound, 0u, memory_order_release);
            af_publish(0);
            atomic_store_explicit(&af.lease, 0u, memory_order_relaxed);
            *cookie = 0u;
        }
    } else if (op != FX_RESOURCE_CALL || !request || !reply) {
        result = FX_ARGUMENT;
    } else {
        result = mine ? af_call(request, reply) : FX_STALE;
    }
    af_give();
    return result;
}
