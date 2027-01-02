#include "../recording_state.h"
#include "record_sound.h"
#include "record_sound_dsp.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

enum { TAKES = 8u, LOOK = 2048u };
static const uint32_t cuts[RFX_CUTS] = {0u, 80u, 120u, 200u}, gains[RFX_GAINS] = {0u, 6u, 12u, 18u};
typedef struct { RecordTake t; uint64_t sum[4], samples; uint32_t used; } Take;
static Take take[TAKES];
static struct { RfxState s; uint64_t last; Take *t; uint32_t encoder, mode, bits, session; _Atomic uint32_t busy; } stream[FX_SOUND_RECORDERS];
static _Atomic uint32_t live, takes, refused, last_ms;      /* live: channel | cut << 4 | gain << 8, 0 off */

#include "../recording_state.h"
static uint32_t to_ms(uint64_t ticks);
#include "nf_stats.h"

static uint32_t to_ms(uint64_t ticks) { return (uint32_t)(ticks / (fx_record_sound_tick_rate() / 1000u)); }

static int32_t sample(const void *p, uint32_t i, int wide) { return wide ? ((const int32_t *)p)[i] : ((const int16_t *)p)[i]; }
static void note(Take *t, const void *p, uint32_t n, int wide)
{
    /* Only LOOK samples affect the mean. Once the header is populated, the
       remaining samples cannot affect it either. */
    const uint32_t limit = n < LOOK ? n : LOOK;
    uint32_t any = 0u;
    for (uint32_t i = 0u; i < limit; ++i) {
        const int32_t v = sample(p, i, wide);
        any |= (uint32_t)v;
        t->sum[i & 3u] += v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
    }
    t->samples += limit / 4u;
    if (t->t.head[0] || t->t.head[1] || t->t.head[2] || t->t.head[3]) return;
    for (uint32_t i = limit; !any && i < n; ++i) any = (uint32_t)sample(p, i, wide);
    if (any)
        for (uint32_t i = 0u; i < 8u && i < n; ++i) t->t.head[i] = sample(p, i, wide);
}

int fx_record_sound_wanted(void) { return (atomic_load_explicit(&live, memory_order_acquire) & NF_MASK) != 0u; }
void fx_record_sound_refuse(void) { atomic_store_explicit(&refused, 1u, memory_order_relaxed); }

void fx_record_sound_portion(const FxSoundPortion *portion)
{
    const uint32_t v = atomic_load_explicit(&live, memory_order_acquire), bytes = portion->bytes, w = portion->recorder - 1u;
    if (!(v & NF_MASK)) return;
    const int wide = portion->sample_bits == 32u;
    uint32_t bad = 0;
    if ((!wide && portion->sample_bits != 16u) || portion->channels != 2u || portion->rate_hz != 48000u ||
        w >= FX_SOUND_RECORDERS || (portion->encoder != FX_SOUND_AAC && portion->encoder != FX_SOUND_PCM))
        bad |= 1u << NF_FORMAT;
    if (!bytes) bad |= 1u << NF_ZERO;
    if (bytes > 0x30000u) bad |= 1u << NF_OVERSIZE;
    if (!portion->samples) bad |= 1u << NF_BUFFER;
    if ((uintptr_t)portion->samples & 3u) bad |= 1u << NF_ALIGN;
    if (bytes % (wide ? 8u : 4u)) bad |= 1u << NF_PARTIAL;
    if (bad) {
        fx_nf_reject(bytes, bad);
        return;
    }
    uint32_t none = 0u;
    if (!atomic_compare_exchange_strong(&stream[w].busy, &none, 1u)) { fx_nf_reject(bytes, 1u << NF_BUSY); return; }
    const uint64_t t0 = fx_record_sound_ticks(), rate = fx_record_sound_tick_rate();
    /* A late final portion can still arrive after session becomes zero. */
    NfStats *bank = nf_bank(nf_current);
    const uint32_t session = (v & NF_FLAG) ? bank->session : 0u;
    uint32_t started = 0u;
    if ((session && session != stream[w].session) || !stream[w].t || stream[w].mode != (v & ~(NF_FLAG-1u)) || stream[w].bits != portion->sample_bits || stream[w].encoder != portion->encoder || t0 - stream[w].last > rate) {   /* a new recording */
        started = 1u;
        atomic_store(&last_ms, to_ms(t0));
        const uint32_t i = atomic_fetch_add(&takes, 1u);
        Take *n = &take[i % TAKES];
        memset(n, 0, sizeof(*n));
        n->t.number = i + 1u; n->t.encoder = portion->encoder; n->t.recorder = portion->recorder;
        n->t.portion_bytes = bytes; n->t.sample_bits = portion->sample_bits;
        stream[w].mode = v & ~(NF_FLAG-1u);
        stream[w].session = session;
        stream[w].bits = portion->sample_bits;
        rfx_reset(&stream[w].s);
        stream[w].s.noise = !!(v & NF_FLAG);
        stream[w].t = n; stream[w].encoder = portion->encoder;
        atomic_store(&refused, 0u);
    }
    Take *t = stream[w].t;
    const RfxSet set = {v & 15u, v >> 4 & 15u, v >> 8 & 15u};
    void *p = portion->samples;
    fx_record_sound_sync(p, bytes);
    note(t, p, bytes / (wide ? 4u : 2u), wide);
    if (wide) rfx_run32(&stream[w].s, &set, p, bytes / 8u);
    else rfx_run16(&stream[w].s, &set, p, bytes / 4u);
    fx_record_sound_sync(p, bytes);
    ++t->t.portions; t->used = v; t->t.low24 = stream[w].s.low24; t->t.bare = stream[w].s.bare;
    const uint64_t t1 = fx_record_sound_ticks();
    const uint32_t us = (uint32_t)((t1 - t0) * 1000000u / rate);
    if (v & NF_FLAG) nf_done(bank, started, portion, &stream[w].s, us, to_ms(t1));
    if (us > t->t.slowest_us) t->t.slowest_us = us;
    stream[w].last = t1;
    atomic_store(&last_ms, to_ms(t1));
    atomic_store(&stream[w].busy, 0u);
}

static RecordSet unpack(uint32_t v) { return (RecordSet){v & 15u, cuts[v >> 4 & 3u], gains[v >> 8 & 3u], 0u}; }
static uint32_t place(const uint32_t *list, uint32_t value) { uint32_t i = 0u; while (i < 4u && list[i] != value) ++i; return i; }

FxResult fx_record_sound_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (op == NF_QUERY || op == NF_SWITCH) return nf_call(op, q, a);
    if (op == RECORD_TAKE) {
        uint32_t number[2];
        if (q->bytes != sizeof(number)) return FX_ARGUMENT;
        memcpy(number, q->data, sizeof(number));
        if (number[1]) return FX_ARGUMENT;
        const uint32_t end = atomic_load(&takes);
        if (!number[0] || number[0] > end || end - number[0] >= TAKES) return FX_EMPTY;
        const Take *t = &take[(number[0] - 1u) % TAKES];
        RecordTake reply = t->t;
        if (reply.number != number[0]) return FX_EMPTY;
        for (uint32_t i = 0u; i < 4u; ++i) reply.mean[i] = t->samples ? (uint32_t)(t->sum[i] / t->samples) : 0u;
        reply.set = unpack(t->used);
        memcpy(a->data, &reply, sizeof(reply));
        a->bytes = (uint32_t)sizeof(reply);
        return FX_OK;
    }
    const uint32_t why = fx_record_sound_place();
    if (op == RECORD_SET) {
        RecordSet set;
        if (q->bytes != sizeof(set)) return FX_ARGUMENT;
        memcpy(&set, q->data, sizeof(set));
        const uint32_t cut = place(cuts, set.low_cut_hz), gain = place(gains, set.gain_db);
        if (set.reserved || set.channels >= RFX_CHANNELS || cut >= RFX_CUTS || gain >= RFX_GAINS) return FX_ARGUMENT;
        if (why != RECORD_READY) return FX_STATE;
        atomic_store_explicit(&live, set.channels | cut << 4 | gain << 8, memory_order_release);
    } else if (op != RECORD_STATUS || q->bytes) return FX_ARGUMENT;
    RecordStatus reply = {.set = unpack(atomic_load(&live)), .reason = why, .takes = atomic_load(&takes), .refused = atomic_load(&refused)};
    const uint32_t last = atomic_load(&last_ms);            /* before the clock: a portion may end in between */
    reply.recording = reply.takes && to_ms(fx_record_sound_ticks()) - last < 2000u;
    memcpy(a->data, &reply, sizeof(reply));
    a->bytes = (uint32_t)sizeof(reply);
    return FX_OK;
}

void fx_record_sound_stop(void) { atomic_store_explicit(&live, (atomic_load(&live) & ~NF_MASK) + NF_MASK + 1u, memory_order_release); atomic_store(&refused, 0u); }
