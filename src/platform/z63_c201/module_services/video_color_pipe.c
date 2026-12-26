/* camera.video.color v2 route table, clean-room log pipeline, View Assist
 * double-buffer, and independent photo_log cache helper. */
#include "video_color_internal.h"

extern uint32_t fx_z63_log_stock_nctg_tag(void *src, void *dst);
extern uint32_t fx_z63_log_stock_nctg_name(void *src, void *dst);

/* ------------------------------------------------------------------ */
/* Route verification table (12 sites owned by video_color_svc)        */
/* ------------------------------------------------------------------ */

static const struct { uint64_t at; uint32_t stock; } k_vc_sites[] = {
    {Z63_VC_LOG_RGB_COPY_SITE,  Z63_VC_LOG_RGB_COPY_STOCK},
    {Z63_VC_LOG_NLG_A_SITE,     Z63_VC_LOG_NLG_A_STOCK},
    {Z63_VC_LOG_NLG_B_SITE,     Z63_VC_LOG_NLG_B_STOCK},
    {Z63_VC_LOG_M1_SITE0,       Z63_VC_LOG_M1_STOCK0},
    {Z63_VC_LOG_M1_SITE1,       Z63_VC_LOG_M1_STOCK1},
    {Z63_VC_PRORES_KC_SITE,     Z63_VC_PRORES_KC_STOCK},
    {Z63_VC_PRORES_COPY_SITE,   Z63_VC_PRORES_COPY_STOCK},
    {Z63_VC_PRORES_NEXT_SITE,   Z63_VC_PRORES_NEXT_STOCK},
    {Z63_VC_LOG_LABEL0_SITE,    Z63_VC_LOG_LABEL0_STOCK},
    {Z63_VC_LOG_LABEL1_SITE,    Z63_VC_LOG_LABEL1_STOCK},
    {Z63_VC_VA_MATRIX_SITE,     Z63_VC_VA_MATRIX_STOCK},
    {Z63_VC_VA_CURVE_SITE,      Z63_VC_VA_CURVE_STOCK},
};

uint32_t fx_z63_video_color_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_vc_sites / sizeof *k_vc_sites); ++i) {
        const uint32_t r = fw_route(k_vc_sites[i].at, k_vc_sites[i].stock);
        if (r == FW_ROUTE_READY)
            continue;
        if (detail)
            *detail = (int32_t)i + 1;
        return r;
    }
    if (detail)
        *detail = 0;
    return FW_ROUTE_READY;
}

/* ------------------------------------------------------------------ */
/* Clean-room log pipeline (M1, ProRes, labels 0/1, NCTG)              */
/* ------------------------------------------------------------------ */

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

static const char k_prores_sony_key[] = "com.sony.sgamut3cine"; /* 20 B */
static const char k_label_slog3[]     = "S-Log3";
static const char k_label_log3g10[]   = "Log3G10";

static _Atomic uint32_t s_active_type;
static _Atomic uint32_t s_prores_key_short;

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
    const int32_t (*t)[3] = 0;
    int16_t out[9];
    if (!mat)
        return;
    if (log_type == FX_Z63_LOG_CURVE_SLOG3)
        t = k_bt2020_to_sgamut3cine_q15;
    else if (log_type == FX_Z63_LOG_CURVE_LOG3G10)
        t = k_bt2020_to_rwg_q15;
    else
        return;
    for (uint32_t r = 0u; r < 3u; ++r) {
        for (uint32_t c = 0u; c < 3u; ++c) {
            int64_t acc = (int64_t)t[r][0] * (int64_t)mat[c] +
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
    if (!fx_z63_service_master_allowed())
        return;
    const uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if ((type != FX_Z63_LOG_CURVE_SLOG3 && type != FX_Z63_LOG_CURVE_LOG3G10) || !ctx)
        return;
    const uint8_t *base = (const uint8_t *)ctx;
    const uint8_t *cfg = *(const uint8_t *const *)(base + 0x40u);
    uint8_t *out = *(uint8_t *const *)(base + 0xa0u);
    if (!cfg || !out)
        return;
    if (*(const uint32_t *)(cfg + 0xb8u) == 0u)
        return;
    fx_z63_log_m1_transform_3x3((int16_t *)(out + 0x12u), type);
}

uint32_t fx_z63_log_prores_kc_filter(uint32_t key_count)
{
    if (!fx_z63_service_master_allowed())
        return key_count;
    const uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (type == FX_Z63_LOG_CURVE_LOG3G10 && key_count == 3u)
        return 2u;
    return key_count;
}

const void *fx_z63_log_prores_copy_filter(const void *src, uint64_t *len_inout)
{
    if (!fx_z63_service_master_allowed())
        return src;
    const uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (type == FX_Z63_LOG_CURVE_SLOG3 &&
        (uint64_t)(uintptr_t)src == Z63_VC_PRORES_NLOG_KEY &&
        len_inout && *len_inout == 0x16u) {
        *len_inout = 0x14u;
        atomic_store_explicit(&s_prores_key_short, 1u, memory_order_release);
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
    if (!fx_z63_service_master_allowed() || !is_nlog_label(src))
        return src;
    const uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (type == FX_Z63_LOG_CURVE_SLOG3)
        return k_label_slog3;
    if (type == FX_Z63_LOG_CURVE_LOG3G10)
        return k_label_log3g10;
    return src;
}

uint32_t fx_z63_log_nctg_tone_tag(void *src, void *dst)
{
    const uint32_t rc = fx_z63_log_stock_nctg_tag(src, dst);
    if (!fx_z63_service_master_allowed())
        return rc;
    const uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    if (dst && (type == FX_Z63_LOG_CURVE_SLOG3 || type == FX_Z63_LOG_CURVE_LOG3G10)) {
        uint32_t *tag = (uint32_t *)((uint8_t *)dst + 0xb0u);
        if (*tag == 2u)
            *tag = 1u;
    }
    return rc;
}

uint32_t fx_z63_log_nctg_pc_name(void *src, void *dst)
{
    const uint32_t rc = fx_z63_log_stock_nctg_name(src, dst);
    if (!fx_z63_service_master_allowed())
        return rc;
    const uint32_t type = atomic_load_explicit(&s_active_type, memory_order_acquire);
    const char *label = 0;
    if (dst && type == FX_Z63_LOG_CURVE_SLOG3)
        label = k_label_slog3;
    else if (dst && type == FX_Z63_LOG_CURVE_LOG3G10)
        label = k_label_log3g10;
    if (label) {
        uint8_t *name_field = (uint8_t *)dst + 0x360u;
        uint32_t i = 0u;
        for (; label[i] && i < 19u; ++i)
            name_field[i] = (uint8_t)label[i];
        for (; i < 20u; ++i)
            name_field[i] = 0u;
    }
    return rc;
}

static void swap_ram_fn_ptr(uint64_t slot_va, uint64_t stock_fn,
                            uint64_t hook_fn, int install)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!fw_writable(slot_va, sizeof(uint64_t)))
        return;
    volatile uint64_t *slot = (volatile uint64_t *)(uintptr_t)slot_va;
    const uint64_t cur = *slot;
    const uint64_t want = install ? hook_fn : stock_fn;
    const uint64_t allow = install ? stock_fn : hook_fn;
    if (cur != allow)
        return;
    *slot = want;
    __asm__ volatile("dmb ishst" ::: "memory");
#else
    (void)slot_va; (void)stock_fn; (void)hook_fn; (void)install;
#endif
}

void fx_z63_log_pipeline_sync(uint32_t type)
{
    const uint32_t clean = (type == FX_Z63_LOG_CURVE_SLOG3 ||
                            type == FX_Z63_LOG_CURVE_LOG3G10)
                               ? type : FX_Z63_LOG_CURVE_NLOG;
    const int install = clean != FX_Z63_LOG_CURVE_NLOG;
    atomic_store_explicit(&s_active_type, clean, memory_order_release);
    if (!install)
        atomic_store_explicit(&s_prores_key_short, 0u, memory_order_release);
    swap_ram_fn_ptr(Z63_VC_NCTG_DESC17_FN, Z63_VC_NCTG_STOCK_TAG,
                    (uint64_t)(uintptr_t)&fx_z63_log_nctg_tone_tag, install);
    swap_ram_fn_ptr(Z63_VC_NCTG_DESC56_FN, Z63_VC_NCTG_STOCK_NAME,
                    (uint64_t)(uintptr_t)&fx_z63_log_nctg_pc_name, install);
}

uint32_t fx_z63_log_pipeline_active_type(void)
{
    return atomic_load_explicit(&s_active_type, memory_order_acquire);
}

void vc_i_pipe_reset(void)
{
    atomic_store_explicit(&s_active_type, 0u, memory_order_release);
    atomic_store_explicit(&s_prores_key_short, 0u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* View Assist double-buffered slot & independent photo_log cache      */
/* ------------------------------------------------------------------ */

static uint8_t s_va_records[2][FX_Z63_VIDEO_COLOR_VA_BYTES];
static _Atomic uint32_t s_va_active = VC_VA_NONE;
static _Atomic uint32_t s_va_generation = 1u;
static _Atomic uint32_t s_pure_log_type;
static uint64_t s_va_published_slots[3];

static FxZ63PhotoLogCache s_photo_slots[2];
static _Atomic uint32_t s_photo_active = VC_VA_NONE;
static _Atomic uint32_t s_photo_generation = 1u;

uint32_t vc_i_va_active_get(void)
{
    return atomic_load_explicit(&s_va_active, memory_order_acquire);
}

void vc_i_va_publish_staged(uint32_t old_va_active, const uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES])
{
    const uint32_t target = old_va_active <= 1u ? (old_va_active ^ 1u) : 0u;
    memcpy(s_va_records[target], record, FX_Z63_VIDEO_COLOR_VA_BYTES);
    atomic_store_explicit(&s_va_active, target, memory_order_release);
    atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
}

void vc_i_va_clear_active(void)
{
    atomic_store_explicit(&s_va_active, VC_VA_NONE, memory_order_release);
    atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
}

void vc_i_va_restore_active(uint32_t old_va_active)
{
    atomic_store_explicit(&s_va_active, old_va_active, memory_order_release);
    atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
}

void vc_i_va_reset(void)
{
    memset(s_va_records, 0, sizeof(s_va_records));
    atomic_store_explicit(&s_va_active, VC_VA_NONE, memory_order_release);
    atomic_store_explicit(&s_va_generation, 1u, memory_order_release);
    atomic_store_explicit(&s_pure_log_type, 0u, memory_order_release);
}

void vc_i_pure_log_set(uint32_t type)
{
    atomic_store_explicit(&s_pure_log_type, type, memory_order_release);
}

uint32_t fx_z63_video_color_pure_log_type(void)
{
    return atomic_load_explicit(&s_pure_log_type, memory_order_acquire);
}

const uint8_t *fx_z63_video_color_view_assist_record(uint32_t *bytes, uint32_t *generation)
{
    if (bytes)
        *bytes = FX_Z63_VIDEO_COLOR_VA_BYTES;
    if (generation)
        *generation = atomic_load_explicit(&s_va_generation, memory_order_acquire);
    const uint32_t active = atomic_load_explicit(&s_va_active, memory_order_acquire);
    return active <= 1u ? s_va_records[active] : 0;
}

uint64_t fx_z63_view_assist_table(uint32_t table)
{
    if (table >= 3u || !fx_z63_service_master_allowed())
        return 0u;
    uint32_t native = 0u, gen = 0u;
    if (fx_z63_tone_state(FX_Z63_TONE_KEY_VIEW_ASSIST, &native, &gen) != FX_OK || native != 1u)
        return 0u;
    uint32_t bytes = 0u;
    const uint8_t *rec = fx_z63_video_color_view_assist_record(&bytes, &gen);
    if (!rec || bytes != FX_Z63_VIDEO_COLOR_VA_BYTES)
        return 0u;
    const uint32_t offset = table == 0u ? 0u : (table == 1u ? 0x18u : 0x98u);
    s_va_published_slots[table] = (uint64_t)(uintptr_t)(rec + offset);
    return (uint64_t)(uintptr_t)&s_va_published_slots[table];
}

void vc_i_photo_log_stop(void)
{
    atomic_store_explicit(&s_photo_active, VC_VA_NONE, memory_order_release);
}

void vc_i_photo_log_reset(void)
{
    memset(s_photo_slots, 0, sizeof(s_photo_slots));
    atomic_store_explicit(&s_photo_active, VC_VA_NONE, memory_order_release);
    atomic_store_explicit(&s_photo_generation, 1u, memory_order_release);
}

FxResult fx_z63_video_color_photo_log_publish(const FxZ63PhotoLogCache *cache,
                                              uint32_t *generation_out)
{
    if (!cache || cache->enable > 1u || cache->reserved0 || cache->reserved1)
        return FX_ARGUMENT;
    if (!fx_z63_service_master_allowed())
        return FX_INTERRUPTED;
    if (!vc_i_lock_acquire())
        return FX_BUSY;
    uint32_t gen = atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    if (gen == UINT32_MAX) {
        vc_i_lock_release();
        return FX_BUDGET;
    }
    const uint32_t cur = atomic_load_explicit(&s_photo_active, memory_order_acquire);
    const uint32_t target = cur <= 1u ? (cur ^ 1u) : 0u;
    ++gen;
    s_photo_slots[target] = *cache;
    s_photo_slots[target].generation = gen;
    atomic_store_explicit(&s_photo_generation, gen, memory_order_release);
    atomic_store_explicit(&s_photo_active, target, memory_order_release);
    if (generation_out)
        *generation_out = gen;
    vc_i_lock_release();
    return FX_OK;
}

uint32_t fx_z63_video_color_photo_log_clear(void)
{
    if (!vc_i_lock_acquire())
        return atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    uint32_t gen = atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    if (gen != UINT32_MAX) {
        ++gen;
        atomic_store_explicit(&s_photo_generation, gen, memory_order_release);
    }
    atomic_store_explicit(&s_photo_active, VC_VA_NONE, memory_order_release);
    vc_i_lock_release();
    return gen;
}

const FxZ63PhotoLogCache *fx_z63_video_color_photo_log_active(uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    const uint32_t active = atomic_load_explicit(&s_photo_active, memory_order_acquire);
    return active <= 1u ? &s_photo_slots[active] : 0;
}
