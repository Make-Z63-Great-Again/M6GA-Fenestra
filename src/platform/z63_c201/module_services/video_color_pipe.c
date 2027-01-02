/* camera.video.color v2 route table, clean-room log pipeline, View Assist
 * double-buffer, and independent photo_log cache helper. */
#include "video_color_internal.h"
#include "color_observe.h"
#if defined(FX_FREESTANDING) && defined(__aarch64__) && defined(FX_CARD_PORT_INPUTS)
_Atomic uint32_t fx_color_obs[CO_COUNT];
ColorReport color_report;
#endif

extern uint32_t fx_z63_log_stock_nctg_tag(void *src, void *dst);
extern uint32_t fx_z63_log_stock_nctg_name(void *src, void *dst);
extern void *fx_z63_log_stock_colr_copy(void *dst, const void *src, uint32_t bytes);

#ifdef FX_CARD_PORT_INPUTS
typedef struct {
    uint64_t gate;
    uint32_t site, before, link, reserved;
} FxPortRoute;
#include "card_port_routes.h"
#endif

/* ------------------------------------------------------------------ */
/* Route verification table (13 sites owned by video_color_svc)        */
/* ------------------------------------------------------------------ */

static const struct { uint64_t at; uint32_t stock; } k_vc_sites[] = {
    {Z63_VC_LOG_RGB_COPY_SITE,  Z63_VC_LOG_RGB_COPY_STOCK},
    {Z63_VC_LOG_NLG_A_SITE,     Z63_VC_LOG_NLG_A_STOCK},
    {Z63_VC_LOG_NLG_B_SITE,     Z63_VC_LOG_NLG_B_STOCK},
    {Z63_VC_LOG_M1_SITE0,       Z63_VC_LOG_M1_STOCK0},
    {Z63_VC_LOG_M1_SITE1,       Z63_VC_LOG_M1_STOCK1},
    {Z63_VC_LOG_COLR_COPY_SITE,         Z63_VC_LOG_COLR_COPY_STOCK},
    {Z63_VC_LOG_COLR_COPY_H265_4K_SITE, Z63_VC_LOG_COLR_COPY_H265_4K_STOCK},
    {Z63_VC_LOG_COLR_COPY_PRORES_SITE,  Z63_VC_LOG_COLR_COPY_PRORES_STOCK},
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

int vc_i_live_log_detect(void)
{
    if (!fx_z63_app_ready())
        return FX_Z63_LOG_CURVE_ERR_MAPPING;
    for (unsigned i = 0; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i)
        if (FW_AT(uint32_t, k_vc_sites[i].at) != k_vc_sites[i].stock)
            return vc_i_log_hooks_ready() ? (int)fx_z63_log_pipeline_active_type()
                                          : FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    return FX_Z63_LOG_CURVE_NLOG;
}

/* A BL to another owner is not a usable copy hook. Check the installed PIE
 * veneer against the generated route table before publishing any rows. */
int vc_i_log_hooks_ready(void)
{
#ifndef FX_CARD_PORT_INPUTS
    return 0;
#else
    if (fx_z63_video_color_routes_check(0) != FW_ROUTE_READY)
        return 0;
    /* Verify the three curve copies, both M1 calls and the MOV payload copy. */
    for (unsigned i = 0; i < FX_Z63_LOG_CURVE_SLOT_COUNT + 3u; ++i) {
        const uint64_t site = k_vc_sites[i].at;
        const uint32_t word = FW_AT(uint32_t, site);
        if (word >> 26 != 0x25u)
            return 0;
        const int32_t delta = (int32_t)(word << 6) >> 4;
        const uint64_t target = (uint64_t)((int64_t)site + delta);
        const volatile uint32_t *v = (const volatile uint32_t *)fw_view(target, 24u);
        if (!v || (target & 7u) || v[0] != 0xa9bf47f0u ||
            v[1] != 0x58000070u || v[2] != 0xd61f0200u)
            return 0;
        const uint64_t gate = v[4] | ((uint64_t)v[5] << 32);
        const size_t count = sizeof fx_card_port_routes / sizeof fx_card_port_routes[0];
        size_t j = 0;
        while (j < count && fx_card_port_routes[j].site != site)
            ++j;
        if (j == count || !gate || !fx_card_port_routes[j].link || fx_card_port_routes[j].gate != gate ||
            fx_card_port_routes[j].before != k_vc_sites[i].stock)
            return 0;
    }
    return 1;
#endif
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

/* File type in the upper bits, Log type in the low byte. */
static _Atomic uint32_t s_active_log;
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

static uint32_t record_log_type(uint32_t file_type)
{
    const uint32_t active = atomic_load_explicit(&s_active_log, memory_order_acquire);
    if ((active >> 8) != file_type || !vc_i_log_format_active(file_type))
        return FX_Z63_LOG_CURVE_NLOG;
    return active & 0xffu;
}

void fx_z63_log_m1_post(void *ctx)
{
    CO_HIT(CO_M1_IN);
    const uint32_t type = record_log_type(FX_Z63_VIDEO_COLOR_FILE_H265_10);
    if ((type != FX_Z63_LOG_CURVE_SLOG3 && type != FX_Z63_LOG_CURVE_LOG3G10) || !ctx)
        return;
    if (vc_i_rgb_pending(type)) {
        CO_SET(CO_GAMUT, 256u | type);
        return;
    }
    const uint8_t *base = (const uint8_t *)ctx;
    const uint8_t *cfg = *(const uint8_t *const *)(base + 0x40u);
    uint8_t *out = *(uint8_t *const *)(base + 0xa0u);
    if (!cfg || !out)
        return;
    if (*(const uint32_t *)(cfg + 0xb8u) == 0u)
        return;
    CO_HIT(CO_M1);
    CO_SET(CO_GAMUT, type);
    fx_z63_log_m1_transform_3x3((int16_t *)(out + 0x12u), type);
}

void *fx_z63_log_colr_copy_gate(void *dst, const void *src, uint32_t bytes)
{
    CO_HIT(CO_COLR_IN);
    void *result = fx_z63_log_stock_colr_copy(dst, src, bytes);
    if (!dst || !src || (bytes != 10u && bytes != 11u) || !fx_z63_recording_session() ||
        (record_log_type(FX_Z63_VIDEO_COLOR_FILE_H265_10) == FX_Z63_LOG_CURVE_NLOG &&
         record_log_type(FX_Z63_VIDEO_COLOR_FILE_PRORES) == FX_Z63_LOG_CURVE_NLOG))
        return result;

    uint8_t *colr = dst;
    if (memcmp(colr, bytes == 10u ? "nclc" : "nclx", 4u) == 0) {
        /* These Log/gamut pairs use Nikon's private name and unspecified CICP. */
        static const uint8_t unspecified[] = {0u, 2u, 0u, 2u, 0u, 2u};
        CO_HIT(CO_COLR);
        memcpy(colr + 4u, unspecified, sizeof(unspecified));
    }
    return result;
}

uint32_t fx_z63_log_prores_kc_filter(uint32_t key_count)
{
    const uint32_t type = record_log_type(FX_Z63_VIDEO_COLOR_FILE_PRORES);
    if (type == FX_Z63_LOG_CURVE_LOG3G10 && key_count == 3u)
        return 2u;
    return key_count;
}

const void *fx_z63_log_prores_copy_filter(const void *src, uint64_t *len_inout)
{
    const uint32_t type = record_log_type(FX_Z63_VIDEO_COLOR_FILE_PRORES);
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
    if (!is_nlog_label(src))
        return src;
    const uint32_t type = record_log_type(FX_Z63_VIDEO_COLOR_FILE_H265_10);
    if (type == FX_Z63_LOG_CURVE_SLOG3)
        return k_label_slog3;
    if (type == FX_Z63_LOG_CURVE_LOG3G10)
        return k_label_log3g10;
    return src;
}

uint32_t fx_z63_log_nctg_tone_tag(void *src, void *dst)
{
    const uint32_t rc = fx_z63_log_stock_nctg_tag(src, dst);
    const uint32_t type = record_log_type(FX_Z63_VIDEO_COLOR_FILE_H265_10);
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
    const uint32_t type = record_log_type(FX_Z63_VIDEO_COLOR_FILE_H265_10);
    const char *label = 0;
    if (dst && type == FX_Z63_LOG_CURVE_SLOG3)
        label = k_label_slog3;
    else if (dst && type == FX_Z63_LOG_CURVE_LOG3G10)
        label = k_label_log3g10;
    if (label) {
        CO_HIT(CO_NCTG);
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

void fx_z63_log_pipeline_sync(uint32_t type, uint32_t file_type)
{
    const uint32_t clean = (type == FX_Z63_LOG_CURVE_SLOG3 ||
                            type == FX_Z63_LOG_CURVE_LOG3G10)
                               ? type : FX_Z63_LOG_CURVE_NLOG;
    const int install = clean != FX_Z63_LOG_CURVE_NLOG;
    atomic_store_explicit(&s_active_log, install ? (file_type << 8) | clean : 0u,
                          memory_order_release);
    if (!install)
        atomic_store_explicit(&s_prores_key_short, 0u, memory_order_release);
    swap_ram_fn_ptr(Z63_VC_NCTG_DESC17_FN, Z63_VC_NCTG_STOCK_TAG,
                    (uint64_t)(uintptr_t)&fx_z63_log_nctg_tone_tag, install);
    swap_ram_fn_ptr(Z63_VC_NCTG_DESC56_FN, Z63_VC_NCTG_STOCK_NAME,
                    (uint64_t)(uintptr_t)&fx_z63_log_nctg_pc_name, install);
}

uint32_t fx_z63_log_pipeline_active_type(void)
{
    const uint32_t type = vc_i_live_log_type();
    return type ? type : atomic_load_explicit(&s_active_log, memory_order_acquire) & 0xffu;
}

void vc_i_pipe_reset(void)
{
    atomic_store_explicit(&s_active_log, 0u, memory_order_release);
    atomic_store_explicit(&s_prores_key_short, 0u, memory_order_release);
}

/* ------------------------------------------------------------------ */
/* View Assist double-buffered slot & independent photo_log cache      */
/* ------------------------------------------------------------------ */

static struct {
    uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES];
    uint64_t slots[3];
    uint32_t hash;
    uint32_t file_type;
} s_va_records[2];
static uint32_t s_va_next;
static _Atomic uint32_t s_va_active = VC_VA_NONE;
static _Atomic uint32_t s_va_generation = 1u;
static _Atomic uint32_t s_pure_log_type;

static FxZ63PhotoLogCache s_photo_slots[2];
static _Atomic uint32_t s_photo_active = VC_VA_NONE;
static _Atomic uint32_t s_photo_generation = 1u;

uint32_t vc_i_va_active_get(void)
{
    return atomic_load_explicit(&s_va_active, memory_order_acquire);
}

static int va_selection_enabled(void)
{
    const volatile uint8_t *index = fw_view(Z63_VC_VA_INDEX_BYTE, 1u);
    const volatile uint32_t *variant = (const volatile uint32_t *)fw_view(Z63_VC_VA_VARIANT_WORD, 4u);
    CO_SET(CO_VA_NATIVE, 256u);
    if (!index || *index > 1u || !variant || *variant > 1u)
        return 0u;
    uint32_t native = 0u;
    if (fx_z63_tone_state(FX_Z63_TONE_KEY_VIEW_ASSIST, &native, 0) != FX_OK) {
        CO_SET(CO_VA_NATIVE, 257u);
        return 0u;
    }
    CO_SET(CO_VA_NATIVE, 512u | (native & 255u));
    if (native != 1u)
        return 0u;
    return 1;
}

static void va_switch(uint32_t next)
{
    const uint32_t old = atomic_exchange_explicit(&s_va_active, next, memory_order_release);
    atomic_fetch_add_explicit(&s_va_generation, 1u, memory_order_release);
    CO_SET(CO_VA_HASH, 0u);
    if (old == next)
        return;
    /* Stock caches the display index, not the record generation. Request one reload
     * after publishing or withdrawing a record, including after tone rollback. */
    const uint32_t slot = next <= 1u ? next : old;
    uint32_t file;
    if (slot > 1u ||
        (!vc_i_movie_context() && !vc_i_movie_rebuild()) ||
        fx_z63_tone_state(FX_Z63_TONE_KEY_FILE_TYPE, &file, 0) != FX_OK ||
        file != s_va_records[slot].file_type || !va_selection_enabled())
        return;
    const volatile uint8_t *cache = fw_view(Z63_VC_VA_CACHE_BYTE, 1u);
    if (cache && fw_writable(Z63_VC_VA_CACHE_BYTE, 1u))
        *(volatile uint8_t *)cache = UINT8_MAX;
}

void vc_i_va_publish_staged(uint32_t file_type, const uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES])
{
    const uint32_t target = s_va_next;
    s_va_next ^= 1u;
    uint8_t *dst = s_va_records[target].record;
    memcpy(dst, record, FX_Z63_VIDEO_COLOR_VA_BYTES);
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < FX_Z63_VIDEO_COLOR_VA_BYTES; ++i)
        hash = (hash ^ dst[i]) * 16777619u;
    s_va_records[target].hash = hash;
    s_va_records[target].file_type = file_type;
    s_va_records[target].slots[0] = (uintptr_t)dst;
    s_va_records[target].slots[1] = (uintptr_t)(dst + 0x18u);
    s_va_records[target].slots[2] = (uintptr_t)(dst + 0x98u);
    va_switch(target);
}

void vc_i_va_clear_active(void)
{
    va_switch(VC_VA_NONE);
}

void vc_i_va_restore_active(uint32_t old_va_active)
{
    va_switch(old_va_active);
}

void vc_i_va_reset(void)
{
    s_va_next = 0u;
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
    return active <= 1u ? s_va_records[active].record : 0;
}

uint64_t fx_z63_view_assist_table(uint32_t table)
{
    CO_HIT(CO_VA_IN);
    const uint32_t active = vc_i_va_active_get();
    if (active > 1u || table >= 3u || !vc_i_table_context(s_va_records[active].file_type))
        return 0u;
    if (!va_selection_enabled())
        return 0u;
    CO_SET(CO_VA_HASH, s_va_records[active].hash);
    CO_HIT(CO_VA);
    return (uintptr_t)&s_va_records[active].slots[table];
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

static uint32_t photo_log_clear_locked(void)
{
    uint32_t gen = atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    if (gen != UINT32_MAX) {
        ++gen;
        atomic_store_explicit(&s_photo_generation, gen, memory_order_release);
    }
    atomic_store_explicit(&s_photo_active, VC_VA_NONE, memory_order_release);
    return gen;
}

uint32_t fx_z63_video_color_photo_log_clear(void)
{
    if (!vc_i_lock_acquire())
        return atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    const uint32_t gen = photo_log_clear_locked();
    vc_i_lock_release();
    return gen;
}

/* camera.video.photo_log v1 publishes a cache, distinct from camera.photo.log SET. */
static FxResult video_photo_log_call(FxPlatformOwner *owner, uint32_t op,
                                     const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !q || !a)
        return FX_ARGUMENT;
    a->bytes = 0u;
    if (op == 1u && !q->bytes) {
        if (!vc_i_lock_acquire())
            return FX_BUSY;
        a->value[0] = photo_log_clear_locked();
        vc_i_lock_release();
        return FX_OK;
    }
    FxZ63PhotoLogCache cache;
    if (op || q->bytes != sizeof(cache))
        return FX_ARGUMENT;
    memcpy(&cache, q->data, sizeof(cache));
    if (cache.enable && !video_feature_on(Z63_FEATURE_VIDEO_COLOR_LUT))
        return FX_CAPABILITY;
    uint32_t gen = 0u;
    FxResult result = fx_z63_video_color_photo_log_publish(&cache, &gen);
    a->value[0] = gen;
    return result;
}

const FxZ63ModuleService fx_z63_video_photo_log_service = {
    .call = video_photo_log_call, .stop = vc_i_photo_log_stop,
};

const FxZ63PhotoLogCache *fx_z63_video_color_photo_log_active(uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_photo_generation, memory_order_acquire);
    const uint32_t active = atomic_load_explicit(&s_photo_active, memory_order_acquire);
    return active <= 1u ? &s_photo_slots[active] : 0;
}
