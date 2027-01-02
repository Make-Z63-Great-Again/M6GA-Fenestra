/* Channel choice, low cut and gain. See record_sound_dsp.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "record_sound_dsp.h"
#ifdef __clang__                             /* GCC does not know it; -std=c11 means the same there */
#pragma STDC FP_CONTRACT OFF
#endif

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

#define BLOCK 32u                            /* the limiter's step: 0.67 ms */

/* 4th order Butterworth high pass at 48 kHz, two sections: b0 (b1 = -2 b0, b2 = b0), a1, a2, times 2^30 */
static const int32_t cut[RFX_CUTS][2][3] = {
    {{0}},
    {{1063424113, -2126789916, 1053164711}, {1069426789, -2138794940, 1065170394}},
    {{1058317636, -2116504703, 1043024019}, {1067260364, -2134389055, 1060910578}},
    {{1048207635, -2096056014, 1023032702}, {1062910166, -2125456037, 1052442803}},
};
static const double gain[RFX_GAINS] = {1.0, 1.9952623149688795, 3.9810717055349722, 7.9432823472428150};

/* Low cut 24 Hz (Q 1.0) and four notches at the camera's own noise lines.
 * Values by ShuGuangP, M6GA-Fenestra pull request 67. */
static const int32_t cascade[5][5] = {
    {1072055197, -2144110394, 1072055197, -2144105104, 1070373860}, /*   24.0   Hz low cut */
    {1072578741, -2145142226, 1072578741, -2145142226, 1071415658}, /*   28.812 Hz, Q 1.739 */
    {1073165085, -2146210610, 1073165085, -2146210610, 1072588346}, /*   80.635 Hz, Q 9.82 */
    {1072065380, -2143686310, 1072065380, -2143686310, 1070388937}, /*  155.55  Hz, Q 6.51 */
    {1065785425, -2082141309, 1065785425, -2082141309, 1057829025}, /* 1648.4   Hz, Q 14.34 */
};

#if defined(__aarch64__) && defined(__ARM_NEON)
/* One lane per channel. Hoist delay state out of the sample loop. */
static void noise_stereo(RfxState *s, double (*v)[2], uint32_t n)
{
    typedef double Stereo __attribute__((vector_size(16)));
    double (*samples)[2] = __builtin_assume_aligned(v, 16);
    const double q = 1.0 / 1073741824.0;
    for (uint32_t k = 0; k < 5; ++k) {
        const int32_t *a = cascade[k];
        const double b0 = q*a[0], b1 = q*a[1], a1 = q*a[3], a2 = q*a[4];
        double *left = s->nf[0][k], *right = s->nf[1][k];
        Stereo z0 = {left[0], right[0]}, z1 = {left[1], right[1]};
        for (uint32_t i = 0; i < n; ++i) {
            const Stereo x = {samples[i][0], samples[i][1]};
            const Stereo bx = b0*x, y = bx + z0;
            z0 = b1*x - a1*y + z1;
            z1 = bx - a2*y; /* b2 == b0 in all five sections */
            samples[i][0] = y[0];
            samples[i][1] = y[1];
        }
        left[0] = z0[0]; right[0] = z0[1];
        left[1] = z1[0]; right[1] = z1[1];
    }
}
#endif

static void noise_block(RfxState *s, double (*v)[2], uint32_t n)
{
#if defined(__aarch64__) && defined(__ARM_NEON)
    /* -mstrict-align requires the scratch buffer to be 16-byte aligned for LDR Q. */
    if (((uintptr_t)v & 15u) == 0u) {
        noise_stereo(s, v, n);
        return;
    }
#endif
    const double q = 1.0 / 1073741824.0;
    for (uint32_t c = 0; c < 2; ++c) {
        for (uint32_t k = 0; k < 5; ++k) {
            const int32_t *a = cascade[k];
            double *z = s->nf[c][k];
            const double b0 = q*a[0], b1 = q*a[1], a1 = q*a[3], a2 = q*a[4];
            for (uint32_t i = 0; i < n; ++i) {
                const double x = v[i][c], y = b0*x + z[0];
                z[0] = b1*x - a1*y + z[1];
                z[1] = b0*x - a2*y; /* b2 == b0 for all five sections */
                v[i][c] = y;
            }
        }
    }
}

void rfx_reset(RfxState *s)
{
    for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 2; ++i) s->z[c][i][0] = s->z[c][i][1] = 0;
    s->limit = 1.0;
    s->protect_gain = 1.0;
    s->protect_hold = s->protected_frames = s->max_reduction_q31 = 0u;
    s->peak_above_q32 = 0;
    for (unsigned i = 0; i < BLOCK; ++i) s->window[i][0] = s->window[i][1] = 0;
    s->noise = 0;
    s->now = (RfxSet){0};
    for (uint32_t c = 0; c < 2; ++c) for (uint32_t k = 0; k < 5; ++k)
        s->nf[c][k][0] = s->nf[c][k][1] = 0;
    s->low24 = s->known = s->bare = 0;
}

static double section(const int32_t *f, double *z, double x)
{
    const double k = 1.0 / 1073741824.0;
    double b0 = f[0] * k, y = b0 * x + z[0];
    z[0] = -2.0 * b0 * x - f[1] * k * y + z[1];
    z[1] = b0 * x - f[2] * k * y;
    return y;
}

/* one block of samples as numbers with full scale 1 */
static void block(RfxState *s, const RfxSet *set, double (*v)[2], uint32_t n)
{
    if (set->channel)
        for (uint32_t i = 0; i < n; ++i) {
            double l = v[i][0], r = v[i][1];
            switch (set->channel) {
            case 1: r = l; break;
            case 2: l = r; break;
            case 3: l = r = 0.5 * (l + r); break;
            default: { double t = l; l = r; r = t; }
            }
            v[i][0] = l; v[i][1] = r;
        }
    if (s->noise) noise_block(s, v, n);
    if (set->cut)
        for (uint32_t c = 0; c < 2; ++c)
            for (uint32_t i = 0; i < n; ++i)
                v[i][c] = section(cut[set->cut][1], s->z[c][1], section(cut[set->cut][0], s->z[c][0], v[i][c]));
    if (set->gain) {
        double g = gain[set->gain], peak = 0;
        for (uint32_t i = 0; i < n; ++i)
            for (uint32_t c = 0; c < 2; ++c) {
                double a = v[i][c] < 0 ? -v[i][c] : v[i][c];
                if (a > peak) peak = a;
            }
        /* down within the block, back up over about a quarter of a second */
        double to = peak * g > 0.89 ? 0.89 / (peak * g) : 1.0, from = s->limit;
        if (to > from) to = from + (to - from) * 0.0028;
        double d = (to - from) / (n < 9u ? n : 8u);                          /* the way down takes 8 samples */
        for (uint32_t i = 0; i < n; ++i) {
            double m = to < from ? (i < 8u ? from + d * (i + 1u) : to) : from + (to - from) * (i + 1u) / n;
            for (uint32_t c = 0; c < 2; ++c) {
                double x = v[i][c] * g * m;
                v[i][c] = x > 0.97 ? 0.97 : x < -0.97 ? -0.97 : x;           /* what the 8 samples let through */
            }
        }
        s->limit = to;
    }
}

static int prepare(RfxState *s, const RfxSet *set)
{
    if (set->channel >= RFX_CHANNELS || set->cut >= RFX_CUTS || set->gain >= RFX_GAINS) return 0;
    if (set->cut != s->now.cut) for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 2; ++i) s->z[c][i][0] = s->z[c][i][1] = 0;
    s->protected_frames = s->max_reduction_q31 = 0u;
    s->peak_above_q32 = 0;
    s->now = *set;
    return s->noise || set->channel || set->cut || set->gain;
}

static inline int32_t rounded(double v) { return (int32_t)(v < 0 ? v - 0.5 : v + 0.5); }

/* 4x detector for the NR path only. The original phase needs no convolution.
 * 32 taps per fractional phase. Blackman-windowed sinc (radius 16), normalized
 * to unit DC. Quarter phases mirror each other, half phase is symmetric. */
static const double tp_taps[16][3] = {
    {-2.9030836256510354e-05, -3.1017767330784584e-06, -1.7875552359315633e-05},
    {0.00017483044370163897, 8.4508037597890456e-05, 0.00017665683589211385},
    {-0.00049002986474543781, -0.00030703484328998496, -0.00055373164874150985},
    {0.0010540185881857715, 0.00073470464196061919, 0.0012503510453525117},
    {-0.001979229129816689, -0.0014630804307189538, -0.0024134715365352042},
    {0.0034139467254997611, 0.0026221349903999608, 0.0042396952908006769},
    {-0.0055467798912233373, -0.0043795203366827481, -0.0069805886668815129},
    {0.0086170790322334465, 0.0069472809968105249, 0.01095449139832329},
    {-0.012939913512594412, -0.010598052908669144, -0.016574996710436558},
    {0.018964240326632336, 0.015703256186022963, 0.024417617864703797},
    {-0.02740965464653014, -0.022821878024325538, -0.03537536561056908},
    {0.039610285236422078, 0.032914647916135277, 0.051041148918914432},
    {-0.058508023494386184, -0.04791542155541758, -0.074766316150232201},
    {0.092306215192156149, 0.072562884401772165, 0.11527795949137659},
    {-0.17566262323983467, -0.12252074668970049, -0.20477330321440279},
    {0.89941920324870128, 0.29744488521669293, 0.63409772824479482},
};

typedef double Pair __attribute__((vector_size(16)));
static inline double pair_abs(Pair x)
{
#if defined(__aarch64__) && defined(__ARM_NEON)
    return vmaxvq_f64(vabsq_f64(x));
#else
    const double l = __builtin_fabs(x[0]), r = __builtin_fabs(x[1]);
    return l > r ? l : r;
#endif
}

static __attribute__((noinline)) double between(const double (*v)[2])
{
    /* v points to the first tap. Input scratch is aligned even for tails. */
    const double (*w)[2] = __builtin_assume_aligned(v, 16);
    Pair a = {0,0}, b = a, c = a;
#if defined(__clang__) && defined(__aarch64__)
#pragma clang loop unroll(full)
#endif
    for (unsigned k = 0; k < 16u; ++k) {
        const Pair x = {w[k][0],w[k][1]}, y = {w[31u-k][0],w[31u-k][1]};
        a += x*tp_taps[k][0] + y*tp_taps[k][1];
        b += (x+y)*tp_taps[k][2];
        c += x*tp_taps[k][1] + y*tp_taps[k][0];
    }
    const double l = pair_abs(a), m = pair_abs(b), r = pair_abs(c);
    const double hi = l > m ? l : m;
    return hi > r ? hi : r;
}

/* Never hold back PCM. Reuse the next filtered tile when it becomes current.
 * Retain actual input to the detector across callbacks. The last partial
 * window has no future samples, so zero-extend for prediction only. */
static void advance(RfxState *s, uint32_t n, uint32_t next)
{
    /* A full tile clone is non-overlapping. Short tails use the scalar
       forward copy below because history can overlap there. */
#if defined(__clang__)
    if (n == BLOCK && next == BLOCK) {
        __builtin_memcpy_inline(s->window+16, s->window+48, 16u*sizeof(*s->window));
        __builtin_memcpy_inline(s->window+32, s->window+64, 32u*sizeof(*s->window));
        return;
    }
#endif
    for (uint32_t j = 0; j < BLOCK+next; ++j) {
        s->window[j][0] = s->window[n+j][0];
        s->window[j][1] = s->window[n+j][1];
    }
}

typedef struct { double from, step, to; uint32_t ramp; } Envelope;
static inline Envelope protect_step(RfxState *s, double peak, double from, uint32_t n, uint32_t ramp)
{
    const Envelope unity = {1.0, 0.0, 1.0, 0u};
    const double cap = 0.8128305161640993;
    if (peak <= cap && from == 1.0) return unity;
    const double target = cap / (peak > cap ? peak : cap);
    double to = from;
    if (target < from) {
        to = target;
        s->protect_hold = 480u;
    } else if (s->protect_hold) {
        s->protect_hold = s->protect_hold > n ? s->protect_hold - n : 0u;
    } else {
        to = from + (1.0 - from) * (n / 5760.0);
        if (to > target) to = target;
        if (target == 1.0 && to > 0.9999999) to = 1.0;
    }
    s->protect_gain = to;
    s->protected_frames += n - (uint32_t)(to == 1.0);
    const uint32_t depth = (uint32_t)((1.0 - (from < to ? from : to))*2147483648.0 + 0.5);
    if (depth > s->max_reduction_q31) s->max_reduction_q31 = depth;
    return (Envelope){from, (to - from)/ramp, to, ramp};
}
static inline __attribute__((always_inline)) Envelope protect(RfxState *s, uint32_t n, uint32_t next, double *raw_max)
{
    const double cap = 0.8128305161640993; /* -1.8 dBTP, reserve 0.8 dB for interpolation error */
    const Envelope unity = {1.0, 0.0, 1.0, 0u};
    if (!s->noise) return unity;
    double (*v)[2] = s->window+BLOCK;
    const double from = s->protect_gain;
#if defined(__aarch64__) && defined(__ARM_NEON)
    float64x2_t pair = vdupq_n_f64(0.0), outside = pair;
    for (uint32_t j=0; j<n; ++j)
        pair = vmaxq_f64(pair,vabsq_f64(vld1q_f64(v[j])));
    if (raw_max) vst1q_f64(raw_max,vmaxq_f64(vld1q_f64(raw_max),pair));
    for (int j=-16; j<0; ++j)
        outside = vmaxq_f64(outside,vabsq_f64(vld1q_f64(v[j])));
    for (uint32_t j=n; j<n+next; ++j)
        outside = vmaxq_f64(outside,vabsq_f64(vld1q_f64(v[j])));
    double peak = vmaxvq_f64(pair);
    const double bound = vmaxvq_f64(vmaxq_f64(pair,outside));
#else
    double hi[2] = {0,0};
    for (uint32_t j = 0; j < n; ++j)
        for (unsigned c = 0; c < 2; ++c) {
            const double a = __builtin_fabs(v[j][c]);
            if (a > hi[c]) hi[c] = a;
        }
    if (raw_max) for (unsigned c = 0; c < 2; ++c)
        if (hi[c] > raw_max[c]) raw_max[c] = hi[c];
    double peak = hi[0] > hi[1] ? hi[0] : hi[1];
    double bound = peak;
    for (int j = -16; j < (int)next; ++j) {
        const int k = j < 0 ? j : (int)n+j;
        const double a = pair_abs((Pair){v[k][0],v[k][1]});
        if (a > bound) bound = a;
    }
#endif
    uint32_t ramp = n;
    /* L1 of every interpolation kernel is below 2.37. Below this bound
       none of the four phases can request attenuation, even at unity. */
    if (bound > 0.34) {
        for (uint32_t j = n+next; j < n+BLOCK; ++j) v[j][0] = v[j][1] = 0;
        const int end = (int)n + (next >= BLOCK ? 16 : 0);
        for (int i = -1; i < end; ++i) {
            double a = between(v+i-15);
            if (i >= 0) {
                const double p = pair_abs((Pair){v[i][0],v[i][1]});
                if (p > a) a = p;
            }
            if (a > peak) peak = a;
            if (a*from > cap) {
                /* Settle before the first unsafe interval, including early taps. */
                uint32_t safe = i > 8 ? (uint32_t)i-8u : 1u;
                if (safe < ramp) ramp = safe;
            }
        }
    }
    if (peak > cap) {
        const uint64_t q = (uint64_t)(peak*4294967296.0+0.5);
        if (q > s->peak_above_q32) s->peak_above_q32 = q;
    }
    return protect_step(s, peak, from, n, ramp);
}

static inline double linked_gain(const Envelope *e, uint32_t i)
{
    return i+1u < e->ramp ? e->from + e->step*(i+1u) : e->to;
}

/* Raw peak and hypothetical overflow remain pre-protection measurements.
 * Full-scale endpoints on input/output are not proof of upstream clipping.
 * Overflow counts rounded values that would fall outside the write format. */
typedef struct {
    double raw;
    uint32_t in, out, in_rail, out_rail, added, over;
} Peak;

static inline uint32_t magnitude(int32_t x)
{
    return x < 0 ? 0u - (uint32_t)x : (uint32_t)x;
}

static inline void measure(Peak *p, int32_t x, double raw, int32_t y, int32_t bottom, int32_t top, double full)
{
    const uint32_t in = magnitude(x), out = magnitude(y);
    const double a = __builtin_fabs(raw);
    if (a > p->raw) p->raw = a;
    if (in > p->in) p->in = in;
    if (out > p->out) p->out = out;
    const uint32_t before = x <= bottom || x >= top;
    const uint32_t after = y <= bottom || y >= top;
    p->in_rail += before;
    p->out_rail += after;
    p->added += after & (before ^ 1u);
    p->over += (uint32_t)(raw >= full - 0.5 || raw <= -full - 0.5);
}

static void publish(RfxState *s, const Peak p[2], double full)
{
    const double q = 4294967296.0 / full;
    for (unsigned i = 0; i < 2; ++i) {
        s->levels[i] = (RfxLevel){
            .input_peak = (uint64_t)(p[i].in*q), .raw_peak = (uint64_t)(p[i].raw*q + 0.5),
            .output_peak = (uint64_t)(p[i].out*q), .input_rail = p[i].in_rail,
            .output_rail = p[i].out_rail, .new_rail = p[i].added, .overflow = p[i].over
        };
    }
}

void rfx_run16(RfxState *s, const RfxSet *set, int16_t *p, uint32_t frames)
{
    double (*v)[2] = s->window+BLOCK;
    uint32_t ready = 0;
    Peak peak[2] = {0};
    if (!prepare(s, set)) return;
    for (; frames; ) {
        uint32_t n = frames < BLOCK ? frames : BLOCK;
        const uint32_t next = frames-n < BLOCK ? frames-n : BLOCK;
        for (uint32_t off = ready; off < n+next; off += BLOCK) {
            const uint32_t span = off ? next : n;
            double (*tile)[2] = v+off;
            const int16_t *input = p+2u*off;
            for (uint32_t i = 0; i < span; ++i) { tile[i][0] = input[2u * i] / 32768.0; tile[i][1] = input[2u * i + 1u] / 32768.0; }
            block(s, set, tile, span);
        }
        const Envelope e = protect(s, n, next, 0);
        for (uint32_t i = 0; i < 2u * n; ++i) {
            const double raw = v[i >> 1][i & 1u] * 32768.0;
            const int32_t o = rounded(raw * linked_gain(&e, i >> 1));
            const int16_t y = (int16_t)(o > 32767 ? 32767 : o < -32768 ? -32768 : o);
            if (s->noise) measure(&peak[i & 1u], p[i], raw, y, -32768, 32767, 32768.0);
            p[i] = y;
        }
        advance(s, n, next);
        ready = next;
        p += 2u * n; frames -= n;
    }
    if (s->noise) publish(s, peak, 32768.0);
}

#if defined(__aarch64__) && defined(__ARM_NEON)
/* The two lanes always refer to the same L/R pair. Loads need only 4-byte
 * alignment. No data beyond the current portion is read, even on its tail. */
static inline int32x2_t read_stereo(const int32_t *p, int low)
{
    const int32x2_t w = vld1_s32(p);
    return low ? vshr_n_s32(vshl_n_s32(w, 8), 8) : w;
}

static void stereo_pcm(RfxState *s, int32_t *p, uint32_t frames, const double full,
                       int32_t bottom, int32_t top)
{
    double (*v)[2] = s->window+BLOCK;
    uint32_t ready = 0;
    const int low = s->low24 != 0u;
    const int32x2_t mask = vdup_n_s32(low && s->bare ? 0xffffff : -1);
    const int32x2_t floor_code = vdup_n_s32(bottom), ceiling_code = vdup_n_s32(top);
    const float64x2_t scale = vdupq_n_f64(full), inv = vdupq_n_f64(1.0 / full);
    const float64x2_t upper = vdupq_n_f64(full - 1.0), lower = vdupq_n_f64(-full);
    const float64x2_t near_top = vdupq_n_f64(full - 0.5), near_floor = vdupq_n_f64(-full - 0.5);
    uint32x2_t pi = vdup_n_u32(0), po = pi, ri = pi, ro = pi, added = pi, over = pi;
    _Alignas(16) double pr[2] = {0};
    while (frames) {
        const uint32_t n = frames < BLOCK ? frames : BLOCK;
        const uint32_t next = frames-n < BLOCK ? frames-n : BLOCK;
        for (uint32_t off = ready; off < n+next; off += BLOCK) {
            const uint32_t span = off ? next : n;
            double (*tile)[2] = v+off;
            const int32_t *input = p+2u*off;
            for (uint32_t i = 0; i < span; ++i) {
                const int32x2_t x = read_stereo(input + 2u*i, low);
                pi = vmax_u32(pi, vreinterpret_u32_s32(vabs_s32(x)));
                const uint32x2_t before = vorr_u32(vcle_s32(x, floor_code), vcge_s32(x, ceiling_code));
                ri = vsub_u32(ri, before);
                vst1q_f64(tile[i], vmulq_f64(vcvtq_f64_s64(vmovl_s32(x)), inv));
            }
            noise_stereo(s, tile, span);
        }
        const Envelope e = protect(s, n, next, pr);
        for (uint32_t i = 0; i < n; ++i) {
            int32_t *pair = p + 2u*i;
            const float64x2_t raw = vmulq_f64(vld1q_f64(v[i]), scale);
            const float64x2_t safe = e.ramp ? vmulq_n_f64(raw, linked_gain(&e, i)) : raw;
            const float64x2_t bounded = vminq_f64(upper, vmaxq_f64(lower, safe));
            /* Match rounded(): add signed 0.5 and truncate, including values near a tie. */
            const float64x2_t half = vbslq_f64(vcltzq_f64(bounded), vdupq_n_f64(-0.5), vdupq_n_f64(0.5));
            const int32x2_t y = vmovn_s64(vcvtq_s64_f64(vaddq_f64(bounded, half)));
            po = vmax_u32(po, vreinterpret_u32_s32(vabs_s32(y)));
            const uint32x2_t after = vorr_u32(vcle_s32(y, floor_code), vcge_s32(y, ceiling_code));
            /* Re-read the original pair only on an unexpected protected rail. */
            if (__builtin_expect(vget_lane_u64(vreinterpret_u64_u32(after), 0) != 0u, 0)) {
                const int32x2_t x = read_stereo(pair, low);
                const uint32x2_t before = vorr_u32(vcle_s32(x, floor_code), vcge_s32(x, ceiling_code));
                added = vsub_u32(added, vbic_u32(after, before));
            }
            vst1_s32(pair, vand_s32(y, mask));
            /* Comparison lanes are either zero or all ones. */
            ro = vsub_u32(ro, after);
            over = vsub_u32(over, vmovn_u64(vorrq_u64(vcgeq_f64(raw, near_top), vcleq_f64(raw, near_floor))));
        }
        advance(s, n, next);
        ready = next;
        p += 2u*n;
        frames -= n;
    }
    const Peak levels[2] = {
        {pr[0]*full, pi[0], po[0], ri[0], ro[0], added[0], over[0]},
        {pr[1]*full, pi[1], po[1], ri[1], ro[1], added[1], over[1]}
    };
    publish(s, levels, full);
}
#endif


/* A 24-bit value sits in the top or low part of 32 bits; returns -1 when digital silence skips the block. */
static int detect_word_format(RfxState *s, const int32_t *p, uint32_t frames, Peak *quiet_peak)
{
    uint32_t low = 0, sound = 0, wide = 0, bare = 0, sign = 0, before = s->low24;
    for (uint32_t i = 0; i < 2u * frames; ++i) {
        uint32_t u = (uint32_t)p[i], t = u >> 23;
        sound |= u; low |= u & 0xffu;
        bare |= (uint32_t)(t == 1u);
        sign |= (uint32_t)(t == 0x1ffu);
        wide |= (uint32_t)(t >= 2u && t < 0x1ffu);
    }
    if (wide || (bare && sign)) { s->low24 = 0; s->known = 1; }
    else if (!s->known) {
        if (!sound) { if (s->noise) publish(s, quiet_peak, 1.0); return -1; }
        s->low24 = low != 0u; s->known = low != 0u;
    }
    if (s->low24 && (bare || sign)) s->bare = bare;
    if (s->low24 != before) {
        double k = s->low24 ? 256.0 : 1.0 / 256.0;
        for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 2; ++i) { s->z[c][i][0] *= k; s->z[c][i][1] *= k; }
        for (uint32_t c = 0; c < 2; ++c) for (uint32_t i = 0; i < 5; ++i) { s->nf[c][i][0] *= k; s->nf[c][i][1] *= k; }
        s->limit = s->protect_gain = 1.0;
        s->protect_hold = 0u;
        for (unsigned i = 0; i < BLOCK; ++i) s->window[i][0] = s->window[i][1] = 0;
    }
    return 0;
}

void rfx_run32(RfxState *s, const RfxSet *set, int32_t *p, uint32_t frames)
{
    double (*v)[2] = s->window+BLOCK;
    uint32_t ready = 0;
    Peak peak[2] = {0};
    if (!prepare(s, set)) return;
    if (detect_word_format(s, p, frames, &peak[0]) < 0) return;
    const double full = s->low24 ? 8388608.0 : 2147483648.0;
    const double inv = 1.0 / full;
    const int32_t bottom = s->low24 ? -8388608 : INT32_MIN + 255;
    /* Top-aligned PCM has eight padding bits. Inspect the significant 24 bits. */
    const int32_t top = s->low24 ? 8388607 : INT32_MAX - 255;
#if defined(__aarch64__) && defined(__ARM_NEON)
    if (s->noise && !set->channel && !set->cut && !set->gain) {
        stereo_pcm(s, p, frames, full, bottom, top);
        return;
    }
#endif
    for (; frames; ) {
        uint32_t n = frames < BLOCK ? frames : BLOCK;
        const uint32_t next = frames-n < BLOCK ? frames-n : BLOCK;
        for (uint32_t off = ready; off < n+next; off += BLOCK) {
            const uint32_t span = off ? next : n;
            double (*tile)[2] = v+off;
            const int32_t *input = p+2u*off;
            for (uint32_t i = 0; i < 2u * span; ++i) {
                int32_t x = s->low24 ? (int32_t)((uint32_t)input[i] << 8) >> 8 : input[i];
                tile[i >> 1][i & 1u] = x * inv;
            }
            block(s, set, tile, span);
        }
        const Envelope e = protect(s, n, next, 0);
        for (uint32_t i = 0; i < 2u * n; ++i) {
            const double raw = v[i >> 1][i & 1u] * full;
            const double o = raw * linked_gain(&e, i >> 1);
            int32_t r = o >= full - 1.0 ? (int32_t)(full - 1.0) : o <= -full ? (int32_t)-full : rounded(o);
            if (s->noise) {
                const int32_t x = s->low24 ? (int32_t)((uint32_t)p[i] << 8) >> 8 : p[i];
                measure(&peak[i & 1u], x, raw, r, bottom, top, full);
            }
            p[i] = s->low24 && s->bare ? (int32_t)((uint32_t)r & 0xffffffu) : r;
        }
        advance(s, n, next);
        ready = next;
        p += 2u * n; frames -= n;
    }
    if (s->noise) publish(s, peak, full);
}
