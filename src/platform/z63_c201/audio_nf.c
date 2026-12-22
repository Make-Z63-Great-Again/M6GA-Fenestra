/* AUCTRL msg 0x111 PCM capture filter: 5-stage RBJ biquad cascade applied
 * in place to the stock 1920 B capture block before either consumer slot
 * ([0xA02E7FA58] config/test, [0xA02E7FAC8] movie) reads it.
 *
 * Coefficients: 48 kHz, Q2.30, lowcut 24 Hz Q1.0 + notch 28.812/80.635/155.55/
 * 1648.4 Hz (DAW-validated against 8 field recordings, see
 * E:\z63run\noise\gen_coeffs.py).  Filter state lives in the Port state so it
 * survives across blocks; the cascade is reset only when the gate turns on.
 *
 * Runs synchronously inside the AUCTRL message loop: no allocation, no
 * blocking, no IO, bounded by the block size. */
#include "audio_nf.h"
#include "fenestra_gate.h"
#include "item51.h"
#include "port.h"

/* b0, b1, b2, a1, a2 ; a0 normalised to 1.0 (Q2.30) */
static const int32_t kNfCoef[FX_Z63_AUDIO_NF_STAGES][5] = {
    /* lowcut 24.000 Hz Q=1.000 */
    {  1072055197, -2144110394,  1072055197, -2144105104,  1070373860 },
    /* notch  28.812 Hz Q=1.739 */
    {  1072578741, -2145142226,  1072578741, -2145142226,  1071415658 },
    /* notch  80.635 Hz Q=9.820 */
    {  1073165085, -2146210610,  1073165085, -2146210610,  1072588346 },
    /* notch 155.550 Hz Q=6.510 */
    {  1072065380, -2143686310,  1072065380, -2143686310,  1070388937 },
    /* notch 1648.40 Hz Q=14.34 */
    {  1065785425, -2082141309,  1065785425, -2082141309,  1057829025 },
};

static inline int32_t nf_biquad(const int32_t *c, FxZ63AudioNfState *st, int32_t x) {
    int64_t acc = (int64_t)c[0] * x + (int64_t)c[1] * st->x1 + (int64_t)c[2] * st->x2
                - (int64_t)c[3] * st->y1 - (int64_t)c[4] * st->y2;
    int32_t y = (int32_t)(acc >> FX_Z63_AUDIO_NF_FRAC);
    st->x2 = st->x1; st->x1 = x;
    st->y2 = st->y1; st->y1 = y;
    return y;
}

static void nf_reset(FxZ63AudioNf *nf) {
    for (uint32_t ch = 0u; ch < FX_Z63_AUDIO_NF_CHANNELS; ++ch)
        for (uint32_t s = 0u; s < FX_Z63_AUDIO_NF_STAGES; ++s) {
            FxZ63AudioNfState *st = &nf->ch[ch][s];
            st->x1 = st->x2 = st->y1 = st->y2 = 0;
        }
}

/* Payload at [x19+0x28]: { u32 index; u64 ptr; u32 size; } (padded to 0x18). */
static inline uint32_t nf_pl_index(const uint64_t *p) { return (uint32_t)p[0]; }
static inline uint64_t nf_pl_ptr(const uint64_t *p) { return p[1]; }
static inline uint32_t nf_pl_size(const uint64_t *p) { return (uint32_t)(p[2] & 0xffffffffu); }

void fx_z63_audio_nf_process(FxZ63AudioNf *nf, int32_t *pcm, uint32_t samples) {
    for (uint32_t i = 0u; i < samples; i += FX_Z63_AUDIO_NF_CHANNELS) {
        for (uint32_t ch = 0u; ch < FX_Z63_AUDIO_NF_CHANNELS; ++ch) {
            int32_t x = pcm[i + ch];
            for (uint32_t s = 0u; s < FX_Z63_AUDIO_NF_STAGES; ++s)
                x = nf_biquad(kNfCoef[s], &nf->ch[ch][s], x);
            pcm[i + ch] = x;
        }
    }
}

static int nf_gate_allowed(FxZ63PortState *port) {
    return port && fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_NOISEFLT_FEATURE_ID);
}

uint32_t fx_z63_audio_nf_gate(uint64_t x19) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63AudioNf *nf = port ? &port->audio_nf : 0;
    if (!nf) return 0u;
    atomic_fetch_add_explicit(&nf->blocks, 1u, memory_order_relaxed);

    const uint64_t *payload = (const uint64_t *)(*(const uint64_t *)(x19 + 0x28u));
    if (!payload) return 0u;
    uint32_t size = nf_pl_size(payload);
    uint64_t ptr = nf_pl_ptr(payload);
    if (size == 0u || size > FX_Z63_AUDIO_NF_BLOCK_BYTES || (size & 3u) || !ptr) {
        atomic_fetch_add_explicit(&nf->skipped_size, 1u, memory_order_relaxed);
        return 0u;
    }
    if (!nf_gate_allowed(port)) {
        atomic_fetch_add_explicit(&nf->skipped_gate, 1u, memory_order_relaxed);
        nf_reset(nf);
        return 0u;
    }
    atomic_store_explicit(&nf->last_index, nf_pl_index(payload), memory_order_relaxed);
    atomic_fetch_add_explicit(&nf->bytes_in, size, memory_order_relaxed);
    fx_z63_audio_nf_process(nf, (int32_t *)(uintptr_t)ptr, size / FX_Z63_AUDIO_NF_SAMPLE_BYTES);
    atomic_fetch_add_explicit(&nf->filtered, 1u, memory_order_relaxed);
    return 1u;
}
