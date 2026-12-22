#include "log_pipeline.h"
#include "h265_log3g10.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/* C2.01 firmware addresses (verified against local C2.01 EG image). */
#define Z63_VA_PRORES_NLOG_KEY   UINT64_C(0x441BA681)
#define Z63_VA_NCTG_DESC17_FN    UINT64_C(0xA029935B0)
#define Z63_VA_NCTG_DESC56_FN    UINT64_C(0xA02993F70)
#define Z63_VA_NCTG_STOCK_TAG    UINT64_C(0x40707108)
#define Z63_VA_NCTG_STOCK_NAME   UINT64_C(0x40707EA8)

/* Stock entry points linked via --defsym in build_z63_card_port.py. */
extern uint32_t fx_z63_log_stock_nctg_tag(void *src, void *dst) __attribute__((weak));
extern uint32_t fx_z63_log_stock_nctg_name(void *src, void *dst) __attribute__((weak));

/*
 * Exact Q15 3x3 gamut-conversion matrices derived from published CIE 1931 xy
 * primaries under D65 (0.3127, 0.3290), rounded so every row sums to 32768
 * (neutral grey preservation):
 *
 *   BT.2020:          R(0.708,0.292) G(0.170,0.797) B(0.131,0.046)
 *   S-Gamut3.Cine:    R(0.766,0.275) G(0.225,0.800) B(0.089,-0.087)
 *   REDWideGamutRGB:  R(0.780308,0.304253) G(0.121595,1.493994) B(0.095612,-0.084589)
 */
static const int32_t k_bt2020_to_sgamut3cine_q15[3][3] = {
    { 34018, -3128,  1878 },
    {  1571, 26013,  5184 },
    {   987,  1340, 30441 },
};

static const int32_t k_bt2020_to_rwg_q15[3][3] = {
    { 27960,  2611,  2197 },
    {   963, 26516,  5289 },
    {  1690,  6819, 24259 },
};

static const char k_prores_sony_key[] = "com.sony.sgamut3cine"; /* 20 B (vs 22 B N-Log) */
static const char k_label_slog3[]     = "S-Log3";
static const char k_label_log3g10[]   = "Log3G10";

/* Lock-free runtime state read from ISP / writer / UI hooks. */
static _Atomic uint32_t s_active_type;
static _Atomic uint32_t s_prores_key_short;
static _Atomic uint32_t s_m1_hits;
static _Atomic uint32_t s_m1_applied;
static _Atomic uint32_t s_prores_kc_hits;
static _Atomic uint32_t s_prores_copy_hits;
static _Atomic uint32_t s_nctg_tag_hits;
static _Atomic uint32_t s_nctg_name_hits;
static _Atomic uint32_t s_label_hits;
static _Atomic uint32_t s_nctg_installed;
static _Atomic uint32_t s_trace_seq;
static FxZ63LogTraceEntry s_trace_ring[FX_Z63_LOG_TRACE_SLOTS];

static int16_t clamp_i16(int64_t v)
{
    if (v > 32767) return 32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static int is_nlog_label(const char *s)
{
    return s && s[0] == 'N' && s[1] == '-' && s[2] == 'L' &&
           s[3] == 'o' && s[4] == 'g' && s[5] == '\0';
}

void fx_z63_log_m1_transform_3x3(int16_t mat[9], uint32_t log_type)
{
    const int32_t (*t)[3] = NULL;
    int16_t out[9];

    if (!mat) return;
    if (log_type == Z63_LOG_TYPE_SLOG3)
        t = k_bt2020_to_sgamut3cine_q15;
    else if (log_type == Z63_LOG_TYPE_LOG3G10)
        t = k_bt2020_to_rwg_q15;
    else
        return;

    /* Left-multiply T * M (row-major 3x3) with symmetric rounding at Q15. */
    for (uint32_t r = 0u; r < 3u; ++r) {
        for (uint32_t c = 0u; c < 3u; ++c) {
            int64_t acc = (int64_t)t[r][0] * (int64_t)mat[0u + c] +
                          (int64_t)t[r][1] * (int64_t)mat[3u + c] +
                          (int64_t)t[r][2] * (int64_t)mat[6u + c];
            acc = acc >= 0 ? (acc + 16384) / 32768 : (acc - 16384) / 32768;
            out[r * 3u + c] = clamp_i16(acc);
        }
    }
    for (uint32_t i = 0u; i < 9u; ++i)
        mat[i] = out[i];
}

void fx_z63_log_m1_post(void *ctx)
{
    uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    const uint8_t *base;
    const uint8_t *cfg;
    uint8_t *out;
    uint32_t nlog_flag;

    if (type != Z63_LOG_TYPE_SLOG3 && type != Z63_LOG_TYPE_LOG3G10)
        return;
    atomic_fetch_add_explicit(&s_m1_hits, 1u, memory_order_relaxed);
    if (!ctx)
        return;

    base = (const uint8_t *)ctx;
    cfg = *(const uint8_t *const *)(base + 0x40u);
    out = *(uint8_t *const *)(base + 0xA0u);
    if (!cfg || !out)
        return;

    /* Stock M1 checks cfg[+0xB8] != 0 for the N-Log carrier branch. */
    nlog_flag = *(const uint32_t *)(cfg + 0xB8u);
    if (nlog_flag == 0u)
        return;

    /* Final 3x3 row-major int16 output matrix lives at out + 0x12. */
    fx_z63_log_m1_transform_3x3((int16_t *)(out + 0x12u), type);
    atomic_fetch_add_explicit(&s_m1_applied, 1u, memory_order_relaxed);
}

uint32_t fx_z63_log_prores_kc_filter(uint32_t key_count)
{
    uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (type == Z63_LOG_TYPE_LOG3G10 && key_count == 3u) {
        atomic_fetch_add_explicit(&s_prores_kc_hits, 1u, memory_order_relaxed);
        return 2u;
    }
    return key_count;
}

const void *fx_z63_log_prores_copy_filter(const void *src, uint64_t *len_inout)
{
    uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (type == Z63_LOG_TYPE_SLOG3 &&
        (uint64_t)(uintptr_t)src == Z63_VA_PRORES_NLOG_KEY &&
        len_inout && *len_inout == 0x16u) {
        *len_inout = 0x14u;
        atomic_store_explicit(&s_prores_key_short, 1u, memory_order_release);
        atomic_fetch_add_explicit(&s_prores_copy_hits, 1u, memory_order_relaxed);
        return k_prores_sony_key;
    }
    return src;
}

uint32_t fx_z63_log_prores_next_adjust(uint32_t end_off)
{
    if (atomic_exchange_explicit(&s_prores_key_short, 0u, memory_order_acq_rel) &&
        end_off >= 2u) {
        return end_off - 2u;
    }
    return end_off;
}

const char *fx_z63_log_label_filter(const char *src)
{
    uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (!is_nlog_label(src))
        return src;
    if (type == Z63_LOG_TYPE_SLOG3) {
        atomic_fetch_add_explicit(&s_label_hits, 1u, memory_order_relaxed);
        return k_label_slog3;
    }
    if (type == Z63_LOG_TYPE_LOG3G10) {
        atomic_fetch_add_explicit(&s_label_hits, 1u, memory_order_relaxed);
        return k_label_log3g10;
    }
    return src;
}

uint32_t fx_z63_log_nctg_tone_tag(void *src, void *dst)
{
    uint32_t rc = fx_z63_log_stock_nctg_tag ? fx_z63_log_stock_nctg_tag(src, dst) : 0u;
    uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (dst && (type == Z63_LOG_TYPE_SLOG3 || type == Z63_LOG_TYPE_LOG3G10)) {
        uint32_t *tag = (uint32_t *)((uint8_t *)dst + 0xB0u);
        if (*tag == 2u) {
            *tag = 1u;
            atomic_fetch_add_explicit(&s_nctg_tag_hits, 1u, memory_order_relaxed);
        }
    }
    return rc;
}

uint32_t fx_z63_log_nctg_pc_name(void *src, void *dst)
{
    /* Call stock first: 0x40707EA8 copies the 20-byte PictureControl name
     * from src+0x300 into dst+0x360 (overwriting anything written before it). */
    uint32_t rc = fx_z63_log_stock_nctg_name ? fx_z63_log_stock_nctg_name(src, dst) : 0u;
    uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    const char *label = NULL;

    if (dst && type == Z63_LOG_TYPE_SLOG3)
        label = k_label_slog3;
    else if (dst && type == Z63_LOG_TYPE_LOG3G10)
        label = k_label_log3g10;

    if (label) {
        uint8_t *name_field = (uint8_t *)dst + 0x360u;
        uint32_t i = 0u;
        for (; label[i] && i < 19u; ++i)
            name_field[i] = (uint8_t)label[i];
        for (; i < 20u; ++i)
            name_field[i] = 0u;
        atomic_fetch_add_explicit(&s_nctg_name_hits, 1u, memory_order_relaxed);
    }
    return rc;
}

#if defined(__aarch64__) && !defined(FX_LOG_PIPELINE_HOST)
static uint32_t swap_ram_fn_ptr(uint64_t slot_va, uint64_t stock_fn,
                                uint64_t hook_fn, int install)
{
    volatile uint64_t *slot = (volatile uint64_t *)(uintptr_t)slot_va;
    uint64_t cur = *slot;
    uint64_t want = install ? hook_fn : stock_fn;
    uint64_t allow = install ? stock_fn : hook_fn;
    if (cur == want)
        return install ? 1u : 0u;
    if (cur != allow)
        return 0u;
    *slot = want;
    __asm__ volatile("dmb ishst" ::: "memory");
    return (*slot == want && install) ? 1u : 0u;
}
#else
static uint32_t swap_ram_fn_ptr(uint64_t slot_va, uint64_t stock_fn,
                                uint64_t hook_fn, int install)
{
    (void)slot_va; (void)stock_fn; (void)hook_fn;
    return install ? 1u : 0u;
}
#endif

void fx_z63_log_pipeline_sync(uint32_t type)
{
    uint32_t clean = (type == Z63_LOG_TYPE_SLOG3 || type == Z63_LOG_TYPE_LOG3G10)
                         ? type : Z63_LOG_TYPE_NLOG;
    int install = clean != Z63_LOG_TYPE_NLOG;
    uint32_t mask = 0u;

    atomic_store_explicit(&s_active_type, clean, memory_order_release);
    if (!install)
        atomic_store_explicit(&s_prores_key_short, 0u, memory_order_release);

    if (swap_ram_fn_ptr(Z63_VA_NCTG_DESC17_FN, Z63_VA_NCTG_STOCK_TAG,
                        (uint64_t)(uintptr_t)&fx_z63_log_nctg_tone_tag, install))
        mask |= 1u;
    if (swap_ram_fn_ptr(Z63_VA_NCTG_DESC56_FN, Z63_VA_NCTG_STOCK_NAME,
                        (uint64_t)(uintptr_t)&fx_z63_log_nctg_pc_name, install))
        mask |= 2u;
    atomic_store_explicit(&s_nctg_installed, mask, memory_order_release);
}

uint32_t fx_z63_log_pipeline_active_type(void)
{
    return atomic_load_explicit(&s_active_type, memory_order_acquire);
}

void fx_z63_log_pipeline_diag(FxZ63LogPipelineDiag *out)
{
    if (!out) return;
    uint32_t t = atomic_load_explicit(&s_active_type, memory_order_acquire);
    out->active_type = t;
    out->gamut_id = t;
    out->m1_hits = atomic_load_explicit(&s_m1_hits, memory_order_relaxed);
    out->m1_applied = atomic_load_explicit(&s_m1_applied, memory_order_relaxed);
    out->prores_kc_hits = atomic_load_explicit(&s_prores_kc_hits, memory_order_relaxed);
    out->prores_copy_hits = atomic_load_explicit(&s_prores_copy_hits, memory_order_relaxed);
    out->nctg_tag_hits = atomic_load_explicit(&s_nctg_tag_hits, memory_order_relaxed);
    out->nctg_name_hits = atomic_load_explicit(&s_nctg_name_hits, memory_order_relaxed);
    out->label_hits = atomic_load_explicit(&s_label_hits, memory_order_relaxed);
    out->nctg_installed = atomic_load_explicit(&s_nctg_installed, memory_order_relaxed);
}

void fx_z63_log_pipeline_trace(uint32_t op, uint32_t type,
                               int32_t rc, uint32_t detail)
{
    uint32_t seq = atomic_fetch_add_explicit(&s_trace_seq, 1u,
                                             memory_order_acq_rel) + 1u;
    FxZ63LogTraceEntry *e = &s_trace_ring[(seq - 1u) % FX_Z63_LOG_TRACE_SLOTS];
    e->seq = seq;
    e->op = op;
    e->type = type;
    e->rc = rc;
    e->detail = detail;
}

uint32_t fx_z63_log_pipeline_trace_seq(void)
{
    return atomic_load_explicit(&s_trace_seq, memory_order_acquire);
}

uint32_t fx_z63_log_pipeline_trace_copy(FxZ63LogTraceEntry out[FX_Z63_LOG_TRACE_SLOTS])
{
    if (!out) return 0u;
    uint32_t seq = atomic_load_explicit(&s_trace_seq, memory_order_acquire);
    uint32_t n = seq < FX_Z63_LOG_TRACE_SLOTS ? seq : FX_Z63_LOG_TRACE_SLOTS;
    uint32_t start = seq - n;
    for (uint32_t i = 0u; i < n; ++i)
        out[i] = s_trace_ring[(start + i) % FX_Z63_LOG_TRACE_SLOTS];
    return n;
}

void fx_z63_log_pipeline_reset_for_test(void)
{
    atomic_store_explicit(&s_active_type, 0u, memory_order_release);
    atomic_store_explicit(&s_prores_key_short, 0u, memory_order_release);
    atomic_store_explicit(&s_m1_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_m1_applied, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_prores_kc_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_prores_copy_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_nctg_tag_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_nctg_name_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_label_hits, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_nctg_installed, 0u, memory_order_relaxed);
    atomic_store_explicit(&s_trace_seq, 0u, memory_order_release);
    for (uint32_t i = 0u; i < FX_Z63_LOG_TRACE_SLOTS; ++i) {
        s_trace_ring[i].seq = 0u;
        s_trace_ring[i].op = 0u;
        s_trace_ring[i].type = 0u;
        s_trace_ring[i].rc = 0;
        s_trace_ring[i].detail = 0u;
    }
}
