/* The behaviour is specified in docs/SPEC.md and docs/SPEC_MODES.md of the shutter plugin; the modes WAVS_AFTER_GAP,
 * WAVS_AT_ONCE, WAVS_STOCK_LENGTH are its modes 4, 3 and 1. */
#include "shutter_sound.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

enum { MAX_CLIP = FX_SHUTTER_BYTES, CAP = FX_SHUTTER_CAP, RATE = 192000u, FIRST = FX_SHUTTER_FIRST, SECOND = FX_SHUTTER_SECOND, WHOLE = FX_SHUTTER_WHOLE };   /* RATE: bytes a second */

_Atomic uint32_t fx_shutter_split_single;

static struct {
    _Atomic uint32_t on;                       /* play mode + 1; 0: the camera's own sound */
    uint8_t *pcm;                              /* CAP bytes for the sound DMA, kept until power off */
    uint32_t bytes, armed, requests, replaced, left;
    uint64_t started;
} s;

/* how much of the sound has been played by now, in whole frames; s.bytes: it is over */
static uint32_t played(void)
{
    if (!s.started) return s.bytes;
    const uint64_t rate = fx_shutter_sound_tick_rate(), gone = fx_shutter_sound_ticks() - s.started;
    if (gone / rate >= CAP / RATE + 1u) return s.bytes;
    const uint64_t at = gone * RATE / rate;
    return at >= s.bytes ? s.bytes : (uint32_t)at & ~3u;
}

void fx_shutter_sound_asked(uint32_t piece, int new_frame)
{
    const uint32_t on = atomic_load_explicit(&s.on, memory_order_acquire);
    if (!on) return;
    s.armed = piece == FIRST || piece == SECOND ? piece : WHOLE;
    ++s.requests;
    if (new_frame && s.armed == WHOLE && on != WAVS_STOCK_LENGTH + 1u && played() < s.bytes) fx_shutter_sound_cut();
}

int fx_shutter_sound_output(const uint8_t **samples, uint64_t *bytes)
{
    const uint32_t on = atomic_load_explicit(&s.on, memory_order_acquire), armed = s.armed;
    if (!armed) return 0;
    s.armed = 0u;
    if (!on) return 0;
    const uint32_t mode = on - 1u, phase = armed != WHOLE ? armed : mode == WAVS_AFTER_GAP ? SECOND : FIRST;
    const uint64_t stock = *bytes;
    if (mode == WAVS_STOCK_LENGTH) {
        if (stock > CAP || phase * stock > CAP) { ++s.left; return 0; }
        *samples = s.pcm + (phase - 1u) * stock;
        ++s.replaced;
        return 1;
    }
    if (phase == (mode == WAVS_AFTER_GAP ? SECOND : FIRST)) {
        s.started = fx_shutter_sound_ticks();
        *samples = s.pcm; *bytes = s.bytes;
        ++s.replaced;
        return 1;
    }
    if (mode == WAVS_AT_ONCE) {                                     /* the second piece: go on from where it is */
        const uint32_t from = played(), rest = (s.bytes - from) & ~7u;
        if (rest) { *samples = s.pcm + from; *bytes = rest; ++s.replaced; return 1; }
    }
    if (s.bytes + stock > CAP) { ++s.left; return 0; }              /* silence: the end of the buffer is always zero */
    *samples = s.pcm + CAP - stock;
    ++s.replaced;
    return 1;
}

static FxResult publish(FxPlatformOwner *owner, const FxServiceRequest *q)
{
    FxZ63WavPublish p;
    if (q->bytes != sizeof(p)) return FX_ARGUMENT;
    memcpy(&p, q->data, sizeof(p));
    if (p.preset != 1u || p.sample_rate_hz != 48000u || p.channels != 2u || p.bytes_per_frame != 4u || !p.frame_count ||
        p.pcm_bytes > MAX_CLIP || (p.pcm_bytes & 7u) || (uint64_t)p.frame_count * 4u != p.pcm_bytes || p.reserved > WAVS_STOCK_LENGTH) return FX_ARGUMENT;
    if (fx_shutter_sound_place()) return FX_STATE;
    if (!s.pcm && !(s.pcm = fx_shutter_sound_memory(CAP))) return FX_BUDGET;
    atomic_store_explicit(&fx_shutter_split_single, 0u, memory_order_release);
    atomic_store_explicit(&s.on, 0u, memory_order_seq_cst);
    const FxResult e = fx_platform_module_transfer(owner, p.module_address, s.pcm, p.pcm_bytes, 0u);
    if (e != FX_OK) return e;
    memset(s.pcm + p.pcm_bytes, 0, CAP - p.pcm_bytes);
    fx_shutter_sound_sync(s.pcm, CAP);
    s.bytes = p.pcm_bytes; s.started = 0u; s.armed = 0u;
    atomic_store_explicit(&s.on, p.reserved + 1u, memory_order_release);
    atomic_store_explicit(&fx_shutter_split_single, p.reserved == WAVS_AT_ONCE ? 1u : 0u, memory_order_release);
    return FX_OK;
}

FxResult fx_shutter_sound_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (op == FX_Z63_WAV_OP_PUBLISH) return publish(owner, q);
    if (op == FX_Z63_WAV_OP_NATIVE_SET_LIST) {
        if (q->bytes != sizeof(WavsNativeList)) return FX_ARGUMENT;
        WavsNativeList list;
        memcpy(&list, q->data, sizeof(list));
        if (list.count > WAVS_NATIVE_MAX || list.selected > list.count) return FX_ARGUMENT;
        for (uint32_t i = 0u; i < list.count; ++i) {
            if (list.names[i][WAVS_NAME_MAX - 1u] != '\0') return FX_ARGUMENT;
        }
        const int ok = fx_shutter_sound_native_set_list(&list);
        a->value[0] = (uint64_t)ok;
        return FX_OK;
    }
    if (q->bytes) return FX_ARGUMENT;
    if (op == FX_Z63_WAV_OP_CLEAR) { fx_shutter_sound_clear_active(); return FX_OK; }
    if (op == FX_Z63_WAV_OP_NATIVE_POLL) {
        WavsNativeEvent ev;
        memset(&ev, 0, sizeof(ev));
        fx_shutter_sound_native_poll(&ev);
        memcpy(a->data, &ev, sizeof(ev));
        a->bytes = (uint32_t)sizeof(ev);
        return FX_OK;
    }
    if (op == FX_Z63_WAV_OP_PREVIEW) {
        if (atomic_load_explicit(&s.on, memory_order_acquire) != 0u)
            fx_shutter_sound_preview();
        return FX_OK;
    }
    if (op != FX_Z63_WAV_OP_QUERY) return FX_ARGUMENT;
    const uint32_t on = atomic_load(&s.on);
    const WavsStatus reply = {.v1 = {.configured = 1u, .allowed = 1u, .selected = on != 0u, .active = on != 0u}, .reason = fx_shutter_sound_place(),
                              .play = on ? on - 1u : 0u, .requests = s.requests, .replaced = s.replaced, .left = s.left};
    memcpy(a->data, &reply, sizeof(reply));
    a->bytes = (uint32_t)sizeof(reply);
    return FX_OK;
}
void fx_shutter_sound_clear_active(void)
{
    atomic_store_explicit(&fx_shutter_split_single, 0u, memory_order_release);
    atomic_store_explicit(&s.on, 0u, memory_order_release);
}
void fx_shutter_sound_stop(void)
{
    fx_shutter_sound_clear_active();
    fx_shutter_sound_native_unhook();
}
