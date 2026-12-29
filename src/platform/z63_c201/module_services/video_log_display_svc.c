/* camera.video.log_display v2 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 (log_display.c and the
 * camera.video.log_display section of sdk_services/z63_video_color.c). */
#include "video_color_internal.h"
#include "log_png.h"
#include "r3d_ne_addrs.h"
#include "r3d_ne_png.h"

extern uint64_t fx_z63_log_display_stock_label(const char *s, uint32_t slot, uint32_t group);
extern void fx_log_stock_index(const uint32_t *id, VcLogIndex *out);
#pragma weak fx_z63_log_display_menu_changed
#pragma weak fx_z63_video_color_ui_seq
#pragma weak fx_z63_menu3_lookup_mutex_by_option
extern void fx_z63_log_display_menu_changed(void);
extern uint32_t fx_z63_video_color_ui_seq(void);

static _Atomic uint32_t s_lock;
static FxZ63LogDisplayConfig s_staged;
static FxZ63LogDisplayConfig s_active;
static uint32_t s_staged_valid;
static _Atomic uint32_t s_display_state; /* bit 0 valid, bits 1..2 selected Log */
static _Atomic uint32_t s_generation = 1u;

static const struct { uint64_t at; uint32_t stock; } k_log_display_sites[] = {
    {Z63_VC_LOG_DISP_LABEL0_SITE, Z63_VC_LOG_DISP_LABEL0_STOCK},
    {Z63_VC_LOG_DISP_LABEL1_SITE, Z63_VC_LOG_DISP_LABEL1_STOCK},
    {Z63_VC_HUD_VALUE1_SITE, Z63_VC_HUD_VALUE1_STOCK},
    {Z63_VC_HUD_VALUE2_SITE, Z63_VC_HUD_VALUE2_STOCK},
    {Z63_VC_HUD_INDEX0_SITE, Z63_VC_HUD_INDEX0_STOCK},
    {Z63_VC_HUD_INDEX1_SITE, Z63_VC_HUD_INDEX1_STOCK},
    {Z63_VC_HUD_INDEX2_SITE, Z63_VC_HUD_INDEX2_STOCK},
    {Z63_VC_HUD_INDEX3_SITE, Z63_VC_HUD_INDEX3_STOCK},
    {Z63_VC_HUD_LV_SITE, Z63_VC_HUD_LV_STOCK},
};

static int lock_acquire(void)
{
    uint32_t idle = 0u;
    return atomic_compare_exchange_strong_explicit(
        &s_lock, &idle, 1u, memory_order_acquire, memory_order_relaxed);
}

static void lock_release(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
}

static int has_nul(const uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0u; i < bytes; ++i) {
        if (data[i] == 0u)
            return 1;
    }
    return 0;
}

static void clear_locked(uint32_t bump_generation)
{
    if (bump_generation &&
        atomic_load_explicit(&s_generation, memory_order_acquire) != UINT32_MAX) {
        atomic_fetch_add_explicit(&s_generation, 1u, memory_order_release);
    }
    atomic_store_explicit(&s_display_state, 0u, memory_order_release);
    s_staged_valid = 0u;
}

uint32_t fx_z63_log_display_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_log_display_sites / sizeof *k_log_display_sites); ++i) {
        const uint32_t r = fw_route(k_log_display_sites[i].at, k_log_display_sites[i].stock);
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

const FxZ63LogDisplayConfig *fx_z63_log_display_config(uint32_t *generation)
{
    if (generation)
        *generation = atomic_load_explicit(&s_generation, memory_order_acquire);
    if (!fx_z63_service_master_allowed())
        return 0;
    return atomic_load_explicit(&s_display_state, memory_order_acquire) ? &s_active : 0;
}

uint64_t fx_z63_log_display_label(const char *s, uint32_t slot, uint32_t group)
{
    if (group == 70u && (slot == 2u || slot == 3u) && s &&
        s[0] == 'N' && s[1] == '-' && s[2] == 'L' &&
        s[3] == 'o' && s[4] == 'g' && !s[5]) {
        uint32_t gen = 0u;
        const FxZ63LogDisplayConfig *cfg = fx_z63_log_display_config(&gen);
        if (cfg && cfg->selected && cfg->selected <= FX_Z63_LOG_CURVE_LOG3G10)
            s = (const char *)cfg->label[slot == 2u ? 0u : 1u];
    }
    return fx_z63_log_display_stock_label(s, slot, group);
}

/* Read the committed selection without retaining a mutable config pointer.
 * View Assist affects the image, not the recording format indicator. */
uint32_t fx_log_fill(void)
{
    uint32_t type = atomic_load_explicit(&s_display_state, memory_order_acquire) >> 1;
    if (!type || type != fx_z63_log_pipeline_active_type() ||
        !vc_i_log_format_active(FX_Z63_VIDEO_COLOR_FILE_H265_10))
        return 0u;
    return 0x7013u + 2u * type;
}

enum { R3D_HUD_FILL = 0x7019u, R3D_HUD_OUTLINE = 0x701au };

__attribute__((weak)) extern int fx_z63_r3d_ne_selected(void);

/* Tail call from the live-view file-type widget only. The stock setter
 * redraws on an ID change and the renderer caches decoded images by ID. */
void fx_z63_r3d_ne_hud(uint32_t item, uint32_t front, uint32_t back, uint32_t fill, uint32_t edge)
{
    if (item == 0x4bu && front == 1u && back == 0u && fill == 0x15d1u && edge == 0x15d2u &&
        fx_z63_app_ready() && fx_z63_service_master_allowed() &&
        fx_z63_r3d_ne_selected && fx_z63_r3d_ne_selected()) {
        fill = R3D_HUD_FILL;
        edge = R3D_HUD_OUTLINE;
    }
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    typedef void (*DrawPair)(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    ((DrawPair)(uintptr_t)Z63_R3D_HUD_DRAW)(item, front, back, fill, edge);
#else
    extern void fx_test_r3d_ne_hud_draw(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
    fx_test_r3d_ne_hud_draw(item, front, back, fill, edge);
#endif
}

/* Cached IDs can outlive the selection. Always resolve private IDs. */
static const unsigned char *png(uint32_t id, uint32_t *bytes)
{
#define ICON(n, data) case n: *bytes = sizeof(data); return data
    switch (id) {
    ICON(0x7015, slog3_fill);
    ICON(0x7016, slog3_outline);
    ICON(0x7017, log3g10_fill);
    ICON(0x7018, log3g10_outline);
    ICON(R3D_HUD_FILL, r3d_ne_fill);
    ICON(R3D_HUD_OUTLINE, r3d_ne_outline);
    default: return 0;
    }
#undef ICON
}

void fx_log_index(const uint32_t *id, VcLogIndex *out)
{
    const unsigned char *data = png(*id, &out->bytes);
    if (!data)
        return fx_log_stock_index(id, out);
    out->flags = 0x100u;
    out->data = data;
}

void fx_log_value(const uint32_t *obj, uint32_t kind, VcLogValue *out)
{
    if (!obj || !out || kind - 0xe700u > 2u)
        return;
    const uint32_t *field = obj + 0x94u / 4u + 3u * (kind - 0xe700u);
    if (field[0] != 1u || field[1] - 0x7015u > 3u)
        return;
    if (FW_AT(uint64_t, Z63_VC_HUD_INDEX_SLOT) != Z63_VC_HUD_INDEX_READY)
        return;
    uint32_t fill = fx_log_fill();
    if (!fill || (field[1] != fill && field[1] != fill + 1u))
        return;
    out->data = png(field[1], &out->bytes);
}

static FxResult log_display_call(FxPlatformOwner *owner, uint32_t op,
                                 const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a)
        return FX_ARGUMENT;
    if (op > FX_Z63_VIDEO_LOG_DISPLAY_STATUS || op == 1u)
        return FX_ARGUMENT;
    if (!lock_acquire())
        return FX_BUSY;

    FxResult result = FX_OK;
    int notify = 0;
    a->bytes = 0u;

    if (op == FX_Z63_VIDEO_LOG_DISPLAY_STATUS) {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63LogDisplayStatus status;
        status.generation = atomic_load_explicit(&s_generation, memory_order_acquire);
        status.flags = (atomic_load_explicit(&s_display_state, memory_order_acquire) ? 1u : 0u) |
                       (s_staged_valid ? 2u : 0u);
        memcpy(a->data, &status, sizeof(status));
        a->bytes = (uint32_t)sizeof(status);
        goto done;
    }

    if (!fx_z63_service_master_allowed()) {
        result = FX_INTERRUPTED;
        goto done;
    }

    if (op == FX_Z63_VIDEO_LOG_DISPLAY_CONFIG) {
        if (q->bytes != (uint32_t)sizeof(FxZ63LogDisplayConfig)) {
            result = FX_ARGUMENT;
            goto done;
        }
        FxZ63LogDisplayConfig cfg;
        memcpy(&cfg, q->data, sizeof(cfg));
        if (cfg.retired || cfg.flags || cfg.reserved ||
            cfg.selected > FX_Z63_LOG_CURVE_LOG3G10 ||
            !has_nul(cfg.label[0], FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES) ||
            !has_nul(cfg.label[1], FX_Z63_VIDEO_LOG_DISPLAY_LABEL_BYTES)) {
            result = FX_ARGUMENT;
            goto done;
        }
        s_staged = cfg;
        s_staged_valid = 1u;
    } else if (op == FX_Z63_VIDEO_LOG_DISPLAY_COMMIT) {
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        if (!s_staged_valid) {
            result = FX_STATE;
            goto done;
        }
        uint32_t gen = atomic_load_explicit(&s_generation, memory_order_acquire);
        if (gen == UINT32_MAX) {
            result = FX_BUDGET;
            goto done;
        }
        ++gen;
        s_active = s_staged;
        s_staged_valid = 0u;
        atomic_store_explicit(&s_generation, gen, memory_order_release);
        atomic_store_explicit(&s_display_state, 1u | (s_active.selected << 1), memory_order_release);
        a->value[0] = gen;
        notify = 1;
    } else {
        /* FX_Z63_VIDEO_LOG_DISPLAY_CLEAR */
        if (q->bytes) {
            result = FX_ARGUMENT;
            goto done;
        }
        clear_locked(1u);
        a->value[0] = atomic_load_explicit(&s_generation, memory_order_acquire);
        notify = 1;
    }

done:
    lock_release();
    if (notify && fx_z63_log_display_menu_changed)
        fx_z63_log_display_menu_changed();
    return result;
}

static void log_display_stop(void)
{
    if (!lock_acquire())
        return;
    clear_locked(1u);
    lock_release();
}

void fx_z63_log_display_reset(void)
{
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
    memset(&s_staged, 0, sizeof(s_staged));
    memset(&s_active, 0, sizeof(s_active));
    s_staged_valid = 0u;
    atomic_store_explicit(&s_display_state, 0u, memory_order_release);
    atomic_store_explicit(&s_generation, 1u, memory_order_release);
}

#include "../native_menus/video_native_pages.h"
#include "../native_menus/menu3_registry.h"
#include "../z63_c201_addrs.h"
#include "af_overlay_addrs.h"
#include "photo_tools_addrs.h"

/* Native 0x117 Tone Mode callbacks (S-Log3 / Log3G10 beside N-Log). */
static uint32_t s_vn_text_slog3;
static uint32_t s_vn_text_log3g10;
static uint32_t s_vn_text_help;

static int vn_tone_master_on(void *owner)
{
    (void)owner;
    /* R3D and ProRes own their rows independently. Only the Log rows require LUT. */
    return fx_z63_port_master_on() && fx_z63_app_ready();
}

static int vn_tone_record_busy(void *owner)
{
    (void)owner;
    return fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE;
}

static uint32_t vn_tone_get_setting(uint32_t key)
{
    uint32_t val = 0u;
    return fx_z63_tone_state(key, &val, 0) == FX_OK ? val : 0u;
}

static uint32_t vn_tone_get_file_type(void *owner)
{
    (void)owner;
    return vn_tone_get_setting(FX_Z63_TONE_KEY_FILE_TYPE);
}

static int vn_tone_logs_mask(void *owner)
{
    (void)owner;
    if (!video_feature_on(Z63_FEATURE_VIDEO_COLOR_LUT))
        return 0;
    /* Hide custom Log rows when videocol has neither published view state nor registered menu3 options. */
    if (fx_z63_video_color_ui_seq && fx_z63_video_color_ui_seq() == 0u &&
        (!fx_z63_menu3_lookup_mutex_by_option ||
         (!fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE, 1u, Z63_VN_TONE_EXTRA_B, 0) &&
          !fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_TONE, 1u, Z63_VN_TONE_EXTRA_B2, 0))))
        return 0;
    /* Custom Log rows ride tone 2 only on proven H.265 10-bit path. */
    return vn_tone_get_setting(FX_Z63_TONE_KEY_FILE_TYPE) == FX_Z63_VIDEO_COLOR_FILE_H265_10
        ? 0x6 : 0;
}

static uint32_t vn_tone_logs_current(void *owner)
{
    (void)owner;
    FxZ63VideoColorView view;
    if (!fx_z63_video_color_ui_view(&view))
        return 0u;
    return view.log_type <= FX_Z63_LOG_CURVE_LOG3G10 ? view.log_type : 0u;
}

static int vn_tone_logs_select(void *owner, uint32_t log_id)
{
    (void)owner;
    if (log_id != FX_Z63_LOG_CURVE_SLOG3 && log_id != FX_Z63_LOG_CURVE_LOG3G10)
        return 0;
    return fx_z63_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG, log_id);
}

static int vn_tone_logs_stock_tone(void *owner, uint32_t tone)
{
    (void)owner;
    if (tone > FX_Z63_VIDEO_COLOR_TONE_LOG)
        return 0;
    if (tone == FX_Z63_VIDEO_COLOR_TONE_LOG)
        return fx_z63_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_SELECT_LOG,
                                             FX_Z63_LOG_CURVE_NLOG);
    return fx_z63_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_STOCK, tone);
}

static uint32_t vn_tone_logs_option_text_id(void *owner, uint32_t option_index)
{
    (void)owner;
    if (option_index == 1u) return s_vn_text_slog3;
    if (option_index == 2u) return s_vn_text_log3g10;
    return 0u;
}

static uint32_t vn_tone_logs_help_text_id(void *owner)
{
    (void)owner;
    return s_vn_text_help;
}

static int vn_tone_logs_has_own_page(void *owner)
{
    (void)owner;
    return 1;
}

static int vn_tone_logs_badge_label(void *owner, uint32_t log_id, char *out, uint32_t cap)
{
    (void)owner;
    if (!out || cap < 8u) return 0;
    if (log_id == FX_Z63_LOG_CURVE_SLOG3) {
        memcpy(out, "S-Log3", 7u);
        return 1;
    }
    if (log_id == FX_Z63_LOG_CURVE_LOG3G10) {
        memcpy(out, "Log3G10", 8u);
        return 1;
    }
    return 0;
}

static void vn_tone_logs_refresh_view(void *owner, uint32_t file_type)
{
    (void)owner; (void)file_type;
    (void)fx_z63_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
}

__attribute__((weak)) extern void fx_z63_video_native_set_callbacks(
    const FxZ63VideoNativeCallbacks *cbs);
__attribute__((weak)) extern void fx_z63_menu3_set_providers(
    FxZ63Menu3FactsFn facts_fn, FxZ63Menu3GateFn gate_fn);
__attribute__((weak)) extern uint32_t fx_z63_ai_model_peek(int *active);

/* The C2.01 single-value getter also returns zero on failure. Its underlying
 * status-returning DSID reader distinguishes that from a real zero. */
static int m3_setting(uint32_t key, uint32_t *value)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    const uint32_t rc = ((uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_VC_VIDEO_GET)(key, value);
#else
    extern uint32_t fx_z63_vc_native_get(uint32_t, uint32_t *);
    const uint32_t rc = fx_z63_vc_native_get(key, value);
#endif
    return rc == 1u && *value != UINT32_MAX;
}

static int m3_read_facts(FxZ63Menu3Facts *out, uint32_t requested)
{
    if (!out || !fx_z63_app_ready()) return 0;
    const uint32_t record = M3_COND_BIT(FX_Z63_M3_COND_RECORDING_IDLE) | M3_COND_BIT(FX_Z63_M3_COND_RECORDING_ACTIVE);
    const uint32_t file = M3_COND_BIT(FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ) | M3_COND_BIT(FX_Z63_M3_COND_VIDEO_FILE_TYPE_MASK);
    const uint32_t tone = M3_COND_BIT(FX_Z63_M3_COND_VIDEO_TONE_EQ) | M3_COND_BIT(FX_Z63_M3_COND_VIDEO_TONE_MASK);
    const uint32_t area = M3_COND_BIT(FX_Z63_M3_COND_PHOTO_AREA_EQ) | M3_COND_BIT(FX_Z63_M3_COND_PHOTO_AREA_MASK);
    if (requested & M3_COND_BIT(FX_Z63_M3_COND_MASTER_ON)) {
        out->master_on = fx_z63_port_master_on() != 0;
        out->valid_mask |= M3_COND_BIT(FX_Z63_M3_COND_MASTER_ON);
    }
    if (requested & record) {
        const uint32_t phase = fx_z63_recording_phase();
        out->recording_active = phase != FX_Z63_RECORDING_IDLE;
        if (phase <= FX_Z63_RECORDING_FINISHING) out->valid_mask |= record;
    }
    if ((requested & (file | tone)) && fx_z63_tone_state(FX_Z63_TONE_KEY_FILE_TYPE, &out->video_file_type, 0) == FX_OK &&
        out->video_file_type < 32u) {
        out->valid_mask |= file;
        const uint32_t key = out->video_file_type == FX_Z63_VIDEO_COLOR_FILE_H265_10
            ? FX_Z63_TONE_KEY_TONE_H265 : FX_Z63_TONE_KEY_TONE_PRORES;
        if ((requested & tone) && fx_z63_tone_state(key, &out->video_tone, 0) == FX_OK && out->video_tone < 32u)
            out->valid_mask |= tone;
    }
    if ((requested & area) && m3_setting(Z63_PT_KEY_IMAGE_AREA, &out->photo_area) && out->photo_area < 32u)
        out->valid_mask |= area;
    if ((requested & M3_COND_BIT(FX_Z63_M3_COND_PHOTO_QUALITY_EQ)) && m3_setting(Z63_PT_KEY_QUALITY, &out->photo_quality))
        out->valid_mask |= M3_COND_BIT(FX_Z63_M3_COND_PHOTO_QUALITY_EQ);
    if ((requested & M3_COND_BIT(FX_Z63_M3_COND_AF_MODE_EQ)) && m3_setting(Z63_AF_OVL_FOCUS_KEY, &out->af_mode))
        out->valid_mask |= M3_COND_BIT(FX_Z63_M3_COND_AF_MODE_EQ);
    if ((requested & M3_COND_BIT(FX_Z63_M3_COND_AF_SUBJECT_EQ)) && fx_z63_ai_model_peek) {
        int active = 0;
        out->af_subject = fx_z63_ai_model_peek(&active);
        if (active && out->af_subject != UINT32_MAX) out->valid_mask |= M3_COND_BIT(FX_Z63_M3_COND_AF_SUBJECT_EQ);
    }
    if (requested & M3_COND_BIT(FX_Z63_M3_COND_LOCALE_EQ)) {
        const volatile uint8_t *p = fw_view(Z63_C201_LOCALE_ADDR, sizeof(uint32_t));
        if (p) {
            out->locale = *(const volatile uint32_t *)(const volatile void *)p;
            if (out->locale != UINT32_MAX) out->valid_mask |= M3_COND_BIT(FX_Z63_M3_COND_LOCALE_EQ);
        }
    }
    return 1;
}

#ifdef FX_CARD_PORT_INPUTS
extern int fx_z63_gate_code_bit(uint32_t, uint32_t *) __attribute__((weak));
extern int fx_z63_menu2_gate(struct FxZ63FeatureState *, uint32_t, const int *) __attribute__((weak));
#endif

static int m3_read_gate(uint32_t code)
{
    if (!fx_z63_app_ready() || !code) return -1;
#ifdef FX_CARD_PORT_INPUTS
    FxPortState *s = fx_port_state();
    if (!s || !s->feature_state || !fx_z63_gate_code_bit || !fx_z63_menu2_gate) return -1;
    if (!fx_z63_gate_code_bit(code, 0) && code != Z63_FEATURE_DEBUG_BRIDGE && code != Z63_FEATURE_CARD_WRITE) {
        int on = fx_z63_menu2_gate(s->feature_state, code, 0);
        return on < 0 ? -1 : (on && fx_z63_service_master_allowed());
    }
#endif
    return video_feature_on(code);
}

void fx_z63_video_color_bind_native(uint32_t text_slog3, uint32_t text_log3g10,
                                    uint32_t text_help)
{
    if (fx_z63_menu3_set_providers)
        fx_z63_menu3_set_providers(m3_read_facts, m3_read_gate);
    if (!fx_z63_video_native_set_callbacks)
        return;
    s_vn_text_slog3 = text_slog3;
    s_vn_text_log3g10 = text_log3g10;
    s_vn_text_help = text_help;
    FxZ63VideoNativeCallbacks cbs;
    memset(&cbs, 0, sizeof(cbs));
    cbs.is_master_on = vn_tone_master_on;
    cbs.is_record_busy = vn_tone_record_busy;
    cbs.get_setting = vn_tone_get_setting;
    cbs.get_file_type = vn_tone_get_file_type;
    cbs.logs_mask = vn_tone_logs_mask;
    cbs.logs_current = vn_tone_logs_current;
    cbs.logs_select = vn_tone_logs_select;
    cbs.logs_stock_tone = vn_tone_logs_stock_tone;
    cbs.logs_option_text_id = vn_tone_logs_option_text_id;
    cbs.logs_help_text_id = vn_tone_logs_help_text_id;
    cbs.logs_has_own_page = vn_tone_logs_has_own_page;
    cbs.logs_badge_label = vn_tone_logs_badge_label;
    cbs.logs_refresh_view = vn_tone_logs_refresh_view;
    cbs.own_page_id = Z63_VN_OWN_PAGE_DEFAULT;
    fx_z63_video_native_set_callbacks(&cbs);
}

const FxZ63ModuleService fx_z63_video_log_display_service = {
    .call = log_display_call,
    .stop = log_display_stop,
};
