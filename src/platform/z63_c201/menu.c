/* Setup page, Fenestra gate control page, and Item 51 native video menus for C2.01. */
#include "fenestra_memory.h"
#include "fenestra_native_font.h"
#include "fenestra_native_menu.h"
#include "fenestra_gate.h"
#include "port.h"
#include "menu_layout.h"
#include "photo_menu.h"
#include "photo_tools.h"
#include "photo_enhance_menu.h"
#include "nraw.h"
#include "h265_quality.h"
#include "wav_shutter.h"
#include "sound_layout.h"
#include "item51_runtime.h"
#include "log_interlock.h"
#include "nlog_nr_runtime.h"
#include "view_assist_runtime.h"
#include "ai_menu.h"
#include "pixel_shift.h"
#include "pixel_shift_menu.h"
#include "prores.h"
#include "imenu.h"
#include "z63_feature_catalog.h"
#include "zh_font_loader.h"
#include "af_overlay.h"
#include "af_overlay_menu.h"
#include "dehaze.h"
#include "save_diag.h"
#include "../../card_boot_native.h"

extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void);

enum {
    SETUP_PAGE = 690u,
    VIDEO_PAGE = 0x10Au,
    MONITOR_PAGE = 0x193u,
    FENESTRA_PAGE = 0x7000u,
    H265_OPTION_PAGE = 0x7004u,
    NRAW_OPTION_PAGE = 0x7005u,
    DESQ_OPTION_PAGE = 0x7006u,
    PHOTO_CATEGORY_PAGE = 0x7014u,
    VIDEO_CATEGORY_PAGE = 0x7015u,
    FOCUS_CATEGORY_PAGE = 0x7016u,
    SYSTEM_CATEGORY_PAGE = 0x7017u,
    WAV_OPTION_PAGE = 0x7008u,
    NLONR_OPTION_PAGE = 0x7009u,
    LOG_OPTION_PAGE = 0x700Au,
    VA_OPTION_PAGE = 0x700Bu,
    BL_OPTION_PAGE = 0x700Cu,
    PRORES_OPTION_PAGE = 0x7007u,
    LUT_OPTION_PAGE = 0x7019u,
    LUT_SETTINGS_PAGE = 0x701Bu,
    WAVEFORM_SETTINGS_PAGE = 0x701Du,
    STOCK_ROWS = 50u,
    MONITOR_STOCK_ROWS = FX_Z63_MONITOR_STOCK_ROWS,
    MONITOR_BL_ROW = 29u,
    MONITOR_BL_ROW_ID = 0x3487u,
    BL_EVENT_COUNT = 23u,
    MONITOR_VIEW_ASSIST_ROW = FX_Z63_MONITOR_VIEW_ASSIST_ROW,
    DONOR_ROW = 47u,
    NRAW_DONOR_ROW = 9u,
    FENESTRA_TEXT = 3285u,
    MASTER_SWITCH_TEXT,
    MASTER_STATUS_TEXT,
    RESTORE_FACTORY_TEXT,
    BACK_TEXT,
    H265_ROW_TEXT,
    NRAW_ROW_TEXT,
    DESQ_ROW_TEXT,
    PRORES_ROW_TEXT,
    H265_TITLE_TEXT,
    NRAW_TITLE_TEXT,
    DESQ_TITLE_TEXT,
    PRORES_TITLE_TEXT,
    H265_OPT_TEXT,
    PRORES_OPT_TEXT = H265_OPT_TEXT + 5u,
    NRAW_OPT_TEXT = PRORES_OPT_TEXT + 4u,
    DESQ_OPT_TEXT = NRAW_OPT_TEXT + 4u,
    OG_OPT_TEXT = FX_Z63_ITEM51_OG_TEXT_BASE,
    WAV_TITLE_TEXT = 3327u,
    WAV_ROW_TEXT,
    WAV_OPT_TEXT,
    BL_ROW_TEXT = 3334u,
    BL_TITLE_TEXT,
    BL_OFF_TEXT,
    BL_ON_TEXT,
    LOG_ROW_TEXT = 3338u,
    LOG_TITLE_TEXT,
    NLONR_TITLE_TEXT,
    VA_TITLE_TEXT,
    LOG_OPT_TEXT,
    NLONR_OPT_TEXT = LOG_OPT_TEXT + FX_Z63_LOG_COUNT,
    VA_OPT_TEXT = NLONR_OPT_TEXT + FX_Z63_NLOG_NR_COUNT,
    SDR_MODE_TEXT = 3351u,
    SDR_TITLE_TEXT,
    SDR_OPT_TEXT,
    AREA_43_TEXT = SDR_OPT_TEXT + 2u,
    AREA_239_TEXT,
    AREA_XPAN_TEXT,
    RAW_UNCROP_ROW_TEXT,
    EXT_TEXT_BASE = 3368u,
    EXT_TEXT_END = EXT_TEXT_BASE + 56u,
    CAT_PHOTO_TEXT = EXT_TEXT_END + 5u,
    CAT_VIDEO_TEXT,
    CAT_FOCUS_TEXT,
    CAT_SYSTEM_TEXT,
    CAT_PHOTO_TITLE_TEXT,
    CAT_VIDEO_TITLE_TEXT,
    CAT_FOCUS_TITLE_TEXT,
    CAT_SYSTEM_TITLE_TEXT,
    CAT_ROW_TEXT_BASE,
    CAT_ROW_TEXT_SLOTS = 32u,
    CAT_ROW_TEXT_END = CAT_ROW_TEXT_BASE + CAT_ROW_TEXT_SLOTS,
    VIDEO_HELP = CAT_ROW_TEXT_END,
    VIDEO_HELP_END = VIDEO_HELP + 5u,
    THERMAL_SWITCH_TEXT = 3480u,
    LUT_ROW_TEXT = 3482u,
    LUT_TITLE_TEXT,
    LUT_OFF_TEXT,
    LUT_OPT_TEXT,
    LUT_SETTINGS_TEXT = LUT_OPT_TEXT + FX_Z63_LUT3D_SLOTS,
    LUT_SETTINGS_TITLE_TEXT,
    LUT_STRENGTH_OPT_TEXT,
    LUT_KIND_OPT_TEXT = LUT_STRENGTH_OPT_TEXT + 4u,
    LUT_MODE_OPT_TEXT = LUT_KIND_OPT_TEXT + FX_Z63_LUT3D_KIND_COUNT,
    LUT_PHOTO_LOG_TEXT = LUT_MODE_OPT_TEXT + FX_Z63_VA_MODE_COUNT,
    LUT_TEXT_END = LUT_PHOTO_LOG_TEXT + 2u,
    CAT_ROW_TEXT_EXTRA = LUT_TEXT_END,
    ONE_CLICK_TEXT = 3478u,
    THANKS_TEXT = 3479u,
    TEXT_BANK_END = 3670u,
};
_Static_assert(LUT_ROW_TEXT == 3482u && LUT_TEXT_END <= TEXT_BANK_END,
               "LUT texts must use the reserved tail of the menu bank");
_Static_assert(THERMAL_SWITCH_TEXT == 3480u && THERMAL_SWITCH_TEXT < LUT_ROW_TEXT,
               "thermal text must follow the reserved C4 WAV text block");
_Static_assert(OG_OPT_TEXT == DESQ_OPT_TEXT + 8u, "Open Gate text IDs follow Desqueeze");
_Static_assert(OG_OPT_TEXT + FX_Z63_ITEM51_OG_TEXT_COUNT == WAV_TITLE_TEXT,
               "Open Gate text IDs fit before WAV title");
_Static_assert(RAW_UNCROP_ROW_TEXT + 1u == FX_Z63_AI_TEXT_ROW,
               "photo text IDs fit before AI text IDs");
_Static_assert(EXT_TEXT_END == FX_Z63_AF_OVERLAY_TEXT_BASE,
               "AF overlay text IDs follow the extension rows");
_Static_assert(FX_Z63_AF_OVERLAY_TEXT_BASE + FX_Z63_AF_OVERLAY_TEXT_COUNT == CAT_PHOTO_TEXT,
               "category text IDs follow AF overlay text IDs");
#define FEATURE_HELP_TEXT_BASE (CAT_ROW_TEXT_EXTRA + 1u)
#define FEATURE_HELP_TEXT_COUNT (Z63_FEATURE_DEHAZE + 1u)
#define FEATURE_HELP_TEXT_END (FEATURE_HELP_TEXT_BASE + FEATURE_HELP_TEXT_COUNT)
#define MAIN_HELP_TEXT_BASE FEATURE_HELP_TEXT_END
#define MAIN_HELP_TEXT_END (MAIN_HELP_TEXT_BASE + 10u)
#define LUT_PREV_TEXT MAIN_HELP_TEXT_END
#define LUT_NEXT_TEXT (MAIN_HELP_TEXT_END + 1u)
#define WF_ENTRY_TEXT (LUT_NEXT_TEXT + 2u)
#define WF_TITLE_TEXT (WF_ENTRY_TEXT + 1u)
#define WF_MODE_TEXT  (WF_ENTRY_TEXT + 2u)
#define WF_SIZE_TEXT  (WF_ENTRY_TEXT + 3u)
#define WF_POS_TEXT   (WF_ENTRY_TEXT + 4u)
#define WF_TRANSP_TEXT (WF_ENTRY_TEXT + 5u)
#define WF_TEXT_END   (WF_ENTRY_TEXT + 6u)
_Static_assert(LUT_NEXT_TEXT + 1u <= TEXT_BANK_END,
               "Fenestra help and LUT paging text IDs fit before text bank end");

#include "video_native_menu.h"

enum { R3D_FILE_TEXT = 3669u };
_Static_assert(R3D_FILE_TEXT > LUT_NEXT_TEXT && R3D_FILE_TEXT < TEXT_BANK_END,
               "R3D file text ID must use the free tail of the menu text bank");
_Static_assert(WF_TEXT_END <= R3D_FILE_TEXT,
               "Photo waveform text IDs must fit before R3D_FILE_TEXT");

#define CATEGORY_BUF_CHARS 48u

#define SETUP_ADDRESS UINT64_C(0xa02912e10)
#define SETUP_DESCRIPTOR UINT64_C(0xa028d5590)
#define VIDEO_PAGE_ADDRESS UINT64_C(0xa02908f10)
#define VIDEO_DESCRIPTOR UINT64_C(0xa028cae10)
#define VIDEO_CALLBACKS UINT64_C(0xa028f55e0)
#define SOUND_DESCRIPTOR UINT64_C(0xa028d68a0)
#define MONITOR_PAGE_ADDRESS UINT64_C(0xa0290c270)
#define MONITOR_DESCRIPTOR UINT64_C(0xa028c1f40)
#define MONITOR_HEADER UINT64_C(0x43b48558)
#define MONITOR_ROWS_ADDRESS UINT64_C(0x43b486f0)
#define MONITOR_EVENTS_ADDRESS UINT64_C(0x43b497a0)
#define MONITOR_CALLBACKS UINT64_C(0xa028f6cb0)
#define MONITOR_ROW29_EVENTS UINT64_C(0x43b827e8)
#define FRAME_PAGE_ADDRESS UINT64_C(0xa02909450)
#define FRAME_DESCRIPTOR UINT64_C(0xa028cb270)
#define FRAME_HEADER UINT64_C(0x43cb6138)
#define FRAME_ROWS_ADDRESS UINT64_C(0x43cb628c)
#define FRAME_EVENTS_ADDRESS UINT64_C(0x43cb7860)
#define FRAME_CALLBACKS UINT64_C(0xa028f5900)
#define FRAME_PAGE_ID 0x118u
#define FONT_ROOT UINT64_C(0xa0305f980)
#define ATTRIBUTE_ROOT UINT64_C(0xa0305f990)
#define NRAW_FILE_TYPE_ADDRESS UINT64_C(0xa03f0eee0)

typedef struct {
    FxNativeDescriptor descriptor;
    FxNativeRow rows[STOCK_ROWS + 1u + Z63_GATE_MAX_FEATURES];
    uintptr_t events[STOCK_ROWS + 1u + Z63_GATE_MAX_FEATURES];
    FxNativeEvent entry[FX_NATIVE_EVENTS], navigation[FX_NATIVE_EVENTS];
    FxNativeEvent ext_events[Z63_GATE_MAX_FEATURES][FX_NATIVE_EVENTS];
    FxZ63NativeExtRow *ext_handles[Z63_GATE_MAX_FEATURES];
    uint32_t ext_count;
    FxNativeMenu menu;
    FxNativePage video_page;
    FxNativeDescriptor video_descriptor;
    FxNativeRow video_rows[FX_Z63_VIDEO_ROWS];
    uintptr_t video_events[FX_Z63_VIDEO_ROWS];
    FxNativeEvent row_handlers[FX_Z63_MENU_HANDLERS][FX_Z63_MENU_HANDLER_EVENTS];
    const FxNativeRow *stock_video_rows;
    const FxNativeRow *stock_video_donor;
    const uintptr_t *stock_video_events;
    FxNativePage monitor_page;
    FxNativeDescriptor monitor_descriptor;
    FxNativeRow monitor_rows[MONITOR_STOCK_ROWS];
    uintptr_t monitor_events[MONITOR_STOCK_ROWS];
    const FxNativeRow *stock_monitor_rows;
    const uintptr_t *stock_monitor_events;
    FxNativeEvent bl_handlers[BL_EVENT_COUNT];
    FxNativeMenu h265_menu, nraw_menu, desq_menu, nlonr_menu, va_menu, bl_menu;
    FxNativeMenu lut_menu, lut_settings_menu;
    FxNativeMenu waveform_menu;
    uint32_t lut_scanned_log;
    FxNativeMenu photo_menu, video_category_menu, focus_menu, system_menu;
    uint32_t video_installed, monitor_installed, bl_installed;
    uint32_t video_feature_mask, monitor_feature_mask;
    uint32_t layout_mask, video_row_count;
    _Atomic uint32_t ready;
    FxNativePage sound_page;
    FxNativeDescriptor sound_descriptor;
    FxNativeRow sound_rows[FX_Z63_SOUND_ROWS];
    uintptr_t sound_events[FX_Z63_SOUND_ROWS];
    FxNativeEvent sound_extra[FX_NATIVE_EVENTS];
    FxNativeMenu wav_menu;
    uint32_t sound_installed;
    FxZ63AiMenu *ai_menu;
    FxNativePage af_page;
    FxNativeDescriptor af_descriptor;
    FxNativeRow af_rows[9];
    uintptr_t af_events[9];
    FxZ63PixelShiftMenu *pixel_menu;
    FxZ63PhotoImageAreaMenu image_area_menu;
    FxZ63PhotoAreaMenu area_menu;
    FxZ63PhotoToneMenu tone_menu;
    FxNativeMenu sdr_menu;
    const FxNativePage *photo_stock_image, *photo_stock_area, *photo_stock_tone;
    uint32_t photo_installed;
    VideoList files, tones;
    uint32_t video_ready, video_fault;
    FxNativePage frame_page;
    FxNativeDescriptor frame_descriptor;
    FxNativeRow frame_rows[FX_Z63_FRAME_ROWS];
    uintptr_t frame_events[FX_Z63_FRAME_ROWS];
    uint32_t frame_installed;
    FxZ63PortState *owner;
    const FxNativeRow *donor_row;
    uint32_t nav_terminal;
    uint32_t select_events[4];
    uint16_t status_buf[64];
    uint16_t category_buf[Z63_GATE_MAX_FEATURES][CATEGORY_BUF_CHARS];
    uintptr_t previous_fonts, previous_attributes;
    uintptr_t published_fonts, published_attributes;
} FxZ63Menu;
_Static_assert(offsetof(FxZ63Menu, descriptor) == 0u, "published state starts with the descriptor");

extern int fx_card_port_boot_aborted(void);
extern FxNativePage *fx_z63_page_original(uint32_t, uint32_t);
extern void fx_z63_text_original(int32_t, int32_t, const uint16_t **, uint32_t *);
extern int fx_z63_font_original(int32_t, int32_t);
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_set(uint32_t, uint32_t);
extern uint64_t fx_z63_navigate_original(uint32_t);
extern uint64_t fx_z63_bl_stock_row_state(uint64_t, uint32_t, uint32_t);
extern void *fx_z63_bl_stock_row_value(uint64_t, uint32_t, uint32_t);
extern void fx_z63_bl_stock_cs_offset(uint32_t, uint32_t);
extern uint32_t fx_z63_bl_stock_addable(uint32_t);

#if defined(__aarch64__)
static FxNativePage *setup(void) {
    return (FxNativePage *)(uintptr_t)SETUP_ADDRESS;
}
static uintptr_t stock_descriptor_addr(void) { return SETUP_DESCRIPTOR; }
static const FxNativeEvent *stock_navigation(void) {
    return (const FxNativeEvent *)(uintptr_t)UINT64_C(0x43e5c558);
}
static _Atomic uintptr_t *font_root_slot(void) {
    return (_Atomic uintptr_t *)(uintptr_t)FONT_ROOT;
}
static _Atomic uintptr_t *attribute_root_slot(void) {
    return (_Atomic uintptr_t *)(uintptr_t)ATTRIBUTE_ROOT;
}
static int stock_descriptor_valid(const FxNativeDescriptor *stock) {
    return stock->count == STOCK_ROWS && stock->header == UINT64_C(0x43e2a5e0) &&
           stock->rows == UINT64_C(0x43e2a6f0) && stock->events == UINT64_C(0x43e2af88);
}
static uint32_t menu_file_type(void) {
    return *(const volatile uint32_t *)(uintptr_t)NRAW_FILE_TYPE_ADDRESS;
}
#else
extern FxNativePage *fx_test_z63_setup_page(void);
extern uintptr_t fx_test_z63_stock_descriptor(void);
extern const FxNativeEvent *fx_test_z63_stock_navigation(void);
extern _Atomic uintptr_t *fx_test_z63_font_root(void);
extern _Atomic uintptr_t *fx_test_z63_attribute_root(void);
extern const FxNativePage *fx_test_z63_video_page(void) __attribute__((weak));
extern const FxNativeDescriptor *fx_test_z63_video_descriptor(void) __attribute__((weak));
extern const FxNativePage *fx_test_z63_monitor_page(void) __attribute__((weak));
extern const FxNativeDescriptor *fx_test_z63_monitor_descriptor(void) __attribute__((weak));
extern const FxNativeEvent *fx_test_z63_monitor_row29_events(void) __attribute__((weak));
extern uint32_t fx_test_z63_file_type;
static FxNativePage *setup(void) { return fx_test_z63_setup_page(); }
static uintptr_t stock_descriptor_addr(void) { return fx_test_z63_stock_descriptor(); }
static const FxNativeEvent *stock_navigation(void) { return fx_test_z63_stock_navigation(); }
static _Atomic uintptr_t *font_root_slot(void) { return fx_test_z63_font_root(); }
static _Atomic uintptr_t *attribute_root_slot(void) { return fx_test_z63_attribute_root(); }
static int stock_descriptor_valid(const FxNativeDescriptor *stock) {
    return stock && stock->count == STOCK_ROWS && stock->header && stock->rows && stock->events;
}
static uint32_t menu_file_type(void) { return fx_test_z63_file_type; }
#endif

static _Atomic uintptr_t *descriptor(void) {
    return (_Atomic uintptr_t *)&setup()->descriptor;
}

/*
 * Return installed menu state via owner->menu without tying non-Setup pages
 * to Setup's current descriptor pointer (which changes or stays stock outside Setup).
 */
static FxZ63Menu *menu_state(void) {
    FxZ63PortState *owner = fx_z63_cached_menu_owner();
    if (!owner) return 0;
    uintptr_t menu = atomic_load_explicit(&owner->menu, memory_order_acquire);
    if (!menu) return 0;
    FxZ63Menu *state = (FxZ63Menu *)menu;
    return atomic_load_explicit(&state->ready, memory_order_acquire) ? state : 0;
}

#if defined(__aarch64__)
#include "prores_writer_routes.h"
#define VIDEO_FN(address, type) ((type)(uintptr_t)(address))
extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
static uint32_t video_get(uint32_t key) {
    return VIDEO_FN(0x403ffcd0u, uint32_t (*)(uint32_t))(key);
}

static uint32_t video_parent(void) {
    FxNativePage *p = 0;
    VIDEO_FN(0x403ee108u, void (*)(FxNativePage **, uint32_t))(&p, 1u);
    if (!p || p->identity != 0x1160002u) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    uint32_t i = fx_native_page_row_index(p);
    return d && i < d->count ? ((const FxNativeRow *)d->rows)[i].word[6] : 0u;
}

static int video_grades(FxZ63PortState *owner) {
#if FX_Z63_PRO_RES_WRITER
    return fx_z63_fenestra_feature_allowed(owner, "prores_ctrl") &&
           fx_z63_prores_writer_route_available(owner);
#else
    (void)owner;
    return 0;
#endif
}

static int video_logs(FxZ63PortState *owner) {
    return fx_z63_fenestra_feature_allowed(owner, "item51.log_type");
}

static int video_r3d(FxZ63PortState *owner) {
    return owner && fx_z63_fenestra_feature_allowed(owner, "r3d_ne") &&
           atomic_load_explicit(&owner->r3d_written, memory_order_acquire) != 0u;
}

static uint64_t video_mark(FxNativePage *p, uint32_t id, uint32_t on) {
    if (on && VIDEO_FN(0x403bf168u, uint32_t (*)(void))() != 1u)
        VIDEO_FN(0x403c0f8cu, void (*)(FxNativePage *, uint32_t))(p, id);
    return VIDEO_FN(0x403c0ffcu, uint64_t (*)(FxNativePage *, uint32_t, uint32_t))(p, id, on);
}

/* Stock 0x405900e8 and 0x40590c28 collapse the help area for unknown IDs. */
static void video_help(FxNativePage *p) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    uint32_t row = fx_native_page_row_index(p);
    if (!d || row >= d->count) return;
    uint32_t text = video_help_id(((const FxNativeRow *)d->rows)[row].word[6], VIDEO_HELP);
    if (!text) return;
    int tone = p->identity == 0x1170002u;
    void *list = (uint8_t *)p + 0x18u;
    void *(*find)(uint32_t, void *) = VIDEO_FN(0x403ada94u, void *(*)(uint32_t, void *));
    void *label = find(tone ? 0x636u : 0x637u, list);
    void *frame = find(tone ? 0x634u : 0x631u, list);
    void *area = find(tone ? 0x633u : 0x632u, list);
    if (!label || !frame || !area) return;
    VIDEO_FN(0x4040a1acu, void (*)(void *, uint32_t))(label, text);
    VIDEO_FN(0x40409f74u, void (*)(void *, uint32_t))(label, 1u);
    VIDEO_FN(0x40409fb4u, void (*)(void *, uint32_t, uint32_t))(label, 0u, 0x2au);
    VIDEO_FN(0x40409facu, void (*)(void *, uint32_t, uint32_t))(frame, 0u, 0x2au);
    VIDEO_FN(0x40405600u, void (*)(void *, uint32_t))(area, 0xa5u);
    VIDEO_FN(0x403edbdcu, void (*)(FxNativePage *))(p);
}

static void video_move(FxNativePage **nav) {
    int tone = (*nav)->identity == 0x1170002u;
    int touch = ((const uint32_t *)(const void *)nav)[2] == 0x335u;
    uintptr_t fn = tone ? (touch ? 0x40590f50u : 0x40590d74u)
                        : (touch ? 0x405904fcu : 0x40590464u);
    VIDEO_FN(fn, void (*)(FxNativePage **))(nav);
    video_help(*nav);
    VIDEO_FN(0x40403ad0u, void (*)(uintptr_t, uint32_t, uint32_t))(0x40403a6cu, 3u, 7u);
}

static uint64_t video_file_entry(FxNativePage *p) {
    uint64_t r = VIDEO_FN(0x4058fe68u, uint64_t (*)(FxNativePage *))(p);
    FxZ63Menu *s = menu_state();
    if (s) {
        int grades = video_grades(s->owner);
        int r3d = video_r3d(s->owner);
        for (unsigned i = 4u; i <= 6u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, !grades);
        fx_z63_bl_stock_row_state((uintptr_t)p, 13u, !r3d);
    }
    if (s && video_grades(s->owner) && menu_file_type() == 4u) {
        uint32_t grade = s->owner->prores_grade;
        if (grade && grade <= 3u) {
            video_mark(p, PR_HQ, 0u);
            r = video_mark(p, PR_STD + grade - 1u, 1u);
        }
    }
    video_help(p);
    return r;
}

static uint64_t video_tone_entry(FxNativePage *p) {
    FxZ63Menu *s = menu_state();
    if (!s || p != &s->tones.page) return 0;
    uint32_t parent = video_parent();
    if (parent == R3D_NE_FILE) {
        uint64_t r = VIDEO_FN(0x405907dcu, uint64_t (*)(FxNativePage *))(p);
        for (unsigned i = 1u; i < 13u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, 1u);
        fx_z63_bl_stock_row_state((uintptr_t)p, 0u, 0u);
        video_mark(p, s->tones.rows[0].word[6], 1u);
        video_help(p);
        return r;
    }
    if (video_grade(parent) < 0 && parent != HV10) {
        uint64_t r = VIDEO_FN(0x405907dcu, uint64_t (*)(FxNativePage *))(p);
        for (unsigned i = 9u; i < 13u; i++) fx_z63_bl_stock_row_state((uintptr_t)p, i, 1u);
        return r;
    }
    int logs = video_logs(s->owner);
    for (unsigned i = 0; i < 13; i++)
        fx_z63_bl_stock_row_state((uintptr_t)p, i, !video_visible(parent, i, logs));
    uint32_t tone = video_get(parent == HV10 ? FX_Z63_NLOG_NR_TONE_H265 : FX_Z63_PRO_RES_TONE_KEY);
    uint32_t i = parent == HV10 ? (tone <= 2u ? 6u + tone : 6u) : (tone == 2u ? 5u : 4u);
    uint32_t log = 0;
    uint32_t file_type = parent == HV10 ? FX_Z63_LOG_FILE_H265_10 :
                                         FX_Z63_LOG_FILE_PRORES;
    if (logs && fx_z63_item51_log_type(s->owner, &log) && log && log < 3u &&
        tone == fx_z63_log_expected_tone(file_type, log))
        i = (parent == HV10 ? 10u : 8u) + log;
    if (parent == HV10 && tone == FX_Z63_LOG_TONE_LOG3G10 &&
        (!logs || !fx_z63_item51_log_type(s->owner, &log) || log != FX_Z63_LOG_LOG3G10))
        i = 6u;
    if (!video_visible(parent, i, logs)) return 0;
    video_mark(p, s->tones.rows[i].word[6], 1u);
    uint64_t r = VIDEO_FN(0x40590c28u, uint64_t (*)(FxNativePage *))(p);
    video_help(p);
    return r;
}

static int video_pair(uint32_t key, uint32_t type, uint32_t tone) {
    uint32_t keys[] = {FX_Z63_PRO_RES_FILE_TYPE_KEY, key}, values[] = {type, tone};
    uint32_t result = VIDEO_FN(0x403ffcecu, uint32_t (*)(uint32_t *, uint32_t *, uint32_t))(
        keys, values, 2u);
    return (result & 1u) && video_get(keys[0]) == type && video_get(key) == tone;
}

static void video_pick(FxNativePage **nav) {
    FxZ63Menu *s = menu_state();
    if (!s || !nav || *nav != &s->tones.page || s->video_fault ||
        !fx_z63_item51_master(&s->owner->item51) ||
        atomic_load(&s->owner->record.requested) || atomic_load(&s->owner->record.bound)) return;
    uint32_t parent = video_parent(), row = fx_native_page_row_index(*nav);
    if (parent == R3D_NE_FILE) {
        if (row != 0u || !video_r3d(s->owner) ||
            fx_z63_item51_record_busy()) return;
        uint32_t before = 0u, after = 0u;
        if (fx_z63_video_native_get(0x06000f06u, &before) != 1u) return;
        if (fx_z63_video_native_set(0x06000f06u, 7u) != 1u ||
            fx_z63_video_native_get(0x06000f06u, &after) != 1u || after != 7u) {
            (void)fx_z63_video_native_set(0x06000f06u, before);
            return;
        }
        return;
    }
    if (video_stock_fallback(parent, row)) {
        VIDEO_FN(0x40590fc0u, void (*)(FxNativePage **))(nav);
        return;
    }
    int grade = video_grade(parent), logs = video_logs(s->owner), grades = video_grades(s->owner);
    if (!video_admit(parent, row, logs, grades, fx_z63_item51_record_busy())) return;
    if (video_raw(parent)) {
        /* RAW tone keys only accept SDR (0) and N-Log (2); keep stock pick. */
        VIDEO_FN(0x40590fc0u, void (*)(FxNativePage **))(nav);
        return;
    }
    uint32_t key = parent == HV10 ? FX_Z63_NLOG_NR_TONE_H265 : FX_Z63_PRO_RES_TONE_KEY;
    uint32_t type = parent == HV10 ? 3u : 4u;
    uint32_t tone = video_row_tone(parent, row);
    uint32_t log = video_row_log(row);
    uint32_t prior = video_get(FX_Z63_PRO_RES_FILE_TYPE_KEY), before = video_get(key), old = 0;
    if (prior < 1u || prior > 6u || before > (parent == HV10 ? 3u : 2u)) return;
    if (logs) (void)fx_z63_item51_log_type(s->owner, &old);
    if (old != log && fx_z63_item51_apply_log_type(s->owner, log)) return;
    int capture = !s->owner->prores_captured;
    int applied = video_pair(key, type, tone);
    if (applied && grade >= 0 && grades) {
        applied = fx_z63_prores_apply(s->owner, (uint32_t)grade, 0u, 1) == FX_OK;
        if (capture && s->owner->prores_captured) {
            s->owner->prores_saved_type = prior;
            s->owner->prores_saved_tone = before;
        }
        if (!applied) s->video_fault = 1u;
    }
    if (!applied) {
        if (!video_pair(key, prior, before)) s->video_fault = 1u;
        if (old != log && fx_z63_item51_apply_log_type(s->owner, old)) s->video_fault = 1u;
        return;
    }
    if (prior != type) {
        VIDEO_FN(0x403e5e70u, void (*)(uint32_t))(0x16du);
        VIDEO_FN(0x40403ad0u, void (*)(uintptr_t, uint32_t, uint32_t))(0x40403a6cu, 3u, 7u);
        VIDEO_FN(0x403fba54u, void (*)(uint32_t))(0x1388u);
        VIDEO_FN(0x403e6ea8u, void (*)(void))();
    }
}

/* Stock 0x40590218 refreshes the built-in ProRes HQ badge, but does not know
 * about the added 422/LT/Proxy rows or Item 51 log selections. Reuse the same
 * stock text-store and bind helpers with the spare right-value slot 4. */
static uint64_t video_file_refresh(FxNativePage *p) {
    uint64_t r = VIDEO_FN(0x40590218u, uint64_t (*)(FxNativePage *))(p);
    FxZ63Menu *s = menu_state();
    if (!s || !s->owner || p != &s->files.page) return r;
    {
        int grades = video_grades(s->owner);
        int r3d = video_r3d(s->owner);
        for (unsigned i = 4u; i <= 6u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, !grades);
        fx_z63_bl_stock_row_state((uintptr_t)p, 13u, !r3d);
    }
    uint32_t log = 0u;
    int log_ok = fx_z63_item51_log_type(s->owner, &log);
    const char *badge = video_tone_badge(video_get(FX_Z63_PRO_RES_TONE_KEY), log_ok, log);
    VIDEO_FN(0x404066c8u, uint64_t (*)(const char *, uint32_t, uint32_t))(
        badge, 4u, 0x46u);
    static const uint32_t ids[] = {PR_HQ, PR_STD, PR_STD + 1u, PR_STD + 2u};
    for (unsigned i = 0u; i < sizeof(ids) / sizeof(ids[0]); ++i) {
        void *row = VIDEO_FN(0x4052c900u,
                             void *(*)(FxNativePage *, uint32_t, uint32_t))(
            p, ids[i], 0x4dc0u);
        if (!row) continue;
        VIDEO_FN(0x4040a028u, void (*)(void *))(row);
        VIDEO_FN(0x404057c4u, void (*)(void *))(row);
        VIDEO_FN(0x40409f44u, void (*)(void *, uint32_t, uint32_t))(row, 3u, 4u);
    }
    return r;
}
#undef VIDEO_FN
#endif

static int sync_layouts(FxZ63Menu *state);

static FxZ63Menu *frame_owned(void *context) {
    FxZ63Menu *state = menu_state();
    if (!state || !state->frame_installed || !context)
        return 0;
    if (*(const volatile uintptr_t *)((const uint8_t *)context + 0x50u) !=
        (uintptr_t)&state->frame_descriptor)
        return 0;
    return state;
}

uint32_t fx_z63_menu_file_type(void) {
    return menu_file_type();
}

int fx_z63_menu_frame_row_allowed(void *context, uint32_t index) {
    FxZ63Menu *state = frame_owned(context);
    if (!state || index >= FX_Z63_FRAME_ROWS)
        return 0;
    return fx_z63_item51_opengate_row_allowed(state->owner, menu_file_type(),
                                               state->frame_rows[index].word[6]);
}

uint32_t fx_z63_menu_frame_map_id(void *context, uint32_t id) {
    FxZ63Menu *state = frame_owned(context);
    if (!state)
        return id;
    uint32_t kind = 0u, rate = 0u;
    if (!fx_z63_item51_opengate(state->owner, menu_file_type(), &kind, &rate))
        return id;
    if (kind == FX_Z63_H265_OPENGATE) {
        uint32_t file_type = menu_file_type();
        if (file_type == 2u && id >= 0x3110u && id <= 0x3112u &&
            rate == FX_Z63_NRAW_RATE_30 + id - 0x3110u)
            return 0x3109u + rate - FX_Z63_NRAW_RATE_30;
        if (file_type == 3u && id >= 0x3121u && id <= 0x3123u &&
            rate == FX_Z63_NRAW_RATE_30 + id - 0x3121u)
            return 0x311au + rate - FX_Z63_NRAW_RATE_30;
        return id;
    }
    if (id >= 0x3201u && id <= 0x3205u) {
        if (kind == FX_Z63_NRAW_OPENGATE_6K &&
            rate == FX_Z63_NRAW_RATE_59_94 + id - 0x3201u)
            return fx_z63_item51_opengate_row_id(kind, rate);
    } else if (id >= 0x3206u && id <= 0x320au) {
        if (kind == FX_Z63_NRAW_OPENGATE_4K &&
            rate == FX_Z63_NRAW_RATE_59_94 + id - 0x3206u)
            return fx_z63_item51_opengate_row_id(kind, rate);
    }
    return id;
}

static uint32_t handled(void *context) {
    (void)context;
    return 1u;
}

#define H265_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_item51_select_h265(state->owner, (value)); \
        return 1u; \
    }
#define NRAW_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_item51_select_nraw(state->owner, (value)); \
        return 1u; \
    }
#define DESQ_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_item51_select_desqueeze(state->owner, (value)); \
        return 1u; \
    }
#define WAV_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state && state->owner) \
            (void)fx_z63_wav_shutter_select(state->owner, (value)); \
        return 1u; \
    }
#define NLONR_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_nlog_nr_apply(state->owner, (value)); \
        return 1u; \
    }
#define VA_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_item51_apply_view_assist(state->owner, (value)); \
        return 1u; \
    }
#define VA_MODE_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_lut3d_apply_route(state->owner, (value)); \
        return 1u; \
    }
#define BL_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_item51_select_blacklevel(state->owner, (value)); \
        return 1u; \
    }
#define LUT_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (!state) return 1u; \
        if ((value) == FX_Z63_LUT3D_OFF) { \
            (void)fx_z63_lut3d_apply_file(state->owner, FX_Z63_LUT3D_FILE_OFF); \
        } else if (fx_z63_lut3d_file_count(state->owner) > 0u) { \
            uint32_t idx = fx_z63_lut3d_page(state->owner) * FX_Z63_LUT3D_PAGE_SLOTS + (value); \
            if (idx < fx_z63_lut3d_file_count(state->owner)) \
                (void)fx_z63_lut3d_apply_file(state->owner, idx); \
        } else { \
            (void)fx_z63_lut3d_apply(state->owner, (value)); \
        } \
        return 1u; \
    }
static uint32_t select_lut_prev_page(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (state) fx_z63_lut3d_page_step(state->owner, -1);
    return 1u;
}
static uint32_t select_lut_next_page(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (state) fx_z63_lut3d_page_step(state->owner, 1);
    return 1u;
}
#define LUT_STRENGTH_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_lut3d_apply_strength(state->owner, (value)); \
        return 1u; \
    }
#define LUT_KIND_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_lut3d_apply_kind(state->owner, (value)); \
        return 1u; \
    }
#define LUT_PHOTO_LOG_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_lut3d_apply_photo_log(state->owner, (value)); \
        return 1u; \
    }
H265_CHOICE(select_h265_100, Z63_H265_TIER_100)
H265_CHOICE(select_h265_60, Z63_H265_TIER_60)
H265_CHOICE(select_h265_45, Z63_H265_TIER_45)
H265_CHOICE(select_h265_30, Z63_H265_TIER_30)
H265_CHOICE(select_h265_20, Z63_H265_TIER_20)
NRAW_CHOICE(select_nraw_high, FX_Z63_NRAW_HIGH)
NRAW_CHOICE(select_nraw_fine, FX_Z63_NRAW_FINE)
NRAW_CHOICE(select_nraw_normal, FX_Z63_NRAW_NORMAL)
NRAW_CHOICE(select_nraw_basic, FX_Z63_NRAW_BASIC)
DESQ_CHOICE(select_desq_off, FX_Z63_DESQ_OFF)
DESQ_CHOICE(select_desq_125, FX_Z63_DESQ_125)
DESQ_CHOICE(select_desq_130, FX_Z63_DESQ_130)
DESQ_CHOICE(select_desq_133, FX_Z63_DESQ_133)
DESQ_CHOICE(select_desq_150, FX_Z63_DESQ_150)
DESQ_CHOICE(select_desq_160, FX_Z63_DESQ_160)
DESQ_CHOICE(select_desq_180, FX_Z63_DESQ_180)
DESQ_CHOICE(select_desq_200, FX_Z63_DESQ_200)
WAV_CHOICE(select_wav_off, 0u)
WAV_CHOICE(select_wav_1, 1u)
WAV_CHOICE(select_wav_2, 2u)
WAV_CHOICE(select_wav_3, 3u)
WAV_CHOICE(select_wav_4, 4u)
NLONR_CHOICE(select_nlog_nr_high, FX_Z63_NLOG_NR_HIGH)
NLONR_CHOICE(select_nlog_nr_normal, FX_Z63_NLOG_NR_NORMAL)
NLONR_CHOICE(select_nlog_nr_low, FX_Z63_NLOG_NR_LOW)
NLONR_CHOICE(select_nlog_nr_off, FX_Z63_NLOG_NR_OFF)
VA_MODE_CHOICE(select_va_mode_off, FX_Z63_VA_MODE_OFF)
VA_MODE_CHOICE(select_va_mode_monitor, FX_Z63_VA_MODE_MONITOR)
VA_MODE_CHOICE(select_va_mode_burn, FX_Z63_VA_MODE_BURN)
VA_MODE_CHOICE(select_va_mode_both, FX_Z63_VA_MODE_BOTH)
LUT_CHOICE(select_lut_off, FX_Z63_LUT3D_OFF)
LUT_CHOICE(select_lut_slot0, 0u)
LUT_CHOICE(select_lut_slot1, 1u)
LUT_CHOICE(select_lut_slot2, 2u)
LUT_CHOICE(select_lut_slot3, 3u)
LUT_STRENGTH_CHOICE(select_lut_strength_100, FX_Z63_LUT3D_STRENGTH_100)
LUT_STRENGTH_CHOICE(select_lut_strength_75, FX_Z63_LUT3D_STRENGTH_75)
LUT_STRENGTH_CHOICE(select_lut_strength_50, FX_Z63_LUT3D_STRENGTH_50)
LUT_STRENGTH_CHOICE(select_lut_strength_25, FX_Z63_LUT3D_STRENGTH_25)
LUT_KIND_CHOICE(select_lut_kind_creative, FX_Z63_LUT3D_KIND_CREATIVE)
LUT_KIND_CHOICE(select_lut_kind_passthrough, FX_Z63_LUT3D_KIND_PASSTHROUGH)
LUT_PHOTO_LOG_CHOICE(select_lut_photo_log_off, 0u)
LUT_PHOTO_LOG_CHOICE(select_lut_photo_log_on, 1u)
BL_CHOICE(select_blacklevel_off, 0u)
BL_CHOICE(select_blacklevel_on, 1u)

static uint32_t toggle_master(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner || fx_z63_item51_record_busy()) return 0u;
    int current = atomic_load_explicit(&state->owner->fenestra_master_on, memory_order_acquire) != 0u;
    return fx_z63_fenestra_gate_set_master(state->owner, current ? 0 : 1) == Z63_GATE_OK
        ? 1u : 0u;
}

static uint32_t one_click_all(void *context) __attribute__((unused));
static uint32_t one_click_all(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner || fx_z63_item51_record_busy()) return 0u;
    /* set_feature is GATED while master is off, so a one-click on a fresh
     * card must open the master switch first or the loop below does nothing. */
    if (!fx_z63_item51_master(&state->owner->item51) &&
        fx_z63_fenestra_gate_set_master(state->owner, 1) != Z63_GATE_OK)
        return 0u;
    const z63_extension_gate_t *gate = &state->owner->fenestra_adapter.gate;
    for (uint32_t i = 0u; i < gate->count && i < Z63_GATE_MAX_FEATURES; ++i) {
        const z63_extension_entry_t *entry = &gate->entries[i];
        /* Never auto-open the card-write switch; it stays an explicit choice. */
        if (entry->registered && entry->desc.id_code != Z63_FEATURE_NRAW_OPENGATE &&
            entry->desc.id_code != Z63_FEATURE_CARD_WRITE &&
            entry->desc.id_code != Z63_FEATURE_SAFE_FORMAT &&
            (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) == 0u)
            (void)fx_z63_fenestra_gate_set_feature(state->owner, entry->desc.id_code, 1);
    }
    return 1u;
}

static uint32_t restore_factory(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    (void)fx_z63_fenestra_gate_restore_factory(state->owner);
    return 1u;
}

static uint32_t cycle_thermal_policy(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner ||
        !fx_z63_item51_master(&state->owner->item51))
        return 0u;
    uint32_t current = FX_Z63_THERMAL_POLICY_STOCK;
    if (fx_z63_fenestra_gate_feature_enabled(state->owner, Z63_FEATURE_THERMAL_STOP))
        current = fx_z63_item51_thermal_policy(state->owner);
    uint32_t next = (current + 1u) % FX_Z63_THERMAL_POLICY_COUNT;
    if (fx_z63_fenestra_gate_set_feature(state->owner, Z63_FEATURE_THERMAL_STOP,
                                         next != FX_Z63_THERMAL_POLICY_STOCK) != Z63_GATE_OK)
        return 0u;
    return fx_z63_item51_set_thermal_policy(state->owner, next) ? 1u : 0u;
}

static uint32_t toggle_feature_code(FxZ63PortState *owner, uint32_t id_code) {
    if (!owner) return 0u;
    int on = fx_z63_fenestra_gate_feature_enabled(owner, id_code);
    return fx_z63_fenestra_gate_set_feature(owner, id_code, on ? 0 : 1) == Z63_GATE_OK
        ? 1u : 0u;
}

#define FEATURE_TOGGLE(name, code) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        return state ? toggle_feature_code(state->owner, (code)) : 0u; \
    }

FEATURE_TOGGLE(toggle_battery_guard, Z63_FEATURE_BATTERY_GUARD)
FEATURE_TOGGLE(toggle_cfgmenu, Z63_FEATURE_CFGMENU)
FEATURE_TOGGLE(toggle_compose, Z63_FEATURE_COMPOSE)
FEATURE_TOGGLE(toggle_false_color, Z63_FEATURE_FALSE_COLOR)
FEATURE_TOGGLE(toggle_gyro_gcsv, Z63_FEATURE_GYRO_GCSV)
FEATURE_TOGGLE(toggle_h265_quality, Z63_FEATURE_H265_QUALITY)
FEATURE_TOGGLE(toggle_ai_model_switch, Z63_FEATURE_AI_MODEL_SWITCH)
FEATURE_TOGGLE(toggle_nraw_tier, Z63_FEATURE_NRAW_TIER)
FEATURE_TOGGLE(toggle_nraw_opengate, Z63_FEATURE_NRAW_OPENGATE)
FEATURE_TOGGLE(toggle_paired_hdr, Z63_FEATURE_PAIRED_HDR)
FEATURE_TOGGLE(toggle_photo_presets, Z63_FEATURE_PHOTO_PRESETS)
FEATURE_TOGGLE(toggle_prores_ctrl, Z63_FEATURE_PRO_RES_CTRL)
FEATURE_TOGGLE(toggle_r3d_ne, Z63_FEATURE_R3D_NE)
FEATURE_TOGGLE(toggle_raw_quality, Z63_FEATURE_RAW_QUALITY)
FEATURE_TOGGLE(toggle_video_color_lut, Z63_FEATURE_VIDEO_COLOR_LUT)
FEATURE_TOGGLE(toggle_zh_font, Z63_FEATURE_ZH_FONT)
FEATURE_TOGGLE(toggle_raw_precapture, Z63_FEATURE_RAW_PRECAPTURE)
FEATURE_TOGGLE(toggle_wav_shutter, Z63_FEATURE_WAV_SHUTTER)
FEATURE_TOGGLE(toggle_nlog_nr, Z63_FEATURE_NLOG_NR)
FEATURE_TOGGLE(toggle_log_type, Z63_FEATURE_LOG_TYPE)
FEATURE_TOGGLE(toggle_view_assist, Z63_FEATURE_VIEW_ASSIST)
FEATURE_TOGGLE(toggle_desqueeze, Z63_FEATURE_DESQUEEZE)
FEATURE_TOGGLE(toggle_debug_bridge, Z63_FEATURE_DEBUG_BRIDGE)
FEATURE_TOGGLE(toggle_card_write, Z63_FEATURE_CARD_WRITE)
FEATURE_TOGGLE(toggle_af_overlay, Z63_FEATURE_AF_SUBJECT_OVERLAY)
FEATURE_TOGGLE(toggle_pixel_shift, Z63_FEATURE_PIXEL_SHIFT)
FEATURE_TOGGLE(toggle_photo_tools, Z63_FEATURE_PHOTO_TOOLS)
FEATURE_TOGGLE(toggle_3d_lut, Z63_FEATURE_3D_LUT)
FEATURE_TOGGLE(toggle_blacklevel, Z63_FEATURE_BLACKLEVEL)
FEATURE_TOGGLE(toggle_thermal_stop, Z63_FEATURE_THERMAL_STOP)
FEATURE_TOGGLE(toggle_photo_enhance, Z63_FEATURE_PHOTO_ENHANCE)
FEATURE_TOGGLE(toggle_safe_format, Z63_FEATURE_SAFE_FORMAT)

static uint32_t toggle_dehaze(void *context)
{
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    if (!fx_z63_fenestra_gate_feature_enabled(state->owner, Z63_FEATURE_DEHAZE))
        return fx_z63_fenestra_gate_set_feature(state->owner, Z63_FEATURE_DEHAZE, 1) ==
                   Z63_GATE_OK ? 1u : 0u;
    uint32_t strength = fx_z63_dehaze_strength();
    if (strength < FX_Z63_DEHAZE_STRENGTH_HIGH)
        return fx_z63_dehaze_select(state->owner, strength + 1u) == FX_OK ? 1u : 0u;
    return fx_z63_fenestra_gate_set_feature(state->owner, Z63_FEATURE_DEHAZE, 0) ==
               Z63_GATE_OK ? 1u : 0u;
}

static uint32_t cycle_wf_mode(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    return state ? fx_z63_photo_waveform_cycle_mode(state->owner) : 0u;
}

static uint32_t cycle_wf_size(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    return state ? fx_z63_photo_waveform_cycle_size(state->owner) : 0u;
}

static uint32_t cycle_wf_pos(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    return state ? fx_z63_photo_waveform_cycle_position(state->owner) : 0u;
}

static uint32_t cycle_wf_transp(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    return state ? fx_z63_photo_waveform_cycle_transparency(state->owner) : 0u;
}

static uintptr_t feature_toggle_action(uint32_t id_code) {
    switch (id_code) {
    case Z63_FEATURE_BATTERY_GUARD: return (uintptr_t)toggle_battery_guard;
    case Z63_FEATURE_CFGMENU: return (uintptr_t)toggle_cfgmenu;
    case Z63_FEATURE_COMPOSE: return (uintptr_t)toggle_compose;
    case Z63_FEATURE_FALSE_COLOR: return (uintptr_t)toggle_false_color;
    case Z63_FEATURE_GYRO_GCSV: return (uintptr_t)toggle_gyro_gcsv;
    case Z63_FEATURE_H265_QUALITY: return (uintptr_t)toggle_h265_quality;
    case Z63_FEATURE_AI_MODEL_SWITCH: return (uintptr_t)toggle_ai_model_switch;
    case Z63_FEATURE_NRAW_TIER: return (uintptr_t)toggle_nraw_tier;
    case Z63_FEATURE_NRAW_OPENGATE: return (uintptr_t)toggle_nraw_opengate;
    case Z63_FEATURE_PAIRED_HDR: return (uintptr_t)toggle_paired_hdr;
    case Z63_FEATURE_PHOTO_PRESETS: return (uintptr_t)toggle_photo_presets;
    case Z63_FEATURE_PRO_RES_CTRL: return (uintptr_t)toggle_prores_ctrl;
    case Z63_FEATURE_R3D_NE: return (uintptr_t)toggle_r3d_ne;
    case Z63_FEATURE_RAW_QUALITY: return (uintptr_t)toggle_raw_quality;
    case Z63_FEATURE_VIDEO_COLOR_LUT: return (uintptr_t)toggle_video_color_lut;
    case Z63_FEATURE_ZH_FONT: return (uintptr_t)toggle_zh_font;
    case Z63_FEATURE_RAW_PRECAPTURE: return (uintptr_t)toggle_raw_precapture;
    case Z63_FEATURE_WAV_SHUTTER: return (uintptr_t)toggle_wav_shutter;
    case Z63_FEATURE_NLOG_NR: return (uintptr_t)toggle_nlog_nr;
    case Z63_FEATURE_LOG_TYPE: return (uintptr_t)toggle_log_type;
    case Z63_FEATURE_VIEW_ASSIST: return (uintptr_t)toggle_view_assist;
    case Z63_FEATURE_DESQUEEZE: return (uintptr_t)toggle_desqueeze;
    case Z63_FEATURE_DEBUG_BRIDGE: return (uintptr_t)toggle_debug_bridge;
    case Z63_FEATURE_CARD_WRITE: return (uintptr_t)toggle_card_write;
    case Z63_FEATURE_AF_SUBJECT_OVERLAY: return (uintptr_t)toggle_af_overlay;
    case Z63_FEATURE_PIXEL_SHIFT: return (uintptr_t)toggle_pixel_shift;
    case Z63_FEATURE_PHOTO_TOOLS: return (uintptr_t)toggle_photo_tools;
    case Z63_FEATURE_3D_LUT: return (uintptr_t)toggle_3d_lut;
    case Z63_FEATURE_BLACKLEVEL: return (uintptr_t)toggle_blacklevel;
    case Z63_FEATURE_THERMAL_STOP: return (uintptr_t)toggle_thermal_stop;
    case Z63_FEATURE_PHOTO_ENHANCE: return (uintptr_t)toggle_photo_enhance;
    case Z63_FEATURE_SAFE_FORMAT: return (uintptr_t)toggle_safe_format;
    case Z63_FEATURE_DEHAZE: return (uintptr_t)toggle_dehaze;
    default: return 0u;
    }
}

static uint32_t ext_row_select(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    FxNativePage *page = setup();
    if (!page) return 0u;
    uint32_t idx = fx_native_page_row_index(page);
    if (idx < STOCK_ROWS + 1u) return 0u;
    uint32_t ext_idx = idx - (STOCK_ROWS + 1u);
    if (ext_idx >= state->ext_count) return 0u;
    FxZ63NativeExtRow *slot = state->ext_handles[ext_idx];
    if (!slot) return 0u;
    return fx_z63_fenestra_gate_dispatch(state->owner, slot, 1u, 0u) == Z63_GATE_OK ? 1u : 0u;
}

static uint32_t append_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const uint16_t *src) {
    while (src && *src && pos + 1u < cap)
        dst[pos++] = *src++;
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_u32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    char digits[12];
    uint32_t dlen = 0u;
    if (val == 0u) {
        digits[dlen++] = '0';
    } else {
        while (val > 0u && dlen < sizeof(digits)) {
            digits[dlen++] = (char)('0' + (val % 10u));
            val /= 10u;
        }
    }
    while (dlen > 0u && pos + 1u < cap)
        dst[pos++] = (uint16_t)(uint8_t)digits[--dlen];
    dst[pos] = 0u;
    return pos;
}

static uint32_t append_hex32(uint16_t *dst, uint32_t cap, uint32_t pos, uint32_t val) {
    static const char hex[] = "0123456789ABCDEF";
    for (uint32_t shift = 28u; shift < 32u && pos + 1u < cap; shift -= 4u)
        dst[pos++] = (uint16_t)hex[(val >> shift) & 0xfu];
    dst[pos] = 0u;
    return pos;
}

static uint32_t popcount64(uint64_t mask) {
    uint32_t n = 0u;
    while (mask) {
        n += mask & 1u;
        mask >>= 1;
    }
    return n;
}

/* Catalog-visible placeholders and dedicated submenu features do not get
 * duplicate switches on the Fenestra category pages. */
static int feature_has_category_row(uint32_t id_code)
{
#ifdef FX_Z63_EMBEDDED
    return id_code != Z63_FEATURE_ZH_FONT && id_code != Z63_FEATURE_THERMAL_STOP;
#else
    switch (id_code) {
    case Z63_FEATURE_PAIRED_HDR:
    case Z63_FEATURE_PHOTO_PRESETS:
    case Z63_FEATURE_RAW_QUALITY:
    case Z63_FEATURE_VIDEO_COLOR_LUT:
    case Z63_FEATURE_PIXEL_SHIFT:
    case Z63_FEATURE_WAV_SHUTTER:
    case Z63_FEATURE_BLACKLEVEL:
    case Z63_FEATURE_PHOTO_ENHANCE:
        return 0;
    default:
        return 1;
    }
#endif
}

static uint64_t visible_feature_mask(const FxZ63PortState *owner)
{
    const z63_fenestra_adapter_t *adapter = &owner->fenestra_adapter;
    uint64_t mask = 0u;
    for (uint32_t i = 0u; i < adapter->gate.count && i < Z63_GATE_MAX_FEATURES; ++i) {
        const z63_extension_entry_t *entry = &adapter->gate.entries[i];
#ifdef FX_Z63_EMBEDDED
        if (!((owner->installed_wlm) & z63_wlm_bit(entry->desc.id_code))) continue;
#endif
        if (entry->registered &&
            (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) == 0u &&
            feature_has_category_row(entry->desc.id_code))
            mask |= UINT64_C(1) << i;
    }
    return mask;
}

static void sync_setup_rows(FxZ63Menu *state) {
    if (!state || !state->owner || !state->donor_row) return;
    FxZ63NativeExtRow *visible[Z63_GATE_MAX_FEATURES];
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        FxZ63NativeExtRow *slot = &state->owner->ext_rows[i];
        slot->setup_bound = 0u;
#ifdef FX_Z63_EMBEDDED
        if (!(state->owner->started_wlm & z63_wlm_bit(slot->desc.id_code))) continue;
#endif
        if (slot->in_use && slot->visible &&
            (slot->desc.flags & Z63_EXT_FLAG_HIDDEN) == 0u &&
            slot->desc.native_area == Z63_MENU_AREA_SETUP &&
            slot->desc.native_page == SETUP_PAGE) {
            visible[count++] = slot;
        }
    }
    /* Sort Setup-projected extension rows stably by native_order. */
    for (uint32_t i = 1u; i < count; ++i) {
        FxZ63NativeExtRow *key = visible[i];
        uint32_t j = i;
        while (j > 0u && visible[j - 1u]->desc.native_order > key->desc.native_order) {
            visible[j] = visible[j - 1u];
            --j;
        }
        visible[j] = key;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t row_idx = STOCK_ROWS + 1u + i;
        FxZ63NativeExtRow *slot = visible[i];
        state->rows[row_idx] = *state->donor_row;
        state->rows[row_idx].word[0] = slot->dense_text_id;
        state->rows[row_idx].word[2] = 65535u;
        state->rows[row_idx].word[6] = slot->desc.row_id;
        if (fx_native_menu_link(state->ext_events[i], state->navigation,
                                state->nav_terminal, state->select_events,
                                (uintptr_t)ext_row_select, SETUP_PAGE) == FX_OK) {
            state->events[row_idx] = (uintptr_t)state->ext_events[i];
            slot->setup_bound = 1u;
        }
        state->ext_handles[i] = slot;
    }
    for (uint32_t i = count; i < Z63_GATE_MAX_FEATURES; ++i) {
        state->ext_handles[i] = 0;
        state->events[STOCK_ROWS + 1u + i] = 0u;
    }
    state->ext_count = count;
    __atomic_store_n(&state->descriptor.count, (uint16_t)(STOCK_ROWS + 1u + count), __ATOMIC_RELEASE);
}

void fx_z63_menu_sync_projection(FxZ63PortState *owner) {
    if (!owner) return;
    FxZ63Menu *state = (FxZ63Menu *)atomic_load_explicit(&owner->menu, memory_order_acquire);
    if (state) {
        sync_setup_rows(state);
        (void)sync_layouts(state);
    }
}

void fx_z63_menu_sync_setup(FxZ63PortState *owner) {
    fx_z63_menu_sync_projection(owner);
}

static int ext_slot_index(const FxZ63PortState *port, const void *handle) {
    if (!port || !handle) return -1;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        if (&port->ext_rows[i] == (const FxZ63NativeExtRow *)handle)
            return (int)i;
    }
    return -1;
}

int fx_z63_menu_ext_register(void *ctx, const z63_extension_desc_t *desc, void **out_handle) {
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || !desc || !out_handle)
        return Z63_GATE_ERR_INVALID;
    *out_handle = 0;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        if (!port->ext_rows[i].in_use) {
            memset(&port->ext_rows[i], 0, sizeof(port->ext_rows[i]));
            port->ext_rows[i].desc = *desc;
            port->ext_rows[i].in_use = 1u;
            port->ext_rows[i].visible = 0u;
            port->ext_rows[i].dense_text_id = EXT_TEXT_BASE + i;
            *out_handle = &port->ext_rows[i];
            return Z63_GATE_OK;
        }
    }
    return Z63_GATE_ERR_FULL;
}

int fx_z63_menu_ext_show(void *ctx, void *handle, int visible) {
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use)
        return Z63_GATE_ERR_MENU;
    port->ext_rows[idx].visible = visible ? 1u : 0u;
    fx_z63_menu_sync_setup(port);
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_unregister(void *ctx, void *handle) {
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use)
        return Z63_GATE_ERR_MENU;
    memset(&port->ext_rows[idx], 0, sizeof(port->ext_rows[idx]));
    fx_z63_menu_sync_setup(port);
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_event(void *ctx, void *handle, uint32_t event, uint32_t value) {
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use || !port->ext_rows[idx].visible)
        return Z63_GATE_ERR_GATED;
    port->ext_rows[idx].event_count++;
    port->ext_rows[idx].last_event = event;
    port->ext_rows[idx].last_value = value;
    return Z63_GATE_OK;
}

static uint32_t h265_current(const FxZ63Menu *state) {
    uint32_t tier = 0u;
    if (fx_z63_item51_h265_tier(state->owner, &tier)) return tier;
#ifdef FX_Z63_H265_QUALITY
    uint32_t packed = atomic_load_explicit(&state->owner->h265.state, memory_order_acquire);
    if (fx_z63_h265_state_active(packed)) return fx_z63_h265_state_tier(packed);
#endif
    return Z63_H265_TIER_100;
}

static uint32_t nraw_current(const FxZ63Menu *state) {
    uint32_t tier = 0u;
    if (fx_z63_item51_nraw_tier(state->owner, &tier)) return tier;
    if (atomic_load_explicit(&state->owner->nraw.bound, memory_order_acquire)) {
        tier = atomic_load_explicit(&state->owner->nraw.tier, memory_order_acquire);
        if (tier <= FX_Z63_NRAW_HIGH) return tier;
    }
    return FX_Z63_NRAW_HIGH;
}

static int build_category_menu(FxZ63Menu *state, FxNativeMenu *menu,
                               uint32_t page_id, uint32_t title_text,
                               uint32_t category,
                               const uintptr_t callbacks[5]) {
    if (!state || !menu || !state->owner || !callbacks) return 0;
    FxNativeEntry entries[Z63_GATE_MAX_FEATURES + 2u];
    uint32_t help[Z63_GATE_MAX_FEATURES + 2u];
    const z63_extension_gate_t *gate = &state->owner->fenestra_adapter.gate;
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < gate->count && i < Z63_GATE_MAX_FEATURES; ++i) {
        const z63_extension_entry_t *entry = &gate->entries[i];
        if (!entry->registered || entry->desc.category != category ||
            (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) != 0u)
            continue;
#ifdef FX_Z63_EMBEDDED
        if (!((state->owner->started_wlm | state->owner->disabled_wlm) & z63_wlm_bit(entry->desc.id_code))) continue;
#endif
        if (!feature_has_category_row(entry->desc.id_code))
            continue;
        uintptr_t action = feature_toggle_action(entry->desc.id_code);
        if (!action) continue;
        entries[count].text = i < CAT_ROW_TEXT_SLOTS ? CAT_ROW_TEXT_BASE + i
                                                     : CAT_ROW_TEXT_EXTRA;
        entries[count].row = 0x7fa0u + i;
        entries[count].submenu = 0u;
        entries[count].value = 0u;
        entries[count].action = action;
        entries[count].next = page_id;
        help[count] = FEATURE_HELP_TEXT_BASE + entry->desc.id_code;
        ++count;
    }
    if (category == Z63_CATEGORY_PHOTO && count < Z63_GATE_MAX_FEATURES + 2u) {
        entries[count] = (FxNativeEntry){
            WF_ENTRY_TEXT, 0x7e90u, 1u, 0u, (uintptr_t)handled, WAVEFORM_SETTINGS_PAGE
        };
        help[count] = MAIN_HELP_TEXT_BASE + 3u;
        ++count;
    }
    if (!count) return 1; /* empty categories have no parent link */
    const FxNativeMenuProfile profile = {
        setup(), state->donor_row, state->navigation, state->nav_terminal,
        0x2abu, {state->select_events[0], state->select_events[1],
                 state->select_events[2], state->select_events[3]},
        0x712u, FENESTRA_PAGE,
    };
    if (fx_native_menu_build(menu, &profile, page_id, title_text,
                             entries, count, callbacks) != FX_OK)
        return 0;
    for (uint32_t i = 0u; i < count; ++i)
        menu->rows[i].word[1] = help[i];
    return 1;
}

static uint32_t nlog_nr_current(const FxZ63Menu *state) {
    uint32_t level = FX_Z63_NLOG_NR_OFF;
    (void)fx_z63_item51_nlog_nr(state->owner, &level);
    return level < FX_Z63_NLOG_NR_COUNT ? level : FX_Z63_NLOG_NR_OFF;
}

static uint32_t log_current(const FxZ63Menu *state) {
    uint32_t type = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(state->owner, &type);
    return type < FX_Z63_LOG_COUNT ? type : FX_Z63_LOG_NLOG;
}

/* Stock 0x30fc/0x30ff are the ProRes/H.265 N-Log value labels. */
static uint32_t log_label_type(const FxZ63PortState *owner, int32_t id)
{
    if (!owner || (id != 0x30fc && id != 0x30ff))
        return FX_Z63_LOG_COUNT;
    uint32_t type = 0u, tone = 0u;
    uint32_t key = id == 0x30fc ? FX_Z63_PRO_RES_TONE_KEY
                                : FX_Z63_NLOG_NR_TONE_H265;
    if (!fx_z63_item51_log_type(owner, &type) ||
        type == FX_Z63_LOG_NLOG || type >= FX_Z63_LOG_COUNT)
        return FX_Z63_LOG_COUNT;
    uint32_t file_type = id == 0x30fc ? FX_Z63_LOG_FILE_PRORES :
                                       FX_Z63_LOG_FILE_H265_10;
    return fx_z63_video_native_get(key, &tone) == 1u &&
           tone == fx_z63_log_expected_tone(file_type, type) ? type :
                                                               FX_Z63_LOG_COUNT;
}

static uint32_t va_current(const FxZ63Menu *state) {
    uint32_t enabled = FX_Z63_VIEW_ASSIST_OFF;
    (void)fx_z63_item51_view_assist(state->owner, &enabled);
    return enabled < FX_Z63_VIEW_ASSIST_COUNT ? enabled : FX_Z63_VIEW_ASSIST_OFF;
}

static uint32_t lut_current(const FxZ63Menu *state) {
    uint32_t slot = FX_Z63_LUT3D_OFF;
    (void)fx_z63_item51_lut3d_slot(state->owner, &slot);
    return slot <= FX_Z63_LUT3D_OFF ? slot : FX_Z63_LUT3D_OFF;
}

static uint32_t lut_strength_current(const FxZ63Menu *state) {
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_DEFAULT;
    (void)fx_z63_item51_lut3d_strength(state->owner, &strength);
    return strength;
}

static uint32_t lut_route_current(const FxZ63Menu *state) {
    uint32_t route = FX_Z63_LUT3D_ROUTE_DEFAULT;
    (void)fx_z63_item51_lut3d_route(state->owner, &route);
    return route < FX_Z63_LUT3D_ROUTE_COUNT ? route : FX_Z63_LUT3D_ROUTE_DEFAULT;
}

static uint32_t lut_kind_current(const FxZ63Menu *state) {
    uint32_t kind = FX_Z63_LUT3D_KIND_CREATIVE;
    (void)fx_z63_item51_lut3d_kind(state->owner, &kind);
    return kind < FX_Z63_LUT3D_KIND_COUNT ? kind : FX_Z63_LUT3D_KIND_CREATIVE;
}

static uint32_t lut_photo_log_current(const FxZ63Menu *state) {
    uint32_t enabled = 0u;
    (void)fx_z63_item51_lut3d_photo_log(state->owner, &enabled);
    return enabled <= 1u ? enabled : 0u;
}

static int build_va_option_menu(FxZ63Menu *state) {
    if (!state || !state->monitor_installed) return 0;
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    FxNativeEntry entries[4] = {
        {LUT_MODE_OPT_TEXT, 0x7e50u, 0u, 0u, (uintptr_t)select_va_mode_off, VA_OPTION_PAGE},
        {LUT_MODE_OPT_TEXT + 1u, 0x7e51u, 0u, 0u, (uintptr_t)select_va_mode_monitor, VA_OPTION_PAGE},
        {LUT_MODE_OPT_TEXT + 2u, 0x7e52u, 0u, 0u, (uintptr_t)select_va_mode_burn, VA_OPTION_PAGE},
        {LUT_MODE_OPT_TEXT + 3u, 0x7e53u, 0u, 0u, (uintptr_t)select_va_mode_both, VA_OPTION_PAGE},
    };
    uint32_t count = 4u;
    const FxNativeMenuProfile profile = {
        &state->monitor_page, &state->monitor_rows[MONITOR_VIEW_ASSIST_ROW],
        state->navigation, state->nav_terminal, 0x2abu,
        {state->select_events[0], state->select_events[1],
         state->select_events[2], state->select_events[3]},
        0x712u, MONITOR_PAGE,
    };
    memset(&state->va_menu, 0, sizeof(state->va_menu));
    return fx_native_menu_build(&state->va_menu, &profile, VA_OPTION_PAGE,
                                VA_TITLE_TEXT, entries, count,
                                callbacks) == FX_OK;
}

static int sync_layouts(FxZ63Menu *state) {
    if (!state || !state->owner)
        return 0;
    uint32_t feature_mask = 0u;
    if (fx_z63_fenestra_feature_allowed(state->owner, "nraw_tier"))
        feature_mask |= FX_Z63_VIDEO_FEATURE_NRAW;
    if (fx_z63_fenestra_feature_allowed(state->owner, "h265_quality"))
        feature_mask |= FX_Z63_VIDEO_FEATURE_H265;
    if (fx_z63_fenestra_feature_allowed(state->owner, "desqueeze"))
        feature_mask |= FX_Z63_VIDEO_FEATURE_DESQ;
    if (fx_z63_fenestra_feature_allowed(state->owner, "item51.nlog_nr"))
        feature_mask |= FX_Z63_VIDEO_FEATURE_NLOG_NR;
    const int enable_va =
        fx_z63_fenestra_feature_allowed(state->owner, "item51.view_assist") != 0;
    const int enable_lut =
        fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut") != 0;
    if (enable_lut)
        feature_mask |= FX_Z63_VIDEO_FEATURE_LUT3D;
    const int enable_bl =
        state->bl_installed &&
        fx_z63_fenestra_feature_allowed(state->owner, "black_level") != 0;
    const uint32_t combined = feature_mask |
                              (enable_va ? UINT32_C(0x100) : 0u) |
                              (enable_bl ? UINT32_C(0x200) : 0u) |
                              (enable_lut ? UINT32_C(0x400) : 0u);
    if (state->layout_mask == combined)
        return 1;
    if (state->video_installed && state->stock_video_rows && state->stock_video_events) {
        FxZ63VideoLayout video_layout = {
            .nraw_row = 0x7f40u, .h265_row = 0x7f41u,
            .desq_row = 0x7f42u,
            .lut_row = 0x7f45u,
            .nraw_text = NRAW_ROW_TEXT, .h265_text = H265_ROW_TEXT,
            .desq_text = DESQ_ROW_TEXT,
            .lut_text = LUT_ROW_TEXT,
            .terminal = 0x3f2u, .nraw_page = NRAW_OPTION_PAGE,
            .h265_page = H265_OPTION_PAGE, .desq_page = DESQ_OPTION_PAGE,
            .nlog_nr_page = NLONR_OPTION_PAGE,
            .lut_page = LUT_OPTION_PAGE,
            .action = (uintptr_t)handled,
            .enable_nlog_nr = (feature_mask & FX_Z63_VIDEO_FEATURE_NLOG_NR) != 0u,
            .include_lut = 0,
        };
        uint32_t row_count = 0u;
        if (fx_z63_video_layout_filtered(state->video_rows, state->video_events,
                                         state->row_handlers, state->stock_video_rows,
                                         state->stock_video_events, FX_Z63_VIDEO_STOCK_ROWS,
                                         &video_layout, feature_mask, &row_count) != FX_OK)
            return 0;
        state->video_descriptor.rows = (uintptr_t)state->video_rows;
        state->video_descriptor.events = (uintptr_t)state->video_events;
        state->video_descriptor.count = (uint16_t)row_count;
        state->video_row_count = row_count;
        state->video_feature_mask = feature_mask;
    }
    if (state->monitor_installed && state->stock_monitor_rows && state->stock_monitor_events) {
        FxZ63MonitorLayout monitor_layout = {
            .row = MONITOR_VIEW_ASSIST_ROW,
            .terminal = 0x3f2u,
            .page = VA_OPTION_PAGE,
            .action = (uintptr_t)handled,
            .enabled = enable_va,
        };
        if (fx_z63_monitor_layout(state->monitor_events,
                                  state->row_handlers[FX_Z63_HANDLER_VIEW_ASSIST],
                                  state->stock_monitor_events,
                                  &monitor_layout) != FX_OK)
            return 0;
        if (enable_bl) {
            FxNativeRow *bl_row = &state->monitor_rows[MONITOR_BL_ROW];
            *bl_row = state->stock_monitor_rows[MONITOR_BL_ROW];
            bl_row->word[0] = BL_ROW_TEXT;
            bl_row->word[2] = 65535u;
            bl_row->word[4] = (bl_row->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
            bl_row->word[5] = 0xffffu;
            bl_row->word[6] = MONITOR_BL_ROW_ID;
            state->monitor_events[MONITOR_BL_ROW] = (uintptr_t)state->bl_handlers;
        } else {
            state->monitor_rows[MONITOR_BL_ROW] = state->stock_monitor_rows[MONITOR_BL_ROW];
            state->monitor_events[MONITOR_BL_ROW] = state->stock_monitor_events[MONITOR_BL_ROW];
        }
        state->monitor_feature_mask = enable_va ? 1u : 0u;
        if (!build_va_option_menu(state))
            return 0;
    }
    if (atomic_load_explicit(&state->ready, memory_order_acquire) &&
        fx_z63_item51_master(&state->owner->item51) &&
        !state->owner->item51.imenu_ready)
        fx_z63_imenu_prepare(state->owner);
    state->layout_mask = combined;
    return 1;
}

static int install_blacklevel_menu(FxZ63Menu *state, const FxNativeEvent *row29,
                                   const uintptr_t callbacks[5]) {
    if (!state || !callbacks || !state->monitor_installed || !state->stock_monitor_rows ||
        !state->stock_monitor_events || !row29)
        return 1;
    if (state->stock_monitor_rows[MONITOR_BL_ROW].word[6] != MONITOR_BL_ROW_ID ||
        state->stock_monitor_events[MONITOR_BL_ROW] != (uintptr_t)row29 ||
        row29[BL_EVENT_COUNT - 1u].event != UINT64_C(0x3f2))
        return 1;
    memcpy(state->bl_handlers, row29, sizeof(state->bl_handlers));
    uint32_t rewrites = 0u;
    for (uint32_t i = 0u; i < BL_EVENT_COUNT; ++i) {
        uint32_t event = (uint32_t)state->bl_handlers[i].event & 65535u;
        for (uint32_t k = 0u; k < 4u; ++k) {
            if (event == state->select_events[k]) {
                state->bl_handlers[i].callback = (uintptr_t)handled;
                state->bl_handlers[i].condition = 0u;
                state->bl_handlers[i].next = BL_OPTION_PAGE;
                ++rewrites;
            }
        }
    }
    if (rewrites != 4u ||
        state->bl_handlers[BL_EVENT_COUNT - 1u].event != UINT64_C(0x3f2))
        return 0;

    const FxNativeMenuProfile option_profile = {
        &state->monitor_page, &state->monitor_rows[MONITOR_BL_ROW], state->navigation,
        0x3f2u, 0x2abu, {state->select_events[0], state->select_events[1],
                         state->select_events[2], state->select_events[3]},
        0x712u, MONITOR_PAGE,
    };
    const FxNativeEntry entries[] = {
        {BL_OFF_TEXT, 0x7e60u, 0u, 0u, (uintptr_t)select_blacklevel_off, BL_OPTION_PAGE},
        {BL_ON_TEXT, 0x7e61u, 0u, 0u, (uintptr_t)select_blacklevel_on, BL_OPTION_PAGE},
    };
    if (fx_native_menu_build(&state->bl_menu, &option_profile, BL_OPTION_PAGE,
                             BL_TITLE_TEXT, entries,
                             (uint32_t)(sizeof(entries) / sizeof(*entries)),
                             callbacks) != FX_OK)
        return 0;
    state->bl_installed = 1u;
    return 1;
}

static int monitor_page_active(const void *window) {
    FxZ63Menu *state = menu_state();
    if (!state || !state->monitor_installed || !state->bl_installed || !window ||
        !fx_z63_item51_master(&state->owner->item51))
        return 0;
    return *(const uintptr_t *)((const uint8_t *)window + 0x50u) ==
           (uintptr_t)&state->monitor_descriptor;
}

uint64_t fx_z63_bl_menu_row_show(uint64_t window, uint32_t index, uint32_t state) {
    if (monitor_page_active((const void *)(uintptr_t)window) && index < MONITOR_STOCK_ROWS)
        state = 0u;
    return fx_z63_bl_stock_row_state(window, index, state);
}

void *fx_z63_bl_menu_row_value(uint64_t window, uint32_t id, uint32_t widget) {
    if (monitor_page_active((const void *)(uintptr_t)window) &&
        id == MONITOR_BL_ROW_ID && widget == UINT32_C(0x4dc0))
        return 0;
    return fx_z63_bl_stock_row_value(window, id, widget);
}

void fx_z63_bl_menu_offset(uint32_t group, uint32_t offset) {
    FxZ63PortState *port = fx_z63_cached_menu_owner();
    if (port && fx_z63_item51_master(&port->item51) &&
        group == 3u && offset == 2u)
        offset = 1u;
    fx_z63_bl_stock_cs_offset(group, offset);
}

uint32_t fx_z63_bl_menu_addable(uint32_t code) {
    FxZ63PortState *port = fx_z63_cached_menu_owner();
    if (port && fx_z63_item51_master(&port->item51) && code == UINT32_C(0x4033))
        return 0u;
    return fx_z63_bl_stock_addable(code);
}

static uint32_t prores_current(const FxZ63Menu *state) {
    uint32_t grade = 0u, readable = 0u, writable = 0u;
    if (state && fx_z63_prores_read(state->owner, &grade, &readable, &writable, 0u, 1) &&
        readable)
        return grade & 3u;
    return FX_Z63_PRO_RES_HQ;
}

static int install_lut_menus(FxZ63Menu *state,
                             const FxNativePage *video,
                             const FxNativeRow *video_rows,
                             const FxNativePage *monitor,
                             const FxNativeRow *monitor_rows) {
    if (!state || !video || !video_rows || !monitor || !monitor_rows)
        return 0;
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    const FxNativeMenuProfile video_profile = {
        video, &video_rows[NRAW_DONOR_ROW], state->navigation,
        state->nav_terminal, 0x2abu,
        {state->select_events[0], state->select_events[1],
         state->select_events[2], state->select_events[3]},
        0x712u, VIDEO_PAGE,
    };
    const FxNativeEntry lut_entries[] = {
        {LUT_OFF_TEXT, 0x7e70u, 0u, 0u, (uintptr_t)select_lut_off, LUT_OPTION_PAGE},
        {LUT_OPT_TEXT, 0x7e71u, 0u, 0u, (uintptr_t)select_lut_slot0, LUT_OPTION_PAGE},
        {LUT_OPT_TEXT + 1u, 0x7e72u, 0u, 0u, (uintptr_t)select_lut_slot1, LUT_OPTION_PAGE},
        {LUT_OPT_TEXT + 2u, 0x7e73u, 0u, 0u, (uintptr_t)select_lut_slot2, LUT_OPTION_PAGE},
        {LUT_OPT_TEXT + 3u, 0x7e74u, 0u, 0u, (uintptr_t)select_lut_slot3, LUT_OPTION_PAGE},
        {LUT_PREV_TEXT, 0x7e7au, 0u, 0u, (uintptr_t)select_lut_prev_page, LUT_OPTION_PAGE},
        {LUT_NEXT_TEXT, 0x7e7bu, 0u, 0u, (uintptr_t)select_lut_next_page, LUT_OPTION_PAGE},
        {LUT_SETTINGS_TEXT, 0x7e79u, 0u, 0u, (uintptr_t)handled, LUT_SETTINGS_PAGE},
    };
    const FxNativeEntry lut_settings_entries[] = {
        {LUT_STRENGTH_OPT_TEXT, 0x7e80u, 0u, 0u, (uintptr_t)select_lut_strength_100, LUT_SETTINGS_PAGE},
        {LUT_STRENGTH_OPT_TEXT + 1u, 0x7e81u, 0u, 0u, (uintptr_t)select_lut_strength_75, LUT_SETTINGS_PAGE},
        {LUT_STRENGTH_OPT_TEXT + 2u, 0x7e82u, 0u, 0u, (uintptr_t)select_lut_strength_50, LUT_SETTINGS_PAGE},
        {LUT_STRENGTH_OPT_TEXT + 3u, 0x7e83u, 0u, 0u, (uintptr_t)select_lut_strength_25, LUT_SETTINGS_PAGE},
        {LUT_KIND_OPT_TEXT, 0x7e84u, 0u, 0u, (uintptr_t)select_lut_kind_creative, LUT_SETTINGS_PAGE},
        {LUT_KIND_OPT_TEXT + 1u, 0x7e85u, 0u, 0u, (uintptr_t)select_lut_kind_passthrough, LUT_SETTINGS_PAGE},
        {LUT_PHOTO_LOG_TEXT, 0x7e86u, 0u, 0u, (uintptr_t)select_lut_photo_log_off, LUT_SETTINGS_PAGE},
        {LUT_PHOTO_LOG_TEXT + 1u, 0x7e87u, 0u, 0u, (uintptr_t)select_lut_photo_log_on, LUT_SETTINGS_PAGE},
    };
    return fx_native_menu_build(&state->lut_menu, &video_profile,
                                LUT_OPTION_PAGE, LUT_TITLE_TEXT,
                                lut_entries,
                                (uint32_t)(sizeof(lut_entries) / sizeof(*lut_entries)),
                                callbacks) == FX_OK &&
           fx_native_menu_build(&state->lut_settings_menu, &video_profile,
                                LUT_SETTINGS_PAGE, LUT_SETTINGS_TITLE_TEXT,
                                lut_settings_entries,
                                (uint32_t)(sizeof(lut_settings_entries) /
                                           sizeof(*lut_settings_entries)),
                                callbacks) == FX_OK;
}

#ifdef FX_Z63_EMBEDDED
extern _Atomic uint32_t fx_z63_ui_routes;
_Static_assert(FENESTRA_TEXT == 3285, "keep menu_filter text limit in sync");
#endif

void fx_z63_menu_detach(FxZ63PortState *owner) {
#ifdef FX_Z63_EMBEDDED
    atomic_store_explicit(&fx_z63_ui_routes, 0u, memory_order_release);
#endif
    if (!owner) return;
    uintptr_t active = atomic_load_explicit(&owner->menu, memory_order_acquire);
    if (!active) return;
    /* descriptor is the first member. Never overwrite a newer stock page. */
    FxZ63Menu *menu = (FxZ63Menu *)active;
    if (atomic_compare_exchange_strong(descriptor(), &active, stock_descriptor_addr())) {
        atomic_store_explicit(&menu->ready, 0u, memory_order_release);
        uintptr_t attributes = menu->published_attributes;
        uintptr_t fonts = menu->published_fonts;
        (void)atomic_compare_exchange_strong(attribute_root_slot(), &attributes, menu->previous_attributes);
        (void)atomic_compare_exchange_strong(font_root_slot(), &fonts, menu->previous_fonts);
    }
}

/* Keep room for Setup and the 29-language text bank while workers acquire
 * their private stacks. Release immediately before building the menu. */
void *fx_z63_menu_reserve(void) {
    return fx_card_boot_allocate(0, (uint32_t)sizeof(FxZ63Menu) + 128u * 1024u);
}

void fx_z63_menu_install(FxZ63PortState *owner) {
#ifdef FX_Z63_EMBEDDED
    if (!owner || !atomic_load_explicit(&owner->app_ready, memory_order_acquire) ||
        fx_card_port_boot_aborted()) return;
#endif
    if (!owner || atomic_load_explicit(&owner->menu, memory_order_acquire))
        return;
    FxNativePage *page = setup();
    uintptr_t stock_addr = stock_descriptor_addr();
    if ((page->identity >> 16) != SETUP_PAGE ||
        atomic_load_explicit(descriptor(), memory_order_acquire) != stock_addr)
        return;
    const FxNativeDescriptor *stock = (const FxNativeDescriptor *)stock_addr;
    if (!stock_descriptor_valid(stock))
        return;
    const FxNativeRow *rows = (const FxNativeRow *)stock->rows;
    const FxNativeEvent *navigation = stock_navigation();
    if (rows[DONOR_ROW].word[0] != 912u || navigation[55].event != 0x3f2u)
        return;
    _Atomic uintptr_t *font_root = font_root_slot();
    _Atomic uintptr_t *attribute_root = attribute_root_slot();
    const uint8_t *fonts = (const uint8_t *)atomic_load_explicit(font_root, memory_order_acquire);
    const uintptr_t *attributes = (const uintptr_t *)atomic_load_explicit(attribute_root, memory_order_acquire);
    const FxNativePage *video = 0;
    const FxNativeDescriptor *video_descriptor = 0;
    const FxNativeRow *video_rows = 0;
    const uintptr_t *video_events = 0;
    const FxNativePage *sound = 0;
    const FxNativeDescriptor *sound_descriptor = 0;
    const FxNativeRow *sound_rows = 0;
    const uintptr_t *sound_events = 0;
    const FxNativePage *monitor = 0;
    const FxNativeDescriptor *monitor_descriptor = 0;
    const FxNativeRow *monitor_rows = 0;
    const uintptr_t *monitor_events = 0;
    const FxNativeEvent *monitor_row29 = 0;
#if defined(__aarch64__)
    video = (const FxNativePage *)(uintptr_t)VIDEO_PAGE_ADDRESS;
    video_descriptor = (const FxNativeDescriptor *)(uintptr_t)VIDEO_DESCRIPTOR;
    if (video->identity != UINT32_C(0x010a0002) ||
        video->descriptor != VIDEO_DESCRIPTOR || video->callbacks != VIDEO_CALLBACKS ||
        video_descriptor->flags != UINT32_C(0x80001003) ||
        video_descriptor->header != UINT64_C(0x43cb3758) ||
        video_descriptor->rows != UINT64_C(0x43cb3868) ||
        video_descriptor->events != UINT64_C(0x43cb4028) ||
        video_descriptor->count != FX_Z63_VIDEO_STOCK_ROWS)
        return;
    video_rows = (const FxNativeRow *)video_descriptor->rows;
    video_events = (const uintptr_t *)video_descriptor->events;
    if (video_rows[NRAW_DONOR_ROW].word[6] != FX_Z63_VIDEO_NRAW_STOCK_ROW_ID ||
        !video_events[NRAW_DONOR_ROW] ||
        video_rows[19].word[6] != FX_Z63_VIDEO_ISO_STOCK_ROW_ID ||
        !video_events[19])
        return;
    monitor = (const FxNativePage *)(uintptr_t)MONITOR_PAGE_ADDRESS;
    monitor_descriptor = (const FxNativeDescriptor *)(uintptr_t)MONITOR_DESCRIPTOR;
    if (monitor->identity != UINT32_C(0x01930002) ||
        monitor->descriptor != MONITOR_DESCRIPTOR || monitor->callbacks != MONITOR_CALLBACKS ||
        monitor_descriptor->flags != UINT32_C(0x80001200) ||
        monitor_descriptor->header != MONITOR_HEADER ||
        monitor_descriptor->rows != MONITOR_ROWS_ADDRESS ||
        monitor_descriptor->events != MONITOR_EVENTS_ADDRESS ||
        monitor_descriptor->count != FX_Z63_MONITOR_STOCK_ROWS)
        return;
    monitor_rows = (const FxNativeRow *)monitor_descriptor->rows;
    monitor_events = (const uintptr_t *)monitor_descriptor->events;
    if (monitor_rows[MONITOR_VIEW_ASSIST_ROW].word[6] !=
            FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID ||
        !monitor_events[MONITOR_VIEW_ASSIST_ROW])
        return;
    monitor_row29 = (const FxNativeEvent *)(uintptr_t)MONITOR_ROW29_EVENTS;
    if (monitor_rows[MONITOR_BL_ROW].word[6] != MONITOR_BL_ROW_ID ||
        monitor_events[MONITOR_BL_ROW] != (uintptr_t)monitor_row29 ||
        monitor_row29[BL_EVENT_COUNT - 1u].event != UINT64_C(0x3f2))
        monitor_row29 = 0;
    /* The sound page's EG image address is not mapped at menu install. */
    sound = fx_z63_page_original(2u, FX_Z63_SOUND_PAGE);
    sound_descriptor = (const FxNativeDescriptor *)(uintptr_t)SOUND_DESCRIPTOR;
    if (sound && sound->identity == UINT32_C(0x02ef0002) &&
        sound->descriptor == SOUND_DESCRIPTOR &&
        sound_descriptor->flags == UINT32_C(0x80001002) &&
        sound_descriptor->header == UINT64_C(0x43e36d40) &&
        sound_descriptor->rows == UINT64_C(0x43e36e50) &&
        sound_descriptor->events == UINT64_C(0x43e36f58) &&
        sound_descriptor->count == FX_Z63_SOUND_STOCK_ROWS) {
        sound_rows = (const FxNativeRow *)sound_descriptor->rows;
        sound_events = (const uintptr_t *)sound_descriptor->events;
        if (sound_rows[2].word[6] != 0x3be1u || !sound_events[2])
            sound = 0;
    } else {
        sound = 0;
    }
#else
    if (fx_test_z63_video_page && fx_test_z63_video_descriptor) {
        video = fx_test_z63_video_page();
        video_descriptor = fx_test_z63_video_descriptor();
    }
    if (fx_test_z63_monitor_page && fx_test_z63_monitor_descriptor) {
        monitor = fx_test_z63_monitor_page();
        monitor_descriptor = fx_test_z63_monitor_descriptor();
        if (monitor && monitor_descriptor) {
            monitor_rows = (const FxNativeRow *)monitor_descriptor->rows;
            monitor_events = (const uintptr_t *)monitor_descriptor->events;
            if (fx_test_z63_monitor_row29_events)
                monitor_row29 = fx_test_z63_monitor_row29_events();
        }
    }
#endif
    if (video && video_descriptor) {
        video_rows = (const FxNativeRow *)video_descriptor->rows;
        video_events = (const uintptr_t *)video_descriptor->events;
        if (!video_rows || !video_events ||
            video_descriptor->count != FX_Z63_VIDEO_STOCK_ROWS ||
            video_rows[NRAW_DONOR_ROW].word[6] != FX_Z63_VIDEO_NRAW_STOCK_ROW_ID ||
            video_rows[19].word[6] != FX_Z63_VIDEO_ISO_STOCK_ROW_ID ||
            !video_events[NRAW_DONOR_ROW] || !video_events[19])
            return;
    }
    if (!fonts || !attributes || !attributes[1])
        return;

    FxZ63Menu *state = fx_card_boot_allocate(0, (uint32_t)sizeof(*state));
    if (!state)
        return;
    memset(state, 0, sizeof(*state));
    state->owner = owner;
    state->lut_scanned_log = UINT32_MAX;
    if (fx_z63_fenestra_gate_feature_enabled(owner, Z63_FEATURE_3D_LUT) && fx_z63_lut3d_scan(owner) > 0) {
        uint32_t init_log = FX_Z63_LOG_NLOG;
        (void)fx_z63_item51_log_type(owner, &init_log);
        state->lut_scanned_log = init_log < FX_Z63_LOG_COUNT ? init_log : FX_Z63_LOG_NLOG;
    }
    state->layout_mask = UINT32_MAX;
    state->donor_row = &rows[DONOR_ROW];
    state->nav_terminal = 0x3f2u;
    state->select_events[0] = 0x2b3u;
    state->select_events[1] = 0x2b8u;
    state->select_events[2] = 0x2ccu;
    state->select_events[3] = 0x2dbu;
    /* The native table has 56 records. Keep its first 14 and the terminator. */
    memcpy(state->navigation, navigation, 14u * sizeof(*navigation));
    state->navigation[14] = navigation[55];
    const FxNativeMenuProfile main_profile = {
        page, &rows[DONOR_ROW], state->navigation, 0x3f2u, 0x2abu,
        {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu}, 0x712u, SETUP_PAGE,
    };
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    /* Fenestra page owns the master switch, status, category entries, restore, and Back. */
    const FxNativeEntry main_entries[] = {
        {MASTER_SWITCH_TEXT, 0x7ff1u, 0u, 0u, (uintptr_t)toggle_master, FENESTRA_PAGE},
        {MASTER_STATUS_TEXT, 0x7ff2u, 0u, 0u, (uintptr_t)handled, FENESTRA_PAGE},
        {THERMAL_SWITCH_TEXT, 0x7ff9u, 0u, 0u, (uintptr_t)cycle_thermal_policy, FENESTRA_PAGE},
        {CAT_PHOTO_TEXT, 0x7ff3u, 1u, 0u, (uintptr_t)handled, PHOTO_CATEGORY_PAGE},
        {CAT_VIDEO_TEXT, 0x7ff4u, 1u, 0u, (uintptr_t)handled, VIDEO_CATEGORY_PAGE},
        {CAT_FOCUS_TEXT, 0x7ff5u, 1u, 0u, (uintptr_t)handled, FOCUS_CATEGORY_PAGE},
        {CAT_SYSTEM_TEXT, 0x7ff6u, 1u, 0u, (uintptr_t)handled, SYSTEM_CATEGORY_PAGE},
        {RESTORE_FACTORY_TEXT, 0x7ff7u, 0u, 0u, (uintptr_t)restore_factory, FENESTRA_PAGE},
    };
    static const uint16_t main_help[8u] = {
        MAIN_HELP_TEXT_BASE, MAIN_HELP_TEXT_BASE + 7u,
        MAIN_HELP_TEXT_BASE + 1u, MAIN_HELP_TEXT_BASE + 3u,
        MAIN_HELP_TEXT_BASE + 4u, MAIN_HELP_TEXT_BASE + 5u,
        MAIN_HELP_TEXT_BASE + 6u, MAIN_HELP_TEXT_BASE + 9u,
    };
    if (!build_category_menu(state, &state->photo_menu, PHOTO_CATEGORY_PAGE,
                             CAT_PHOTO_TITLE_TEXT, Z63_CATEGORY_PHOTO, callbacks) ||
        !build_category_menu(state, &state->video_category_menu, VIDEO_CATEGORY_PAGE,
                             CAT_VIDEO_TITLE_TEXT, Z63_CATEGORY_VIDEO, callbacks) ||
        !build_category_menu(state, &state->focus_menu, FOCUS_CATEGORY_PAGE,
                             CAT_FOCUS_TITLE_TEXT, Z63_CATEGORY_FOCUS, callbacks) ||
        !build_category_menu(state, &state->system_menu, SYSTEM_CATEGORY_PAGE,
                             CAT_SYSTEM_TITLE_TEXT, Z63_CATEGORY_SYSTEM, callbacks)) {
        fx_card_boot_release(0, state);
        return;
    }
    /* Compact entries and their help IDs together. Do not link empty pages. */
    const FxNativeMenu *categories[] = {
        &state->photo_menu, &state->video_category_menu, &state->focus_menu, &state->system_menu,
    };
    FxNativeEntry selected[FX_NATIVE_ROWS];
    uint16_t help_ids[FX_NATIVE_ROWS];
    uint32_t main_count = 0;
    for (uint32_t i = 0; i < 8u; ++i) {
#ifdef FX_Z63_EMBEDDED
        if (i == 2u) {
            const z63_extension_gate_t *g = &owner->fenestra_adapter.gate;
            for (uint32_t j=0; j<g->count && j<CAT_ROW_TEXT_SLOTS; ++j) {
                const z63_extension_entry_t *e=&g->entries[j];
                uint32_t id=e->desc.id_code;
                if (!(owner->installed_wlm & z63_wlm_bit(id)) || !e->registered ||
                    (e->desc.flags & Z63_EXT_FLAG_HIDDEN)) continue;
                uintptr_t action=feature_toggle_action(id);
                if (!action || main_count >= FX_NATIVE_ROWS-1u) continue;
                selected[main_count]=(FxNativeEntry){CAT_ROW_TEXT_BASE+j,0x7fa0u+j,0u,0u,action,FENESTRA_PAGE};
                help_ids[main_count++]=(uint16_t)(FEATURE_HELP_TEXT_BASE+id);
            }
            if (main_count < FX_NATIVE_ROWS - 1u) {
                selected[main_count] = (FxNativeEntry){
                    WF_ENTRY_TEXT, 0x7e90u, 1u, 0u, (uintptr_t)handled, WAVEFORM_SETTINGS_PAGE
                };
                help_ids[main_count++] = (uint16_t)(MAIN_HELP_TEXT_BASE + 3u);
            }
        }
        if (i >= 2u && i <= 6u) continue;
#endif
        if (i >= 3u && i <= 6u && !categories[i-3u]->descriptor.count) continue;
        selected[main_count] = main_entries[i];
        help_ids[main_count++] = main_help[i];
    }
    if (fx_native_menu_build(&state->menu, &main_profile, FENESTRA_PAGE, FENESTRA_TEXT,
                             selected, main_count, callbacks) != FX_OK ||
        fx_native_menu_link(state->entry, state->navigation, main_profile.terminal, main_profile.select_events,
                            (uintptr_t)handled, FENESTRA_PAGE) != FX_OK) {
        fx_card_boot_release(0, state);
        return;
    }
    for (uint32_t i = 0; i < main_count; ++i)
        state->menu.rows[i].word[1] = help_ids[i];
    {
        const FxNativeEntry wf_entries[] = {
            {WF_MODE_TEXT,   0x7e91u, 0u, 0u, (uintptr_t)cycle_wf_mode,   WAVEFORM_SETTINGS_PAGE},
            {WF_SIZE_TEXT,   0x7e92u, 0u, 0u, (uintptr_t)cycle_wf_size,   WAVEFORM_SETTINGS_PAGE},
            {WF_POS_TEXT,    0x7e93u, 0u, 0u, (uintptr_t)cycle_wf_pos,    WAVEFORM_SETTINGS_PAGE},
            {WF_TRANSP_TEXT, 0x7e94u, 0u, 0u, (uintptr_t)cycle_wf_transp, WAVEFORM_SETTINGS_PAGE},
        };
        FxNativeMenuProfile wf_profile = main_profile;
#ifdef FX_Z63_EMBEDDED
        wf_profile.back = FENESTRA_PAGE;
#else
        wf_profile.back = PHOTO_CATEGORY_PAGE;
#endif
        if (fx_native_menu_build(&state->waveform_menu, &wf_profile,
                                 WAVEFORM_SETTINGS_PAGE, WF_TITLE_TEXT,
                                 wf_entries,
                                 (uint32_t)(sizeof(wf_entries) / sizeof(*wf_entries)),
                                 callbacks) != FX_OK) {
            fx_card_boot_release(0, state);
            return;
        }
    }
    if (video && video_descriptor && video_rows && video_events) {
        const FxNativeEntry h265_entries[] = {
            {H265_OPT_TEXT, 0x7e00u, 0u, 0u, (uintptr_t)select_h265_100, H265_OPTION_PAGE},
            {H265_OPT_TEXT + 1u, 0x7e01u, 0u, 0u, (uintptr_t)select_h265_60, H265_OPTION_PAGE},
            {H265_OPT_TEXT + 2u, 0x7e02u, 0u, 0u, (uintptr_t)select_h265_45, H265_OPTION_PAGE},
            {H265_OPT_TEXT + 3u, 0x7e03u, 0u, 0u, (uintptr_t)select_h265_30, H265_OPTION_PAGE},
            {H265_OPT_TEXT + 4u, 0x7e04u, 0u, 0u, (uintptr_t)select_h265_20, H265_OPTION_PAGE},
        };
        const FxNativeEntry nraw_entries[] = {
            {NRAW_OPT_TEXT, 0x7e10u, 0u, 0u, (uintptr_t)select_nraw_high, NRAW_OPTION_PAGE},
            {NRAW_OPT_TEXT + 1u, 0x7e11u, 0u, 0u, (uintptr_t)select_nraw_fine, NRAW_OPTION_PAGE},
            {NRAW_OPT_TEXT + 2u, 0x7e12u, 0u, 0u, (uintptr_t)select_nraw_normal, NRAW_OPTION_PAGE},
            {NRAW_OPT_TEXT + 3u, 0x7e13u, 0u, 0u, (uintptr_t)select_nraw_basic, NRAW_OPTION_PAGE},
        };
        const FxNativeEntry desq_entries[] = {
            {DESQ_OPT_TEXT, 0x7e20u, 0u, 0u, (uintptr_t)select_desq_off, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 1u, 0x7e21u, 0u, 0u, (uintptr_t)select_desq_125, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 2u, 0x7e22u, 0u, 0u, (uintptr_t)select_desq_130, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 3u, 0x7e23u, 0u, 0u, (uintptr_t)select_desq_133, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 4u, 0x7e24u, 0u, 0u, (uintptr_t)select_desq_150, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 5u, 0x7e25u, 0u, 0u, (uintptr_t)select_desq_160, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 6u, 0x7e26u, 0u, 0u, (uintptr_t)select_desq_180, DESQ_OPTION_PAGE},
            {DESQ_OPT_TEXT + 7u, 0x7e27u, 0u, 0u, (uintptr_t)select_desq_200, DESQ_OPTION_PAGE},
        };
        const FxNativeEntry nlonr_entries[] = {
            {NLONR_OPT_TEXT, 0x7e40u, 0u, 0u, (uintptr_t)select_nlog_nr_high, NLONR_OPTION_PAGE},
            {NLONR_OPT_TEXT + 1u, 0x7e41u, 0u, 0u, (uintptr_t)select_nlog_nr_normal, NLONR_OPTION_PAGE},
            {NLONR_OPT_TEXT + 2u, 0x7e42u, 0u, 0u, (uintptr_t)select_nlog_nr_low, NLONR_OPTION_PAGE},
            {NLONR_OPT_TEXT + 3u, 0x7e43u, 0u, 0u, (uintptr_t)select_nlog_nr_off, NLONR_OPTION_PAGE},
        };
        const FxNativeMenuProfile option_profile = {
            video, &video_rows[NRAW_DONOR_ROW], state->navigation, 0x3f2u, 0x2abu,
            {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu}, 0x712u, VIDEO_PAGE,
        };
        if (fx_native_menu_build(&state->h265_menu, &option_profile, H265_OPTION_PAGE, H265_TITLE_TEXT,
                                 h265_entries, (uint32_t)(sizeof(h265_entries) / sizeof(*h265_entries)),
                                 callbacks) != FX_OK ||
            fx_native_menu_build(&state->nraw_menu, &option_profile, NRAW_OPTION_PAGE, NRAW_TITLE_TEXT,
                                 nraw_entries, (uint32_t)(sizeof(nraw_entries) / sizeof(*nraw_entries)),
                                 callbacks) != FX_OK ||
            fx_native_menu_build(&state->desq_menu, &option_profile, DESQ_OPTION_PAGE, DESQ_TITLE_TEXT,
                                 desq_entries, (uint32_t)(sizeof(desq_entries) / sizeof(*desq_entries)),
                                 callbacks) != FX_OK ||
            fx_native_menu_build(&state->nlonr_menu, &option_profile, NLONR_OPTION_PAGE,
                                 NLONR_TITLE_TEXT, nlonr_entries,
                                 (uint32_t)(sizeof(nlonr_entries) / sizeof(*nlonr_entries)),
                                 callbacks) != FX_OK) {
            fx_card_boot_release(0, state);
            return;
        }
        state->video_page = *video;
        state->video_descriptor = *video_descriptor;
        state->video_descriptor.rows = (uintptr_t)state->video_rows;
        state->video_descriptor.events = (uintptr_t)state->video_events;
        state->video_page.descriptor = (uintptr_t)&state->video_descriptor;
        state->stock_video_rows = video_rows;
        state->stock_video_events = video_events;
        state->stock_video_donor = &video_rows[NRAW_DONOR_ROW];
        state->video_installed = 1u;
#if defined(__aarch64__)
        const FxNativePage *ft = fx_z63_page_original(2u, VIDEO_FILE);
        const FxNativePage *tn = fx_z63_page_original(2u, VIDEO_TONE);
        if (video_original(ft, 0) && video_original(tn, 1)) {
            video_build(&state->files, ft, (uintptr_t)video_file_entry, 0, PRORES_OPT_TEXT);
            state->files.rows[13].word[0] = R3D_FILE_TEXT;
            video_build(&state->tones, tn, (uintptr_t)video_tone_entry, (uintptr_t)video_pick, LOG_OPT_TEXT);
            state->files.callbacks[4] = (uintptr_t)video_file_refresh;
            video_bind_moves(&state->files, 0, (uintptr_t)video_move);
            video_bind_moves(&state->tones, 1, (uintptr_t)video_move);
            state->video_ready = 1u;
        }
#endif
    }
    if (monitor && monitor_descriptor && monitor_rows && monitor_events) {
        const FxNativeEntry va_entries[] = {
            {LUT_MODE_OPT_TEXT, 0x7e50u, 0u, 0u, (uintptr_t)select_va_mode_off, VA_OPTION_PAGE},
            {LUT_MODE_OPT_TEXT + 1u, 0x7e51u, 0u, 0u, (uintptr_t)select_va_mode_monitor, VA_OPTION_PAGE},
            {LUT_MODE_OPT_TEXT + 2u, 0x7e52u, 0u, 0u, (uintptr_t)select_va_mode_burn, VA_OPTION_PAGE},
            {LUT_MODE_OPT_TEXT + 3u, 0x7e53u, 0u, 0u, (uintptr_t)select_va_mode_both, VA_OPTION_PAGE},
        };
        const FxNativeMenuProfile monitor_option_profile = {
            monitor, &monitor_rows[MONITOR_VIEW_ASSIST_ROW], state->navigation,
            0x3f2u, 0x2abu, {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu}, 0x712u, MONITOR_PAGE,
        };
        if (fx_native_menu_build(&state->va_menu, &monitor_option_profile, VA_OPTION_PAGE,
                                 VA_TITLE_TEXT, va_entries,
                                 (uint32_t)(sizeof(va_entries) / sizeof(*va_entries)),
                                 callbacks) != FX_OK) {
            fx_card_boot_release(0, state);
            return;
        }
        state->monitor_page = *monitor;
        state->monitor_descriptor = *monitor_descriptor;
        memcpy(state->monitor_rows, monitor_rows, sizeof(state->monitor_rows));
        memcpy(state->monitor_events, monitor_events, sizeof(state->monitor_events));
        state->monitor_descriptor.rows = (uintptr_t)state->monitor_rows;
        state->monitor_descriptor.events = (uintptr_t)state->monitor_events;
        state->monitor_page.descriptor = (uintptr_t)&state->monitor_descriptor;
        state->stock_monitor_rows = monitor_rows;
        state->stock_monitor_events = monitor_events;
        state->monitor_installed = 1u;
        if (!install_blacklevel_menu(state, monitor_row29, callbacks)) {
            fx_card_boot_release(0, state);
            return;
        }
    }
    if (state->video_installed && state->monitor_installed &&
        !install_lut_menus(state, video, video_rows, monitor, monitor_rows)) {
        fx_card_boot_release(0, state);
        return;
    }
    (void)sync_layouts(state);
    if (sound && sound_descriptor && sound_rows && sound_events) {
        state->sound_page = *sound;
        state->sound_descriptor = *sound_descriptor;
        state->sound_descriptor.rows = (uintptr_t)state->sound_rows;
        state->sound_descriptor.events = (uintptr_t)state->sound_events;
        state->sound_descriptor.count = FX_Z63_SOUND_ROWS;
        state->sound_page.descriptor = (uintptr_t)&state->sound_descriptor;
        const FxZ63SoundLayout sound_layout = {
            .row_text = WAV_ROW_TEXT, .row_id = 0x7f50u,
            .action = (uintptr_t)handled, .page = WAV_OPTION_PAGE,
        };
        const FxNativeEntry wav_entries[] = {
            {WAV_OPT_TEXT, 0x7f60u, 0u, 0u, (uintptr_t)select_wav_off, WAV_OPTION_PAGE},
            {WAV_OPT_TEXT + 1u, 0x7f61u, 0u, 0u, (uintptr_t)select_wav_1, WAV_OPTION_PAGE},
            {WAV_OPT_TEXT + 2u, 0x7f62u, 0u, 0u, (uintptr_t)select_wav_2, WAV_OPTION_PAGE},
            {WAV_OPT_TEXT + 3u, 0x7f63u, 0u, 0u, (uintptr_t)select_wav_3, WAV_OPTION_PAGE},
            {WAV_OPT_TEXT + 4u, 0x7f64u, 0u, 0u, (uintptr_t)select_wav_4, WAV_OPTION_PAGE},
        };
        const FxNativeMenuProfile wav_profile = {
            &state->sound_page, &state->sound_rows[1],
            (const FxNativeEvent *)(uintptr_t)sound_events[2],
            0x3f2u, 0x2abu, {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu},
            0x712u, FX_Z63_SOUND_PAGE,
        };
        if (fx_z63_sound_layout(state->sound_rows, state->sound_events,
                                state->sound_extra, sound_rows, sound_events,
                                FX_Z63_SOUND_STOCK_ROWS, &sound_layout) != FX_OK ||
            fx_native_menu_build(&state->wav_menu, &wav_profile,
                                 WAV_OPTION_PAGE, WAV_TITLE_TEXT, wav_entries,
                                 (uint32_t)(sizeof(wav_entries) /
                                            sizeof(*wav_entries)),
                                 callbacks) != FX_OK) {
            fx_card_boot_release(0, state);
            return;
        }
        state->sound_installed = 1u;
    }

#if defined(__aarch64__)
    {
        FxNativePage *page_image =
            fx_z63_page_original(2u, FX_Z63_PHOTO_IMAGE_PAGE);
        FxNativePage *page_area =
            fx_z63_page_original(2u, FX_Z63_PHOTO_AREA_PAGE);
        FxNativePage *page_tone =
            fx_z63_page_original(2u, FX_Z63_PHOTO_TONE_PAGE);
        if (!page_image || !page_area || !page_tone ||
            page_image->identity != UINT32_C(0x002b0002) ||
            page_image->descriptor != UINT64_C(0xa028d8560) ||
            page_image->callbacks != UINT64_C(0xa028f3808) ||
            page_area->identity != UINT32_C(0x002c0002) ||
            page_area->descriptor != UINT64_C(0xa028d85b0) ||
            page_area->callbacks != UINT64_C(0xa028f3830) ||
            page_tone->identity != UINT32_C(0x002d0002) ||
            page_tone->descriptor != UINT64_C(0xa028d8600) ||
            page_tone->callbacks != UINT64_C(0xa028f36f0)) {
            fx_card_boot_release(0, state);
            return;
        }
        const FxNativeDescriptor *desc_image =
            (const FxNativeDescriptor *)(uintptr_t)UINT64_C(0xa028d8560);
        const FxNativeDescriptor *desc_area =
            (const FxNativeDescriptor *)(uintptr_t)UINT64_C(0xa028d85b0);
        const FxNativeDescriptor *desc_tone =
            (const FxNativeDescriptor *)(uintptr_t)UINT64_C(0xa028d8600);
        const FxNativeRow *rows_image =
            (const FxNativeRow *)(uintptr_t)UINT64_C(0x43eabdf0);
        const FxNativeRow *rows_area =
            (const FxNativeRow *)(uintptr_t)UINT64_C(0x43eabfac);
        const FxNativeRow *rows_tone =
            (const FxNativeRow *)(uintptr_t)UINT64_C(0x43eac28c);
        const uintptr_t *events_image =
            (const uintptr_t *)(uintptr_t)UINT64_C(0x43eabe48);
        const uintptr_t *events_area =
            (const uintptr_t *)(uintptr_t)UINT64_C(0x43eac088);
        const uintptr_t *events_tone =
            (const uintptr_t *)(uintptr_t)UINT64_C(0x43eac2e8);
        if (desc_image->rows != (uintptr_t)rows_image ||
            desc_image->events != (uintptr_t)events_image ||
            desc_area->flags != UINT32_C(0x80001008) || desc_area->count != 5u ||
            desc_area->rows != (uintptr_t)rows_area ||
            desc_area->events != (uintptr_t)events_area ||
            desc_tone->flags != UINT32_C(0x80001008) || desc_tone->count != 2u ||
            desc_tone->rows != (uintptr_t)rows_tone ||
            desc_tone->events != (uintptr_t)events_tone ||
            events_image[1] != UINT64_C(0x43f0a920) ||
            events_area[4] != UINT64_C(0x43f0b420) ||
            events_tone[0] != UINT64_C(0x43f0b660)) {
            fx_card_boot_release(0, state);
            return;
        }
        const FxNativeEvent *handlers_image =
            (const FxNativeEvent *)(uintptr_t)events_image[1];
        const FxNativeEvent *handlers_area =
            (const FxNativeEvent *)(uintptr_t)UINT64_C(0x43f0ab20);
        const FxNativeEvent *handlers_tone =
            (const FxNativeEvent *)(uintptr_t)events_tone[0];
        const uintptr_t *stock_callbacks_area =
            (const uintptr_t *)(uintptr_t)UINT64_C(0xa028f3830);
        if (fx_z63_photo_image_area_layout(
                &state->image_area_menu, page_image, desc_image, rows_image,
                events_image, handlers_image, NULL, RAW_UNCROP_ROW_TEXT,
                FX_Z63_PHOTO_RAW_ROW_ID) != FX_OK ||
            fx_z63_photo_area_layout(
                &state->area_menu, page_area, desc_area, rows_area, events_area,
                handlers_area, stock_callbacks_area, AREA_43_TEXT, AREA_239_TEXT,
                AREA_XPAN_TEXT) != FX_OK ||
            fx_z63_photo_tone_layout(
                &state->tone_menu, page_tone, desc_tone, rows_tone, events_tone,
                handlers_tone, SDR_MODE_TEXT, FX_Z63_PHOTO_SDR_PAGE) != FX_OK) {
            fx_card_boot_release(0, state);
            return;
        }
        const FxNativeEntry sdr_entries[] = {
            {SDR_OPT_TEXT, 0x7f73u, 0u, 0u,
             (uintptr_t)fx_z63_photo_select_jpeg, FX_Z63_PHOTO_SDR_PAGE},
            {SDR_OPT_TEXT + 1u, 0x7f74u, 0u, 0u,
             (uintptr_t)fx_z63_photo_select_heif, FX_Z63_PHOTO_SDR_PAGE},
        };
        const FxNativeMenuProfile sdr_profile = {
            page_tone, &rows_tone[0], state->navigation,
            0x3f2u, 0x2abu, {0x2b3u, 0x2b8u, 0x2ccu, 0x2dbu},
            FX_Z63_PHOTO_SDR_PAGE, FX_Z63_PHOTO_TONE_PAGE,
        };
        if (fx_native_menu_build(
                &state->sdr_menu, &sdr_profile, FX_Z63_PHOTO_SDR_PAGE,
                SDR_TITLE_TEXT, sdr_entries, 2u, callbacks) != FX_OK) {
            fx_card_boot_release(0, state);
            return;
        }
        state->photo_stock_image = page_image;
        state->photo_stock_area = page_area;
        state->photo_stock_tone = page_tone;
        state->photo_installed = 1u;
    }
    {
        const FxNativePage *frame = (const FxNativePage *)(uintptr_t)FRAME_PAGE_ADDRESS;
        const FxNativeDescriptor *frame_descriptor =
            (const FxNativeDescriptor *)(uintptr_t)FRAME_DESCRIPTOR;
        if (frame->identity == UINT32_C(0x01180002) &&
            frame->descriptor == FRAME_DESCRIPTOR && frame->callbacks == FRAME_CALLBACKS &&
            frame_descriptor->flags == UINT32_C(0x80001000) &&
            frame_descriptor->header == FRAME_HEADER &&
            frame_descriptor->rows == FRAME_ROWS_ADDRESS &&
            frame_descriptor->events == FRAME_EVENTS_ADDRESS &&
            frame_descriptor->count == FX_Z63_FRAME_ROWS) {
            state->frame_page = *frame;
            state->frame_descriptor = *frame_descriptor;
            memcpy(state->frame_rows, (const void *)FRAME_ROWS_ADDRESS, sizeof(state->frame_rows));
            memcpy(state->frame_events, (const void *)FRAME_EVENTS_ADDRESS,
                   sizeof(state->frame_events));
            if (fx_z63_frame_layout_prepare(state->frame_rows) == FX_OK) {
                state->frame_descriptor.rows = (uintptr_t)state->frame_rows;
                state->frame_descriptor.events = (uintptr_t)state->frame_events;
                state->frame_page.descriptor = (uintptr_t)&state->frame_descriptor;
                state->frame_installed = 1u;
            }
        }
    }
#endif

    state->descriptor = *stock;
    memcpy(state->rows + 1, rows, STOCK_ROWS * sizeof(*rows));
    memcpy(state->events + 1, (const void *)stock->events, STOCK_ROWS * sizeof(*state->events));
    state->rows[0] = rows[DONOR_ROW];
    state->rows[0].word[0] = FENESTRA_TEXT;
    state->rows[0].word[2] = 65535u;
    state->rows[0].word[6] = 0x7ff0u;
    state->events[0] = (uintptr_t)state->entry;
    state->descriptor.rows = (uintptr_t)state->rows;
    state->descriptor.events = (uintptr_t)state->events;
    sync_setup_rows(state);
    (void)sync_layouts(state);

    FxNativeTextBank *bank = 0;
    if (fx_native_text_bank_create((FxIndexMemory){0, fx_card_boot_allocate, fx_card_boot_release}, fonts, attributes,
                                   FENESTRA_TEXT, 29u, TEXT_BANK_END, fonts[912],
                                   ((const uint8_t *)attributes[1])[912], &bank) != FX_OK) {
        fx_card_boot_release(0, state);
        return;
    }
    uintptr_t empty = 0u;
    if (fx_card_port_boot_aborted() || !atomic_compare_exchange_strong(&owner->menu, &empty, (uintptr_t)state)) {
        fx_card_boot_release(0, bank);
        fx_card_boot_release(0, state);
        return;
    }
    state->previous_fonts = (uintptr_t)fonts;
    state->previous_attributes = (uintptr_t)attributes;
    state->published_fonts = (uintptr_t)bank->fonts;
    state->published_attributes = (uintptr_t)bank->attributes;
    uintptr_t stock_font = (uintptr_t)fonts;
    uintptr_t stock_attributes = (uintptr_t)attributes;
    /* Stock widgets can retain either generation of the resource roots. */
    if (!atomic_compare_exchange_strong(font_root, &stock_font, (uintptr_t)bank->fonts)) {
        fx_card_boot_release(0, bank);
        atomic_store_explicit(&owner->menu, 0u, memory_order_release);
        fx_card_boot_release(0, state);
        return;
    }
    if (atomic_compare_exchange_strong(attribute_root, &stock_attributes, (uintptr_t)bank->attributes)) {
        uintptr_t stock_descriptor = stock_addr;
        if (!fx_card_port_boot_aborted()) {
            atomic_store_explicit(&state->ready, 1u, memory_order_release);
#ifdef FX_Z63_EMBEDDED
            /* Publish callbacks before any widget can observe the new row. */
            atomic_store_explicit(&fx_z63_ui_routes, owner->installed_wlm ? 3u : 1u, memory_order_release);
#endif
            if (atomic_compare_exchange_strong(descriptor(), &stock_descriptor, (uintptr_t)&state->descriptor)) {
                if (fx_card_port_boot_aborted()) fx_z63_menu_detach(owner);
                else if (fx_z63_item51_master(&owner->item51))
                    fx_z63_imenu_prepare(owner);
                return;
            }
#ifdef FX_Z63_EMBEDDED
            atomic_store_explicit(&fx_z63_ui_routes, 0u, memory_order_release);
#endif
            atomic_store_explicit(&state->ready, 0u, memory_order_release);
        }
        uintptr_t new_attributes = (uintptr_t)bank->attributes;
        (void)atomic_compare_exchange_strong(attribute_root, &new_attributes, (uintptr_t)attributes);
    }
    uintptr_t new_font = (uintptr_t)bank->fonts;
    (void)atomic_compare_exchange_strong(font_root, &new_font, (uintptr_t)fonts);
    /* The bank was visible to stock readers, but the menu descriptor was never published. */
    atomic_store_explicit(&owner->menu, 0u, memory_order_release);
    fx_card_boot_release(0, state);
}

static int custom_option_page(uint32_t page) {
    return page == H265_OPTION_PAGE || page == NRAW_OPTION_PAGE ||
           page == DESQ_OPTION_PAGE || page == PRORES_OPTION_PAGE ||
           page == NLONR_OPTION_PAGE ||
           page == LOG_OPTION_PAGE || page == VA_OPTION_PAGE ||
           page == BL_OPTION_PAGE || page == LUT_OPTION_PAGE ||
           0 || page == LUT_SETTINGS_PAGE || page == WAVEFORM_SETTINGS_PAGE ||
           0;
}

FxNativePage *fx_z63_menu_page(uint32_t group, uint32_t id) {
    if (group != 2u) return fx_z63_page_original(group, id);
    uint32_t page = id & 65535u;
    if (page == 0x701au || page == 0x701cu) return 0;
    if (page == PRORES_OPTION_PAGE || page == LOG_OPTION_PAGE) return 0;
    /* No lazy allocation or publication on the caller's stack. */
    if (page == SETUP_PAGE) return fx_z63_page_original(group, id);
    FxZ63Menu *state = menu_state();
    if (state) {
        if (page == FENESTRA_PAGE) return &state->menu.page;
        if (page == PHOTO_CATEGORY_PAGE) return &state->photo_menu.page;
        if (page == VIDEO_CATEGORY_PAGE) return &state->video_category_menu.page;
        if (page == FOCUS_CATEGORY_PAGE) return &state->focus_menu.page;
        if (page == SYSTEM_CATEGORY_PAGE) return &state->system_menu.page;
        if (page == WAVEFORM_SETTINGS_PAGE) return &state->waveform_menu.page;
        (void)sync_layouts(state);
        if (state->photo_installed &&
            fx_z63_photo_tools_menu_allowed(state->owner)) {
            if (page == FX_Z63_PHOTO_IMAGE_PAGE &&
                state->photo_stock_image &&
                state->photo_stock_image->descriptor == UINT64_C(0xa028d8560))
                return &state->image_area_menu.page;
            if (page == FX_Z63_PHOTO_AREA_PAGE &&
                state->photo_stock_area &&
                state->photo_stock_area->descriptor == UINT64_C(0xa028d85b0)) {
                uint32_t synced = FX_Z63_PHOTO_AREA_FX;
                (void)fx_z63_photo_tools_sync_area(state->owner, &synced);
                return &state->area_menu.page;
            }
            if (page == FX_Z63_PHOTO_TONE_PAGE &&
                state->photo_stock_tone &&
                state->photo_stock_tone->descriptor == UINT64_C(0xa028d8600)) {
                return fx_z63_photo_tools_sdr_menu_allowed(state->owner)
                    ? &state->tone_menu.page
                    : (FxNativePage *)state->photo_stock_tone;
            }
            if (page == FX_Z63_PHOTO_SDR_PAGE &&
                fx_z63_photo_tools_sdr_menu_allowed(state->owner) &&
                state->sdr_menu.page.identity != 0u)
                return &state->sdr_menu.page;
        }
        if (state->frame_installed && page == FRAME_PAGE_ID &&
            fx_z63_item51_master(&state->owner->item51) &&
                (menu_file_type() == 6u || menu_file_type() == 2u ||
                 menu_file_type() == 3u))
            return &state->frame_page;
        if (page == FX_Z63_PHOTO_SDR_PAGE)
            return 0;
        if (page == FX_Z63_PIXEL_RETOUCH_PAGE || page == FX_Z63_PIXEL_PAGE ||
            page == FX_Z63_PIXEL_FRAMES_PAGE) {
            if (fx_z63_pixel_shift_allowed(state->owner)) {
                FxNativePage *pixel = fx_z63_pixel_menu_page(&state->pixel_menu,
                                                             state->owner, page);
                if (pixel) return pixel;
                if (page != FX_Z63_PIXEL_RETOUCH_PAGE) return 0;
            } else if (page != FX_Z63_PIXEL_RETOUCH_PAGE) {
                return 0;
            }
        }
        if (fx_z63_item51_master(&state->owner->item51)) {
            if (state->video_installed) {
#if defined(__aarch64__)
                FxZ63PortState *owner = state->owner;
                if (video_custom_page(page, fx_z63_item51_master(&state->owner->item51),
                                      (int)state->video_ready, (int)state->video_fault,
                                      video_grades(owner), video_logs(owner),
                                      video_r3d(owner)))
                    return page == VIDEO_FILE ? &state->files.page : &state->tones.page;
#endif
                if (page == VIDEO_PAGE && state->video_feature_mask != 0u)
                    return &state->video_page;
                if (page == H265_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "h265_quality"))
                    return &state->h265_menu.page;
                if (page == NRAW_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "nraw_tier"))
                    return &state->nraw_menu.page;
                if (page == DESQ_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "desqueeze"))
                    return &state->desq_menu.page;
                if (page == NLONR_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "item51.nlog_nr"))
                    return &state->nlonr_menu.page;
                if (page == LUT_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut")) {
                    /* Use the catalog built by the attach worker. */
                    return &state->lut_menu.page;
                }
                if (page == LUT_SETTINGS_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut"))
                    return &state->lut_settings_menu.page;
            }
            if (state->monitor_installed) {
                if (page == MONITOR_PAGE &&
                    (state->monitor_feature_mask != 0u || state->bl_installed))
                    return &state->monitor_page;
                if (page == VA_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "item51.view_assist"))
                    return &state->va_menu.page;
                if (page == BL_OPTION_PAGE && state->bl_installed)
                    return &state->bl_menu.page;
            }
        }
        if (custom_option_page(page))
            return 0;
        if (state->sound_installed &&
            fx_z63_wav_shutter_allowed(state->owner)) {
            if (page == FX_Z63_SOUND_PAGE) return &state->sound_page;
            if (page == WAV_OPTION_PAGE) return &state->wav_menu.page;
        }
        if (page == WAV_OPTION_PAGE)
            return 0;
        if (page == 0x92u) {
            FxNativePage *ai_af = fx_z63_ai_menu_page(&state->ai_menu, state->owner, page);
            FxNativePage *ov_af = fx_z63_af_overlay_menu_page(state->owner, page);
            if (ai_af && ov_af) {
                const FxNativeDescriptor *ad =
                    (const FxNativeDescriptor *)(uintptr_t)ai_af->descriptor;
                const FxNativeDescriptor *od =
                    (const FxNativeDescriptor *)(uintptr_t)ov_af->descriptor;
                if (ad && od && ad->count == 8u && od->count == 8u) {
                    const FxNativeRow *ar = (const FxNativeRow *)(uintptr_t)ad->rows;
                    const uintptr_t *ae = (const uintptr_t *)(uintptr_t)ad->events;
                    const FxNativeRow *orw = (const FxNativeRow *)(uintptr_t)od->rows;
                    const uintptr_t *oe = (const uintptr_t *)(uintptr_t)od->events;
                    state->af_page = *ai_af;
                    state->af_descriptor = *ad;
                    memcpy(state->af_rows, ar, 8u * sizeof(state->af_rows[0]));
                    memcpy(state->af_events, ae, 8u * sizeof(state->af_events[0]));
                    state->af_rows[8] = orw[7];
                    state->af_events[8] = oe[7];
                    state->af_descriptor.rows = (uintptr_t)state->af_rows;
                    state->af_descriptor.events = (uintptr_t)state->af_events;
                    state->af_descriptor.count = 9u;
                    state->af_page.descriptor = (uintptr_t)&state->af_descriptor;
                    return &state->af_page;
                }
            }
            if (ai_af) return ai_af;
            if (ov_af) return ov_af;
        }
        FxNativePage *af_overlay = fx_z63_af_overlay_menu_page(state->owner, page);
        if (af_overlay) return af_overlay;
        if (page == FX_Z63_AF_OVERLAY_PAGE) return 0;
        if (page == FX_Z63_AI_MODEL_PAGE)
            return fx_z63_ai_menu_page(&state->ai_menu, state->owner, page);
        if (page == 0x266u || page == 0x169u || page == 0x16au) {
            FxNativePage *ai = fx_z63_ai_menu_page(&state->ai_menu,
                                                   state->owner, page);
            if (ai) return ai;
        }
    }
    if (page == FX_Z63_AI_MODEL_PAGE || page == FX_Z63_AF_OVERLAY_PAGE ||
        page == FX_Z63_PIXEL_PAGE || page == FX_Z63_PIXEL_FRAMES_PAGE)
        return 0;
    return fx_z63_page_original(group, id);
}

static const uint16_t *ext_feature_label(uint32_t id_code, uint32_t li) {
    static const uint16_t labels[FEATURE_HELP_TEXT_COUNT][2][16] = {
        [Z63_FEATURE_BATTERY_GUARD]   = {u"电池保护",     u"電池保護"},
        [Z63_FEATURE_CFGMENU]         = {u"Z63 配置菜单", u"Z63 配置選單"},
        [Z63_FEATURE_COMPOSE]         = {u"构图向导",     u"構圖嚮導"},
        [Z63_FEATURE_FALSE_COLOR]     = {u"伪色显示",     u"偽色顯示"},
        [Z63_FEATURE_GYRO_GCSV]       = {u"陀螺仪导出",   u"陀螺儀匯出"},
        [Z63_FEATURE_H265_QUALITY]    = {u"H.265 码率",   u"H.265 碼率"},
        [Z63_FEATURE_AI_MODEL_SWITCH] = {u"AI 对焦模型",  u"AI 對焦模型"},
        [Z63_FEATURE_NRAW_TIER]       = {u"N-RAW 画质",   u"N-RAW 畫質"},
        [Z63_FEATURE_PAIRED_HDR]      = {u"HDR 配对曝光", u"HDR 配對曝光"},
        [Z63_FEATURE_PHOTO_PRESETS]   = {u"照片工具",     u"相片工具"},
        [Z63_FEATURE_PRO_RES_CTRL]    = {u"ProRes 422 档位", u"ProRes 422 檔位"},
        [Z63_FEATURE_R3D_NE]          = {u"R3D NE 录制",  u"R3D NE 錄製"},
        [Z63_FEATURE_RAW_QUALITY]     = {u"RAW 画质",     u"RAW 畫質"},
        [Z63_FEATURE_VIDEO_COLOR_LUT] = {u"Log/View Assist", u"Log/View Assist"},
        [Z63_FEATURE_ZH_FONT]         = {u"MiSans 中文字体", u"MiSans 中文字体"},
        [Z63_FEATURE_RAW_PRECAPTURE]  = {u"高速连拍 RAW",   u"高速預拍 RAW"},
        [Z63_FEATURE_WAV_SHUTTER]     = {u"自定义快门声",   u"自定快門聲"},
        [Z63_FEATURE_NLOG_NR]         = {u"N-Log 高 ISO 降噪", u"N-Log 高 ISO 降噪"},
        [Z63_FEATURE_LOG_TYPE]        = {u"Log 格式",      u"Log 格式"},
        [Z63_FEATURE_VIEW_ASSIST]     = {u"Log 监看辅助",  u"Log 顯示"},
        [Z63_FEATURE_AF_SUBJECT_OVERLAY] = {u"单点 AF 主体叠加", u"單點 AF 主體疊加"},
        [Z63_FEATURE_DESQUEEZE]       = {u"变形反挤压监看", u"變形反擠壓顯示"},
        [Z63_FEATURE_DEBUG_BRIDGE]    = {u"只读调试桥",     u"安全偵錯橋"},
        [Z63_FEATURE_CARD_WRITE]      = {u"卡写入 Card write", u"卡寫入 Card write"},
        [Z63_FEATURE_PIXEL_SHIFT]     = {u"像素位移合成",   u"像素位移合成"},
        [Z63_FEATURE_PHOTO_TOOLS]     = {u"照片画幅与格式", u"相片畫幅與格式"},
        [Z63_FEATURE_3D_LUT]          = {u"自定义 3D LUT",  u"卡上 3D LUT"},
        [Z63_FEATURE_BLACKLEVEL]      = {u"黑电平闪烁修复", u"黑電平閃爍修復"},
        [Z63_FEATURE_THERMAL_STOP]    = {u"热保护停止", u"熱保護停止"},
        [Z63_FEATURE_PHOTO_ENHANCE]   = {u"照片增强", u"相片增強"},
        [Z63_FEATURE_SAFE_FORMAT]     = {u"格卡保护", u"格卡保護"},
        [Z63_FEATURE_DEHAZE]          = {u"去雾", u"去霧"},
        [Z63_FEATURE_NRAW_OPENGATE]   = {u"N-RAW Open Gate", u"N-RAW Open Gate"},
    };
    if (id_code >= 1u && id_code < FEATURE_HELP_TEXT_COUNT && labels[id_code][li][0])
        return labels[id_code][li];
    return u"扩展功能";
}

static const uint16_t *ext_feature_help(uint32_t id_code, uint32_t li) {
    static const uint16_t help[FEATURE_HELP_TEXT_COUNT][2][32u] = {
        [Z63_FEATURE_BATTERY_GUARD]   = {u"低电量保护，防止异常关机丢数据",
                                         u"低電量保護，防止異常關機"},
        [Z63_FEATURE_CFGMENU]         = {u"查看与管理卡内扩展配置参数",
                                         u"查看與管理卡內擴展設定"},
        [Z63_FEATURE_COMPOSE]         = {u"取景屏幕叠加构图参考线",
                                         u"取景螢幕疊加構圖參考線"},
        [Z63_FEATURE_FALSE_COLOR]     = {u"用伪色直观检查画面曝光分布",
                                         u"以偽色直觀檢查曝光分布"},
        [Z63_FEATURE_GYRO_GCSV]       = {u"录像时导出陀螺仪数据供防抖后期",
                                         u"錄影時匯出陀螺儀數據供後製"},
        [Z63_FEATURE_H265_QUALITY]    = {u"码率越低文件越小，按需选档",
                                         u"碼率越低檔案越小，按需選檔"},
        [Z63_FEATURE_AI_MODEL_SWITCH] = {u"对焦时可切原厂或鸟类AI模型",
                                         u"對焦可切原廠或鳥類模型"},
        [Z63_FEATURE_NRAW_TIER]       = {u"N-RAW录制档位越高码流越大",
                                         u"N-RAW錄製檔位越高碼流越大"},
        [Z63_FEATURE_PRO_RES_CTRL]    = {u"ProRes 422录制可选HQ/422/LT/Proxy",
                                         u"ProRes 422錄製可選HQ/422/LT/Proxy"},
        [Z63_FEATURE_ZH_FONT]         = {u"菜单用MiSans显示，关闭恢复原厂",
                                         u"選單用MiSans顯示，關閉恢復原廠"},
[Z63_FEATURE_RAW_PRECAPTURE]  = {u"C15-C120高速连拍可选RAW/JPEG",
u"C15-C120預拍可選RAW/JPEG"},
        [Z63_FEATURE_WAV_SHUTTER]     = {u"卡内WAV1-4做快门声，音量可选",
                                         u"卡上WAV1-4做快門聲，音量可選"},
        [Z63_FEATURE_NLOG_NR]         = {u"高感光度拍摄时选择降噪档位",
                                         u"高感光度可選降噪檔位"},
        [Z63_FEATURE_LOG_TYPE]        = {u"录制视频可选N-Log/S-Log3/Log3G10",
                                         u"錄製短片可選N-Log/S-Log3/Log3G10"},
        [Z63_FEATURE_VIEW_ASSIST]     = {u"Log拍摄时屏幕按正常色彩监看",
                                         u"用Log可在屏幕正常顯示"},
        [Z63_FEATURE_PHOTO_TOOLS]     = {u"当前仍用原厂画幅和格式，不新增",
                                         u"仍用原廠畫幅和格式，不新增"},
        [Z63_FEATURE_AF_SUBJECT_OVERLAY] = {u"单点AF时在屏幕叠加主体识别框",
                                            u"單點AF時疊加主體識別框"},
        [Z63_FEATURE_DESQUEEZE]       = {u"变形镜头时按倍率还原屏幕监看",
                                         u"變形按倍率改變屏幕顯示"},
        [Z63_FEATURE_DEBUG_BRIDGE]    = {u"USB/PTP调试桥；卡写入单独开关",
                                         u"USB/PTP偵錯橋；卡寫入單獨開關"},
        [Z63_FEATURE_CARD_WRITE]      = {u"仅允许写入卡上FENESTRA目录",
                                         u"僅允許寫入卡上FENESTRA目錄"},
        [Z63_FEATURE_NRAW_OPENGATE]   = {u"启用N-RAW 3:2片门全开录制选项",
                                         u"啟用N-RAW 3:2片門全開選項"},
        [Z63_FEATURE_3D_LUT]          = {u"用卡上LUT给视频监看或录制套色",
                                         u"卡上LUT供短片顯示或錄製套色"},
        [Z63_FEATURE_SAFE_FORMAT]     = {u"格式化A卡时保留FENESTRA目录",
                                         u"格式化A卡時保留FENESTRA目錄"},
        [Z63_FEATURE_DEHAZE]          = {u"去雾：减少远景雾气，保留层次。",
                                         u"去霧：減少遠景霧氣，保留層次。"},
    };
    if (id_code < FEATURE_HELP_TEXT_COUNT && help[id_code][li][0])
        return help[id_code][li];
    return u"";
}

void fx_z63_menu_text(int32_t language, int32_t id, const uint16_t **text, uint32_t *bytes) {
    static const uint16_t title[] = u"Fenestra Z63-Ultra";
    static const uint16_t switch_txt[2][2][22] = {
        {u"Fenestra 总开关: 关闭", u"Fenestra 总开关: 开启"},
        {u"Fenestra 總開關: 關閉", u"Fenestra 總開關: 開啟"},
    };
    static const uint16_t status_on_prefix[2][12] = {u"状态: 已启用 ", u"狀態: 已啟用 "};
    static const uint16_t status_warn_prefix[2][14] = {u"状态: 部分失败 ", u"狀態: 部分異常 "};
    static const uint16_t status_store_error[2][12] = {u"状态: 保存失败", u"狀態: 儲存失敗"};
    static const uint16_t status_slash[] = u"/";
    static const uint16_t status_misans[] = u"";
    static const uint16_t status_stock_font[2][10] = {u" / 默认字体", u" / 預設字體"};
    static const uint16_t status_off[2][2][24] = {
        {u"状态: 已关闭 (默认模式)", u"状态: 已关闭 (回滚失败)"},
        {u"狀態: 已關閉 (預設模式)", u"狀態: 已關閉 (回滾異常)"},
    };
    static const uint16_t restore_txt[2][12] = {u"恢复默认设置", u"恢復預設設定"};
    static const uint16_t thermal_switch_txt[2][3][24] = {
        {u"高码率温控: 原厂默认", u"高码率温控: 仅预警", u"高码率温控: 安全停录"},
        {u"高码率温控: 原厂默认", u"高码率温控: 只预警", u"高码率温控: 安全停录"},
    };
    static const uint16_t back[2][8] = {u"", u""};
    static const uint16_t category_entry[4][2][16] = {
        {u"照片功能 >", u"相片功能 >"},
        {u"视频功能 >", u"短片功能 >"},
        {u"对焦与模型 >", u"對焦與模型 >"},
        {u"系统与调试 >", u"系統與偵錯 >"},
    };
    static const uint16_t category_title[4][2][12] = {
        {u"照片功能", u"相片功能"},
        {u"视频功能", u"短片功能"},
        {u"对焦与模型", u"對焦與模型"},
        {u"系统与调试", u"系統與偵錯"},
    };
    static const uint16_t feature_onoff[2][2][8] = {
        {u": 关闭", u": 开启"},
        {u": 關閉", u": 開啟"},
    };
    static const uint16_t h265_title[] = u"H.265 码率";
    static const uint16_t nraw_title[] = u"N-RAW 画质";
    static const uint16_t desq_title[] = u"变形反挤压";
    static const uint16_t log_title[] = u"Log 格式";
    static const uint16_t nlonr_title[] = u"高 ISO 降噪";
    static const uint16_t va_title[] = u"Log 监看辅助";
    static const uint16_t prores_title[] = u"ProRes 422 视频质量";
    static const uint16_t h265_row[5][24] = {
        u"H.265 码率: 100%", u"H.265 码率: 60%", u"H.265 码率: 45%",
        u"H.265 码率: 30%", u"H.265 码率: 20%",
    };
    static const uint16_t nraw_row[4][24] = {
        [FX_Z63_NRAW_BASIC] = u"N-RAW 画质: 基础",
        [FX_Z63_NRAW_FINE] = u"N-RAW 画质: 精细",
        [FX_Z63_NRAW_NORMAL] = u"N-RAW 画质: 标准",
        [FX_Z63_NRAW_HIGH] = u"N-RAW 画质: 高画质",
    };
    static const uint16_t desq_row[8][24] = {
        u"变形反挤压: 关闭", u"变形反挤压: 1.25倍", u"变形反挤压: 1.30倍", u"变形反挤压: 1.33倍",
        u"变形反挤压: 1.50倍", u"变形反挤压: 1.60倍", u"变形反挤压: 1.80倍", u"变形反挤压: 2.00倍",
    };
    static const uint16_t log_row[3][24] = {
        u"Log 格式: N-Log", u"Log 格式: S-Log3", u"Log 格式: Log3G10",
    };
    static const uint16_t prores_row[4][28] = {
        u"ProRes 质量: HQ", u"ProRes 质量: Standard",
        u"ProRes 质量: LT", u"ProRes 质量: Proxy",
    };
    static const uint16_t opengate_row[FX_Z63_ITEM51_OG_TEXT_COUNT][32] = {
        u"[FX 3:2] 6048x4032 30p", u"[FX 3:2] 6048x4032 25p",
        u"[FX 3:2] 6048x4032 24p", u"[FX 3:2] 4032x2688 30p",
        u"[FX 3:2] 4032x2688 25p", u"[FX 3:2] 4032x2688 24p",
        u"[FX 3:2] 6048x4032 50p", u"[FX 3:2] 4032x2688 50p",
    };
    static const uint16_t h265_opengate_row[6][32] = {
        u"[FX 3:2] 3840x2560 30p", u"[FX 3:2] 3840x2560 25p",
        u"[FX 3:2] 3840x2560 24p",
        u"[FX 3:2] 3840x2560 30p 10b", u"[FX 3:2] 3840x2560 25p 10b",
        u"[FX 3:2] 3840x2560 24p 10b",
    };
    static const uint16_t h265_choice[5][2][16] = {
        {u"✓ 100%", u"100%"}, {u"✓ 60%", u"60%"}, {u"✓ 45%", u"45%"},
        {u"✓ 30%", u"30%"}, {u"✓ 20%", u"20%"},
    };
    static const uint16_t nraw_choice[4][2][16] = {
        {u"✓ 高画质", u"高画质"}, {u"✓ 精细", u"精细"},
        {u"✓ 标准", u"标准"}, {u"✓ 基础", u"基础"},
    };
    static const uint16_t desq_choice[8][2][16] = {
        {u"✓ 关闭", u"关闭"}, {u"✓ 1.25倍", u"1.25倍"}, {u"✓ 1.30倍", u"1.30倍"},
        {u"✓ 1.33倍", u"1.33倍"}, {u"✓ 1.50倍", u"1.50倍"}, {u"✓ 1.60倍", u"1.60倍"},
        {u"✓ 1.80倍", u"1.80倍"}, {u"✓ 2.00倍", u"2.00倍"},
    };
    static const uint16_t wav_title[] = u"卡内 WAV 快门声";
    static const uint16_t wav_row[5][24] = {
        u"卡内 WAV: 关闭", u"卡内 WAV: 1", u"卡内 WAV: 2",
        u"卡内 WAV: 3", u"卡内 WAV: 4",
    };
    static const uint16_t wav_choice[5][2][16] = {
        {u"✓ 关闭", u"关闭"}, {u"✓ WAV 1", u"WAV 1"},
        {u"✓ WAV 2", u"WAV 2"}, {u"✓ WAV 3", u"WAV 3"},
        {u"✓ WAV 4", u"WAV 4"},
    };
    static const uint16_t log_choice[3][2][16] = {
        {u"✓ N-Log", u"N-Log"}, {u"✓ S-Log3", u"S-Log3"},
        {u"✓ Log3G10", u"Log3G10"},
    };
    static const uint16_t nlonr_choice[4][2][16] = {
        {u"✓ 高", u"高"}, {u"✓ 标准", u"标准"},
        {u"✓ 低", u"低"}, {u"✓ 关闭", u"关闭"},
    };
    static const uint16_t va_choice[2][2][16] = {
        {u"✓ 关闭", u"关闭"}, {u"✓ 开启", u"开启"},
    };
    static const uint16_t bl_title[2][16] = {u"静态照片黑电平", u"靜態相片黑電平"};
    static const uint16_t bl_row[2][2][24] = {
        {u"静态照片黑电平: 关闭", u"静态照片黑电平: 开启"},
        {u"靜態相片黑電平: 關閉", u"靜態相片黑電平: 開啟"},
    };
    static const uint16_t bl_choice[2][2][2][12] = {
        {
            {u"✓ 关闭", u"关闭"},
            {u"✓ 开启", u"开启"},
        },
        {
            {u"✓ 關閉", u"關閉"},
            {u"✓ 開啟", u"開啟"},
        },
    };
    static const uint16_t prores_choice[4][32] = {
        u"ProRes 422 HQ 10位 (MOV)", u"ProRes 422 10位 (MOV)",
        u"ProRes 422 LT 10位 (MOV)", u"ProRes 422 Proxy 10位 (MOV)",
    };
    static const uint32_t nraw_option_tier[4] = {
        FX_Z63_NRAW_HIGH, FX_Z63_NRAW_FINE, FX_Z63_NRAW_NORMAL, FX_Z63_NRAW_BASIC,
    };
    static const uint32_t nlonr_option_level[4] = {
        FX_Z63_NLOG_NR_HIGH, FX_Z63_NLOG_NR_NORMAL,
        FX_Z63_NLOG_NR_LOW, FX_Z63_NLOG_NR_OFF,
    };
    static const uint16_t ai_row[2][16] = {
        u"AI 模型版本", u"AI 模型版本",
    };
    static const uint16_t ai_title[2][16] = {u"AF 主体模型", u"AF 主體模型"};
    static const uint16_t ai_stock[2][2][16] = {
        {u"✓ 原厂模型", u"原厂模型"}, {u"✓ 原廠模型", u"原廠模型"},
    };
    static const uint16_t ai_opt[2][2][16] = {
        {u"✓ 优化模型", u"优化模型"}, {u"✓ 最佳化模型", u"最佳化模型"},
    };
    static const uint16_t ai_v2[2][2][16] = {
        {u"✓ 鸟类 V2", u"鸟类 V2"}, {u"✓ 鳥類 V2", u"鳥類 V2"},
    };
    static const uint16_t ai_v3[2][2][16] = {
        {u"✓ 鸟类 V3", u"鸟类 V3"}, {u"✓ 鳥類 V3", u"鳥類 V3"},
    };
    static const uint16_t ai_v3_cal[2][2][16] = {
        {u"✓ 鸟类 V3_CAL", u"鸟类 V3_CAL"},
        {u"✓ 鳥類 V3_CAL", u"鳥類 V3_CAL"},
    };
    static const uint16_t ai_v4[2][2][16] = {
        {u"✓ 鸟类 V4", u"鸟类 V4"}, {u"✓ 鳥類 V4", u"鳥類 V4"},
    };
    static const uint16_t sdr_mode[2][8] = {u"SDR-H", u"SDR-J"};
    static const uint16_t sdr_title[2][16] = {u"SDR文件格式", u"SDR檔案格式"};
    static const uint16_t sdr_choice[2][2][16] = {
        {u"✓ JPEG", u"JPEG"}, {u"✓ HEIF", u"HEIF"},
    };
    static const uint16_t area_43_choice[2][16] = {u"✓ 4:3", u"4:3"};
    static const uint16_t area_239_choice[2][16] = {u"✓ 2.39:1", u"2.39:1"};
    static const uint16_t area_xpan_choice[2][20] = {u"✓ 65:24 (XPan)", u"65:24 (XPan)"};
    static const uint16_t raw_uncropped_row[2][2][24] = {
        {u"RAW 不裁切: 关闭", u"RAW 不裁切: 开启"},
        {u"RAW 不裁切: 關閉", u"RAW 不裁切: 開啟"},
    };

    FxZ63Menu *state = menu_state();
    if (state && id >= (int32_t)WF_ENTRY_TEXT && id < (int32_t)WF_TEXT_END) {
        uint32_t li = language == 9 ? 1u : 0u;
        static const uint16_t wf_entry_txt[2][12] = {u"波形图设置", u"波形圖設定"};
        static const uint16_t wf_title_txt[2][12] = {u"拍照波形图", u"拍照波形圖"};
        static const uint16_t wf_mode_txt[2][4][20] = {
            {u"模式: 关闭", u"模式: 亮度", u"模式: RGB 分量", u"模式: RGB 叠加"},
            {u"模式: 關閉", u"模式: 亮度", u"模式: RGB 分量", u"模式: RGB 疊加"},
        };
        static const uint16_t wf_size_txt[2][2][16] = {
            {u"尺寸: 标准", u"尺寸: 大"},
            {u"尺寸: 標準", u"尺寸: 大"},
        };
        static const uint16_t wf_pos_txt[2][4][16] = {
            {u"位置: 右下", u"位置: 左下", u"位置: 右上", u"位置: 左上"},
            {u"位置: 右下", u"位置: 左下", u"位置: 右上", u"位置: 左上"},
        };
        static const uint16_t wf_tr_txt[2][3][16] = {
            {u"透明: 1", u"透明: 2", u"透明: 3"},
            {u"透明: 1", u"透明: 2", u"透明: 3"},
        };
        switch ((uint32_t)id) {
        case WF_ENTRY_TEXT:  *text = wf_entry_txt[li]; break;
        case WF_TITLE_TEXT:  *text = wf_title_txt[li]; break;
        case WF_MODE_TEXT:   *text = wf_mode_txt[li][fx_z63_photo_waveform_get_mode(state->owner) & 3u]; break;
        case WF_SIZE_TEXT:   *text = wf_size_txt[li][fx_z63_photo_waveform_get_size(state->owner) & 1u]; break;
        case WF_POS_TEXT:    *text = wf_pos_txt[li][fx_z63_photo_waveform_get_position(state->owner) & 3u]; break;
        case WF_TRANSP_TEXT:
        default: {
            uint32_t tr = fx_z63_photo_waveform_get_transparency(state->owner);
            *text = wf_tr_txt[li][(tr >= 1u && tr <= 3u) ? (tr - 1u) : 1u];
            break;
        }
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    if (state && ((id >= (int32_t)LUT_ROW_TEXT && id < (int32_t)LUT_TEXT_END) ||
                  id == (int32_t)LUT_PREV_TEXT || id == (int32_t)LUT_NEXT_TEXT)) {
        static uint16_t lut_dyn[3u + FX_Z63_LUT3D_SLOTS][72];
        static const uint16_t lut_title[] = u"Log 还原 LUT";
        static const uint16_t lut_off_txt[2][8] = {
            {u"关闭"}, {u"關閉"},
        };
        static const uint16_t lut_off_sel[2][8] = {
            {u"✓ 关闭"}, {u"✓ 關閉"},
        };
        static const uint16_t lut_row_prefix[] = u"3D LUT: ";
        static const uint16_t lut_settings_txt[2][16] = {
            {u"3D LUT 设置"}, {u"3D LUT 設定"},
        };
        static const uint16_t lut_settings_title[2][24] = {
            {u"LUT 强度 / 类型"}, {u"LUT 強度 / 類型"},
        };
        static const uint16_t lut_back[2][8] = {
            {u""}, {u""},
        };
        static const uint16_t lut_strength_choice[4][2][12] = {
            {u"✓ 100%", u"100%"}, {u"✓ 75%", u"75%"},
            {u"✓ 50%", u"50%"}, {u"✓ 25%", u"25%"},
        };
        static const uint16_t lut_kind_choice[2][2][24] = {
            {u"✓ 创意 LUT (解码后)", u"创意 LUT (解码后)"},
            {u"✓ Log 直通 LUT", u"Log 直通 LUT"},
        };
        static const uint16_t lut_mode_choice[4][2][16] = {
            {u"✓ 关闭", u"关闭"},
            {u"✓ 仅监看", u"仅监看"},
            {u"✓ 仅烧录", u"仅烧录"},
            {u"✓ 监看+烧录", u"监看+烧录"},
        };
        /* A failed load keeps its row selected and names the cause here so a
         * real-camera test shows where the chain broke instead of "Off". */
        static const uint16_t lut_err_io[2][16] = {
            {u"! 读不到文件: "}, {u"! 讀不到檔案: "},
        };
        static const uint16_t lut_err_format[2][16] = {
            {u"! 格式错: "}, {u"! 格式錯: "},
        };
        static const uint16_t lut_err_install[2][16] = {
            {u"! 安装失败: "}, {u"! 安裝失敗: "},
        };
        static const uint16_t lut_err_save[2][16] = {
            {u"! 保存失败: "}, {u"! 儲存失敗: "},
        };
        static const uint16_t lut_err_range[2][16] = {
            {u"! 数值越界: "}, {u"! 數值越界: "},
        };
        static const uint16_t lut_err_limit[2][24] = {
            {u"! 文件过大: "}, {u"! 檔案過大: "},
        };
        static const uint16_t lut_err_input[2][48] = {
            {u"! 本模式 LUT 文件夹为空 (NLOG/SLOG3/LOG3G10): "},
            {u"! 本模式 LUT 資料夾為空 (NLOG/SLOG3/LOG3G10): "},
        };
        static const uint16_t lut_photo_log_off[2][2][24] = {
            {u"✓ 照片 N-Log 关", u"照片 N-Log 关"},
            {u"✓ 照片 N-Log 關", u"照片 N-Log 關"},
        };
        static const uint16_t lut_photo_log_on[2][2][24] = {
            {u"✓ 照片 N-Log 开", u"照片 N-Log 开"},
            {u"✓ 照片 N-Log 開", u"照片 N-Log 開"},
        };
        static const uint32_t lut_strength_values[4] = {
            FX_Z63_LUT3D_STRENGTH_100, FX_Z63_LUT3D_STRENGTH_75,
            FX_Z63_LUT3D_STRENGTH_50, FX_Z63_LUT3D_STRENGTH_25,
        };
        uint32_t li = language == 9 ? 1u : 0u;
        if (id == LUT_ROW_TEXT) {
            uint16_t *row = lut_dyn[0];
            uint32_t pos = 0u;
            int lerr = fx_z63_lut3d_error();
            const uint16_t *err_prefix = NULL;
            if (lerr == FX_Z63_LUT3D_ERR_IO)
                err_prefix = lut_err_io[li];
            else if (lerr == FX_Z63_LUT3D_ERR_FORMAT)
                err_prefix = lut_err_format[li];
            else if (lerr == FX_Z63_LUT3D_ERR_INSTALL)
                err_prefix = lut_err_install[li];
            else if (lerr == FX_Z63_LUT3D_ERR_SAVE)
                err_prefix = lut_err_save[li];
            else if (lerr == FX_Z63_LUT3D_ERR_RANGE)
                err_prefix = lut_err_range[li];
            else if (lerr == FX_Z63_LUT3D_ERR_LIMIT)
                err_prefix = lut_err_limit[li];
            else if (lerr == FX_Z63_LUT3D_ERR_INPUT)
                err_prefix = lut_err_input[li];
            if (err_prefix) {
                for (uint32_t i = 0u; err_prefix[i] && pos < 70u; i++)
                    row[pos++] = err_prefix[i];
            } else {
                for (uint32_t i = 0u; i < 8u && pos < 70u; i++)
                    row[pos++] = lut_row_prefix[i];
            }
            uint32_t fcount = fx_z63_lut3d_file_count(state->owner);
            uint32_t fidx = fx_z63_lut3d_file_selected(state->owner);
            uint32_t slot = lut_current(state);
            const char *active_name = "";
            if (fcount > 0u && fidx < fcount) {
                active_name = fx_z63_lut3d_file_name(state->owner, fidx);
            } else if (slot < FX_Z63_LUT3D_SLOTS) {
                active_name = fx_z63_lut3d_slot_name(state->owner, slot);
            }
            if (active_name[0]) {
                for (uint32_t i = 0u; active_name[i] && pos < 71u; i++)
                    row[pos++] = (uint16_t)(uint8_t)active_name[i];
            } else {
                for (uint32_t i = 0u; lut_off_txt[li][i] && pos < 71u; i++)
                    row[pos++] = lut_off_txt[li][i];
            }
            row[pos] = 0u;
            *text = row;
        } else if (id == LUT_TITLE_TEXT) {
            *text = lut_title;
        } else if (id == LUT_OFF_TEXT) {
            uint32_t fcount = fx_z63_lut3d_file_count(state->owner);
            int file_active = fcount > 0u &&
                              fx_z63_lut3d_file_selected(state->owner) < fcount;
            int slot_active = lut_current(state) != FX_Z63_LUT3D_OFF;
            *text = (!file_active && !slot_active)
                        ? lut_off_sel[li] : lut_off_txt[li];
        } else if (id == LUT_SETTINGS_TEXT) {
            *text = lut_settings_txt[li];
        } else if (id == LUT_SETTINGS_TITLE_TEXT) {
            *text = lut_settings_title[li];
        } else if (id >= (int32_t)LUT_OPT_TEXT &&
                   id < (int32_t)LUT_OPT_TEXT + (int32_t)FX_Z63_LUT3D_SLOTS) {
            uint32_t index = (uint32_t)id - LUT_OPT_TEXT;
            uint16_t *row = lut_dyn[1u + index];
            uint32_t pos = 0u;
            uint32_t fcount = fx_z63_lut3d_file_count(state->owner);
            const char *name = "";
            int selected = 0;
            if (fcount > 0u) {
                uint32_t fidx = fx_z63_lut3d_page(state->owner) * FX_Z63_LUT3D_PAGE_SLOTS + index;
                if (fidx < fcount) {
                    name = fx_z63_lut3d_file_name(state->owner, fidx);
                    selected = fx_z63_lut3d_file_selected(state->owner) == fidx;
                }
            } else {
                name = fx_z63_lut3d_slot_name(state->owner, index);
                selected = lut_current(state) == index;
            }
            if (selected) {
                row[pos++] = 0x2713u;
                row[pos++] = 0x20u;
            }
            if (name[0]) {
                for (uint32_t i = 0u; name[i] && pos < 71u; i++)
                    row[pos++] = (uint16_t)(uint8_t)name[i];
            } else if (fcount == 0u) {
                row[pos++] = (uint16_t)('L');
                row[pos++] = (uint16_t)('U');
                row[pos++] = (uint16_t)('T');
                row[pos++] = (uint16_t)(' ');
                row[pos++] = (uint16_t)('1' + index);
            } else {
                row[pos++] = (uint16_t)'-';
            }
            row[pos] = 0u;
            *text = row;
        } else if (id == (int32_t)LUT_PREV_TEXT || id == (int32_t)LUT_NEXT_TEXT) {
            static const uint16_t prev_prefix[2][8] = {{u"上一页 ("}, {u"上一頁 ("}};
            static const uint16_t next_prefix[2][8] = {{u"下一页 ("}, {u"下一頁 ("}};
            uint32_t buf_idx = id == (int32_t)LUT_PREV_TEXT
                ? (1u + FX_Z63_LUT3D_SLOTS) : (2u + FX_Z63_LUT3D_SLOTS);
            uint16_t *row = lut_dyn[buf_idx];
            uint32_t pos = append_u16(row, 72u, 0u,
                                      id == (int32_t)LUT_PREV_TEXT
                                          ? prev_prefix[li] : next_prefix[li]);
            uint32_t p = fx_z63_lut3d_page(state->owner) + 1u;
            uint32_t total = fx_z63_lut3d_page_count(state->owner);
            pos = append_u32(row, 72u, pos, p);
            if (pos + 1u < 72u) row[pos++] = (uint16_t)'/';
            pos = append_u32(row, 72u, pos, total);
            if (pos + 1u < 72u) row[pos++] = (uint16_t)')';
            row[pos] = 0u;
            *text = row;
        } else if (id >= (int32_t)LUT_STRENGTH_OPT_TEXT &&
                   id < (int32_t)LUT_STRENGTH_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - LUT_STRENGTH_OPT_TEXT;
            *text = lut_strength_choice[index][
                lut_strength_current(state) == lut_strength_values[index] ? 0u : 1u];
        } else if (id >= (int32_t)LUT_KIND_OPT_TEXT &&
                   id < (int32_t)LUT_KIND_OPT_TEXT + (int32_t)FX_Z63_LUT3D_KIND_COUNT) {
            uint32_t index = (uint32_t)id - LUT_KIND_OPT_TEXT;
            *text = lut_kind_choice[index][
                lut_kind_current(state) == index ? 0u : 1u];
        } else if (id >= (int32_t)LUT_MODE_OPT_TEXT &&
                   id < (int32_t)LUT_MODE_OPT_TEXT + (int32_t)FX_Z63_VA_MODE_COUNT) {
            uint32_t index = (uint32_t)id - LUT_MODE_OPT_TEXT;
            *text = lut_mode_choice[index][
                lut_route_current(state) == index ? 0u : 1u];
        } else if (id == (int32_t)LUT_PHOTO_LOG_TEXT ||
                   id == (int32_t)LUT_PHOTO_LOG_TEXT + 1) {
            uint32_t index = (uint32_t)id - LUT_PHOTO_LOG_TEXT;
            uint32_t enabled = lut_photo_log_current(state);
            *text = (index == 0u ? lut_photo_log_off[li]
                                 : lut_photo_log_on[li])[enabled == index ? 0u : 1u];
        } else {
            *text = lut_back[li];
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    if (state && fx_z63_pixel_shift_text(state->owner, language, id, text, bytes))
        return;
    if (state && id >= (int32_t)FX_Z63_AI_TEXT_ROW &&
        id < (int32_t)FX_Z63_AI_TEXT_END) {
        uint32_t li = language == 9 ? 1u : 0u;
        int slot = fx_z63_ai_subject_slot(fx_z63_ai_subject(state->owner));
        uint32_t active = slot >= 0
            ? fx_z63_ai_variant(state->owner, (uint32_t)slot)
            : (uint32_t)Z63_IPU_VARIANT_STOCK;
        uint32_t index = 0u;
        if (id == FX_Z63_AI_TEXT_ROW) {
            *text = ai_row[li];
        } else if (id == FX_Z63_AI_TEXT_TITLE) {
            *text = ai_title[li];
        } else if (id == FX_Z63_AI_TEXT_BACK) {
            *text = back[li];
        } else {
            const uint16_t (*choice)[2][16] = 0;
            uint32_t variant = 0u;
            uint32_t want_slot = (uint32_t)Z63_IPU_SLOT_BIRD;
            if (id == FX_Z63_AI_TEXT_STOCK) {
                choice = ai_stock;
            } else if (id == FX_Z63_AI_TEXT_OPT) {
                choice = ai_opt;
                variant = (uint32_t)Z63_IPU_VARIANT_OPT;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V2) {
                choice = ai_v2;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V2;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V3) {
                choice = ai_v3;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V3;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V3_CAL) {
                choice = ai_v3_cal;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V3_CAL;
            } else if (id == FX_Z63_AI_TEXT_BIRD_V4) {
                choice = ai_v4;
                variant = (uint32_t)Z63_IPU_VARIANT_BIRD_V4;
            }
            if (choice) {
                if (id == FX_Z63_AI_TEXT_STOCK) {
                    index = (slot < 0 || active == (uint32_t)Z63_IPU_VARIANT_STOCK)
                                ? 0u : 1u;
                } else if (id == FX_Z63_AI_TEXT_OPT) {
                    index = (slot >= 0 && (uint32_t)slot != want_slot &&
                             active == variant) ? 0u : 1u;
                } else {
                    index = ((uint32_t)slot == want_slot && active == variant)
                                ? 0u : 1u;
                }
                *text = choice[li][index];
            } else {
                *text = back[li];
            }
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    if (state && ((id >= (int32_t)FENESTRA_TEXT && id < (int32_t)VIDEO_HELP_END) ||
                  id == (int32_t)CAT_ROW_TEXT_EXTRA ||
                  id == (int32_t)THERMAL_SWITCH_TEXT ||
                  id == (int32_t)R3D_FILE_TEXT ||
                  (id >= (int32_t)FEATURE_HELP_TEXT_BASE && id < (int32_t)MAIN_HELP_TEXT_END))) {
        uint32_t li = language == 9 ? 1u : 0u;
        if (id == (int32_t)R3D_FILE_TEXT) {
            *text = u"R3D NE";
        } else if (id == (int32_t)THERMAL_SWITCH_TEXT) {
            uint32_t policy = FX_Z63_THERMAL_POLICY_STOCK;
            if (fx_z63_fenestra_gate_feature_enabled(state->owner, Z63_FEATURE_THERMAL_STOP))
                policy = fx_z63_item51_thermal_policy(state->owner);
            if (policy >= FX_Z63_THERMAL_POLICY_COUNT) policy = FX_Z63_THERMAL_POLICY_STOCK;
            *text = thermal_switch_txt[li][policy];
        } else if (id >= (int32_t)FX_Z63_AF_OVERLAY_TEXT_BASE &&
            id < (int32_t)(FX_Z63_AF_OVERLAY_TEXT_BASE + FX_Z63_AF_OVERLAY_TEXT_COUNT)) {
            (void)fx_z63_af_overlay_menu_text(language, id, text, bytes);
            return;
        } else if (id >= (int32_t)EXT_TEXT_BASE && id < (int32_t)EXT_TEXT_END) {
            uint32_t slot_idx = (uint32_t)id - EXT_TEXT_BASE;
            if (slot_idx < Z63_GATE_MAX_FEATURES &&
                state->owner->ext_rows[slot_idx].in_use &&
                state->owner->ext_rows[slot_idx].visible) {
                *text = ext_feature_label(state->owner->ext_rows[slot_idx].desc.id_code, li);
            } else {
                *text = u"";
            }
        } else if (id >= (int32_t)VIDEO_HELP && id < (int32_t)(VIDEO_HELP + 5u)) {
            static const uint16_t *const help[] = {
                u"画质与文件大小均衡。", u"码率较低，文件较小。", u"低码率，适合代理剪辑。",
                u"后期调色时选用 S-Log3。", u"后期调色时选用 Log3G10。",
            };
            *text = help[(uint32_t)id - VIDEO_HELP];
        } else if (id >= (int32_t)FEATURE_HELP_TEXT_BASE &&
                   id < (int32_t)MAIN_HELP_TEXT_END) {
            /* Row order of the Fenestra page, index 0 = master switch. */
            static const uint16_t main_help[10u][2u][32u] = {
                {u"关闭会隐藏扩展并恢复原厂行为", u"關閉即停用擴展，回到原廠"},
                {u"高码率温控：原厂、预警或停录", u"高碼率溫控：原廠、預警或停錄"},
                {u"一键开启全部可用的扩展功能", u"一鍵開啟全部可用的擴展功能"},
                {u"管理RAW预存、照片画幅和曝光增强", u"管理RAW預存、相片畫幅和曝光增強"},
                {u"管理视频编码、Log、LUT与反挤压", u"管理短片畫質、Log、LUT與反擠壓"},
                {u"管理AF主体识别与AI模型切换", u"管理AF主體及AI模型"},
                {u"管理快门声、调试桥与中文字体", u"管理快門聲、偵錯橋及字體"},
                {u"显示启用数量、失败项和字体状态", u"顯示啟用數、失敗及字體"},
                {u"查看项目鸣谢", u"查看項目鳴謝"},
                {u"关闭全部扩展并恢复默认设置", u"關閉全部擴展，恢復預設設定"},
            };
            uint32_t hid = (uint32_t)id - (uint32_t)FEATURE_HELP_TEXT_BASE;
            *text = hid < FEATURE_HELP_TEXT_COUNT ? ext_feature_help(hid, li)
                : hid - FEATURE_HELP_TEXT_COUNT < 10u ? main_help[hid - FEATURE_HELP_TEXT_COUNT][li] : u"";
        } else if ((id >= (int32_t)CAT_ROW_TEXT_BASE &&
                    id < (int32_t)CAT_ROW_TEXT_END) ||
                   id == (int32_t)CAT_ROW_TEXT_EXTRA) {
            uint32_t slot_idx = id == (int32_t)CAT_ROW_TEXT_EXTRA
                                    ? CAT_ROW_TEXT_SLOTS
                                    : (uint32_t)id - CAT_ROW_TEXT_BASE;
            const z63_fenestra_adapter_t *ad = &state->owner->fenestra_adapter;
            if (slot_idx < ad->gate.count && ad->gate.entries[slot_idx].registered) {
                uint16_t *buf = state->category_buf[slot_idx];
                uint32_t pos = append_u16(buf, CATEGORY_BUF_CHARS, 0u,
                                          ext_feature_label(
                                              ad->gate.entries[slot_idx].desc.id_code, li));
                int on = z63_fenestra_adapter_feature_enabled(
                    ad, ad->gate.entries[slot_idx].desc.id_code);
                if (ad->gate.entries[slot_idx].desc.id_code == Z63_FEATURE_DEHAZE) {
                    static const uint16_t level[2][4][8] = {
                        {{u": 关闭"}, {u": 低"}, {u": 中"}, {u": 高"}},
                        {{u": 關閉"}, {u": 低"}, {u": 中"}, {u": 高"}},
                    };
                    uint32_t strength = on ? fx_z63_dehaze_strength()
                                           : FX_Z63_DEHAZE_STRENGTH_OFF;
                    if (strength >= FX_Z63_DEHAZE_STRENGTH_COUNT)
                        strength = FX_Z63_DEHAZE_STRENGTH_OFF;
                    (void)append_u16(buf, CATEGORY_BUF_CHARS, pos, level[li][strength]);
                } else {
                    (void)append_u16(buf, CATEGORY_BUF_CHARS, pos,
                                     feature_onoff[li][on ? 1u : 0u]);
                }
                *text = buf;
            } else {
                *text = u"";
            }
        } else if (id == H265_TITLE_TEXT) {
            *text = h265_title;
        } else if (id == NRAW_TITLE_TEXT) {
            *text = nraw_title;
        } else if (id == DESQ_TITLE_TEXT) {
            *text = desq_title;
        } else if (id == WAV_TITLE_TEXT) {
            *text = wav_title;
        } else if (id == LOG_TITLE_TEXT) {
            *text = log_title;
        } else if (id == NLONR_TITLE_TEXT) {
            *text = nlonr_title;
        } else if (id == VA_TITLE_TEXT) {
            *text = va_title;
        } else if (id == PRORES_TITLE_TEXT) {
            *text = prores_title;
        } else if (id == H265_ROW_TEXT) {
            uint32_t tier = h265_current(state);
            *text = h265_row[tier < 5u ? tier : 0u];
        } else if (id == NRAW_ROW_TEXT) {
            uint32_t tier = nraw_current(state);
            *text = nraw_row[tier <= FX_Z63_NRAW_HIGH ? tier : FX_Z63_NRAW_HIGH];
        } else if (id == DESQ_ROW_TEXT) {
            uint32_t ratio = fx_z63_item51_desq_ratio(state->owner);
            *text = desq_row[ratio < FX_Z63_DESQ_COUNT ? ratio : 0u];
        } else if (id == WAV_ROW_TEXT) {
            uint32_t selected = fx_z63_wav_shutter_selected(state->owner);
            *text = wav_row[selected <= FX_Z63_WAV_SHUTTER_PRESETS ? selected : 0u];
        } else if (id == LOG_ROW_TEXT) {
            uint32_t type = log_current(state);
            *text = log_row[type < FX_Z63_LOG_COUNT ? type : FX_Z63_LOG_NLOG];
        } else if (id == BL_TITLE_TEXT) {
            *text = bl_title[li];
        } else if (id == BL_ROW_TEXT) {
            uint32_t on = fx_z63_item51_blacklevel_stills(state->owner);
            *text = bl_row[li][on ? 1u : 0u];
        } else if (id == BL_OFF_TEXT) {
            uint32_t on = fx_z63_item51_blacklevel_stills(state->owner);
            *text = bl_choice[li][0u][on ? 1u : 0u];
        } else if (id == BL_ON_TEXT) {
            uint32_t on = fx_z63_item51_blacklevel_stills(state->owner);
            *text = bl_choice[li][1u][on ? 0u : 1u];
        } else if (id == PRORES_ROW_TEXT) {
            uint32_t grade = prores_current(state);
            *text = prores_row[grade < 4u ? grade : 0u];
        } else if (id >= (int32_t)H265_OPT_TEXT && id < (int32_t)H265_OPT_TEXT + 5) {
            uint32_t index = (uint32_t)id - H265_OPT_TEXT;
            *text = h265_choice[index][h265_current(state) == index ? 0u : 1u];
        } else if (id >= (int32_t)PRORES_OPT_TEXT && id < (int32_t)PRORES_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - PRORES_OPT_TEXT;
            *text = prores_choice[index];
        } else if (id >= (int32_t)NRAW_OPT_TEXT && id < (int32_t)NRAW_OPT_TEXT + 4) {
            uint32_t index = (uint32_t)id - NRAW_OPT_TEXT;
            *text = nraw_choice[index][nraw_current(state) == nraw_option_tier[index] ? 0u : 1u];
        } else if (id >= (int32_t)DESQ_OPT_TEXT && id < (int32_t)DESQ_OPT_TEXT + 8) {
            uint32_t index = (uint32_t)id - DESQ_OPT_TEXT;
            *text = desq_choice[index][
                fx_z63_item51_desq_ratio(state->owner) == index ? 0u : 1u];
        } else if (id >= (int32_t)WAV_OPT_TEXT && id < (int32_t)WAV_OPT_TEXT + 5) {
            uint32_t index = (uint32_t)id - WAV_OPT_TEXT;
            *text = wav_choice[index][
                fx_z63_wav_shutter_selected(state->owner) == index ? 0u : 1u];
        } else if (id >= (int32_t)LOG_OPT_TEXT && id < (int32_t)LOG_OPT_TEXT + (int32_t)FX_Z63_LOG_COUNT) {
            uint32_t index = (uint32_t)id - LOG_OPT_TEXT;
            *text = log_choice[index][1];
        } else if (id >= (int32_t)NLONR_OPT_TEXT &&
                   id < (int32_t)NLONR_OPT_TEXT + (int32_t)FX_Z63_NLOG_NR_COUNT) {
            uint32_t index = (uint32_t)id - NLONR_OPT_TEXT;
            *text = nlonr_choice[index][
                nlog_nr_current(state) == nlonr_option_level[index] ? 0u : 1u];
        } else if (id >= (int32_t)VA_OPT_TEXT &&
                   id < (int32_t)VA_OPT_TEXT + (int32_t)FX_Z63_VIEW_ASSIST_COUNT) {
            uint32_t index = (uint32_t)id - VA_OPT_TEXT;
            *text = va_choice[index][va_current(state) == index ? 0u : 1u];
        } else if (id == SDR_MODE_TEXT) {
            *text = sdr_mode[fx_z63_photo_tools_sdr_heif(state->owner) ? 0u : 1u];
        } else if (id == SDR_TITLE_TEXT) {
            *text = sdr_title[li];
        } else if (id >= (int32_t)SDR_OPT_TEXT && id < (int32_t)SDR_OPT_TEXT + 2) {
            uint32_t index = (uint32_t)id - SDR_OPT_TEXT;
            uint32_t heif = fx_z63_photo_tools_sdr_heif(state->owner) ? 1u : 0u;
            *text = sdr_choice[index][(index == heif) ? 0u : 1u];
        } else if (id == AREA_43_TEXT) {
            *text = area_43_choice[
                fx_z63_photo_tools_image_area(state->owner) == FX_Z63_PHOTO_AREA_43 ? 0u : 1u];
        } else if (id == AREA_239_TEXT) {
            *text = area_239_choice[
                fx_z63_photo_tools_display_area(state->owner) == FX_Z63_PHOTO_AREA_239 ? 0u : 1u];
        } else if (id == AREA_XPAN_TEXT) {
            *text = area_xpan_choice[
                fx_z63_photo_tools_display_area(state->owner) == FX_Z63_PHOTO_AREA_6524 ? 0u : 1u];
        } else if (id == RAW_UNCROP_ROW_TEXT) {
            *text = raw_uncropped_row[li][
                fx_z63_photo_tools_raw_uncropped(state->owner) ? 1u : 0u];
        } else if (id >= (int32_t)OG_OPT_TEXT &&
                   id < (int32_t)OG_OPT_TEXT + (int32_t)FX_Z63_ITEM51_OG_TEXT_COUNT) {
            uint32_t index = (uint32_t)id - OG_OPT_TEXT;
            if ((menu_file_type() == 2u || menu_file_type() == 3u) && index < 6u)
                *text = h265_opengate_row[index];
            else
                *text = opengate_row[index];
        } else {
            switch (id) {
            case FENESTRA_TEXT:
                *text = title;
                break;
            case MASTER_SWITCH_TEXT: {
                int on = atomic_load_explicit(&state->owner->fenestra_master_on,
                                              memory_order_acquire) != 0u;
                *text = switch_txt[li][on ? 1u : 0u];
                break;
            }
            case MASTER_STATUS_TEXT: {
                const z63_fenestra_adapter_t *ad = &state->owner->fenestra_adapter;
                if (!atomic_load_explicit(&state->owner->fenestra_booted, memory_order_acquire)) {
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u, u"booted=");
                    pos = append_u32(state->status_buf, 64u, pos, 0u);
                    pos = append_u16(state->status_buf, 64u, pos, u" init=");
                    pos = append_hex32(state->status_buf, 64u, pos, (uint32_t)ad->init_result);
                    pos = append_u16(state->status_buf, 64u, pos, u" write=");
                    (void)append_hex32(state->status_buf, 64u, pos, save ? save->rc : 0u);
                    *text = state->status_buf;
                    break;
                }
                if (ad->gate.last_result == Z63_GATE_ERR_STORE) {
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint32_t pos = append_u16(state->status_buf, 64u, 0u,
                                              status_store_error[li]);
                    pos = append_u16(state->status_buf, 64u, pos, u" s");
                    pos = append_u32(state->status_buf, 64u, pos, save->step);
                    pos = append_u16(state->status_buf, 64u, pos, u" r");
                    (void)append_hex32(state->status_buf, 64u, pos, save->rc);
                    *text = state->status_buf;
                    break;
                }
                if (!ad->gate.master_on) {
                    uint32_t bad = ad->gate.failed_rollback_mask != 0u ? 1u : 0u;
                    *text = status_off[li][bad];
                } else {
                    uint64_t visible = visible_feature_mask(state->owner);
                    uint32_t armed = popcount64(ad->gate.armed_mask & visible);
                    uint32_t total = popcount64(visible);
                    uint32_t warn = ((ad->gate.failed_arm_mask | ad->gate.failed_row_mask) &
                                     visible) != 0u;
                    uint32_t pos = 0u;
                    pos = append_u16(state->status_buf, 64u, pos,
                                     warn ? status_warn_prefix[li] : status_on_prefix[li]);
                    pos = append_u32(state->status_buf, 64u, pos, armed);
                    pos = append_u16(state->status_buf, 64u, pos, status_slash);
                    pos = append_u32(state->status_buf, 64u, pos, total);
                    const FxZ63SaveDiag *save = fx_z63_fenestra_gate_save_diag();
                    uint64_t now = fx_card_boot_clock_ms(0);
                    if (save->age_ms && now >= save->age_ms) {
                        pos = append_u16(state->status_buf, 64u, pos, u" \u5df2\u5b58");
                        pos = append_u32(state->status_buf, 64u, pos,
                                         (uint32_t)((now - save->age_ms) / 60000u));
                        pos = append_u16(state->status_buf, 64u, pos, u"m");
                    }
                    (void)append_u16(state->status_buf, 64u, pos,
                                     ad->font_armed ? status_misans : status_stock_font[li]);
                    *text = state->status_buf;
                }
                break;
            }
            case ONE_CLICK_TEXT:
                *text = language == 9 ? u"一鍵全開" : u"一键全开";
                break;
            case THANKS_TEXT:
                *text = language == 9 ? u"鳴謝" : u"鸣谢";
                break;
            case RESTORE_FACTORY_TEXT:
                *text = restore_txt[li];
                break;
            case CAT_PHOTO_TEXT:
                *text = category_entry[0u][li];
                break;
            case CAT_VIDEO_TEXT:
                *text = category_entry[1u][li];
                break;
            case CAT_FOCUS_TEXT:
                *text = category_entry[2u][li];
                break;
            case CAT_SYSTEM_TEXT:
                *text = category_entry[3u][li];
                break;
            case CAT_PHOTO_TITLE_TEXT:
                *text = category_title[0u][li];
                break;
            case CAT_VIDEO_TITLE_TEXT:
                *text = category_title[1u][li];
                break;
            case CAT_FOCUS_TITLE_TEXT:
                *text = category_title[2u][li];
                break;
            case CAT_SYSTEM_TITLE_TEXT:
                *text = category_title[3u][li];
                break;
            case BACK_TEXT:
            default:
                *text = back[li];
                break;
            }
        }
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    uint32_t log = log_label_type(state ? state->owner : 0, id);
    if (log < FX_Z63_LOG_COUNT) {
        *text = log_choice[log][1];
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    if (state && id == (int32_t)THERMAL_SWITCH_TEXT) {
        uint32_t li = language == 9 ? 1u : 0u;
        uint32_t policy = FX_Z63_THERMAL_POLICY_STOCK;
        if (fx_z63_fenestra_gate_feature_enabled(state->owner, Z63_FEATURE_THERMAL_STOP))
            policy = fx_z63_item51_thermal_policy(state->owner);
        if (policy >= FX_Z63_THERMAL_POLICY_COUNT) policy = FX_Z63_THERMAL_POLICY_STOCK;
        *text = thermal_switch_txt[li][policy];
        uint32_t length = 0u;
        while ((*text)[length]) ++length;
        *bytes = length * (uint32_t)sizeof(uint16_t);
        return;
    }
    fx_z63_text_original(language, id, text, bytes);
}

/* All Fenestra-added text IDs (>= stock text count) use fid 2 (ZH_CN), which
 * the C2.01 Port replaces with the MiSans HIF when master switch is on. */
int fx_z63_menu_font(int32_t language, int32_t id) {
    FxZ63PortState *owner = fx_z63_cached_menu_owner();
    if (owner && id >= (int32_t)FENESTRA_TEXT &&
        atomic_load_explicit(&owner->font_active, memory_order_acquire))
        return (int)Z63_FONT_FID_ZH_CN;
    return fx_z63_font_original(language, id);
}

uint64_t fx_z63_menu_navigate(uint32_t page) {
    if (page == PRORES_OPTION_PAGE || page == LOG_OPTION_PAGE) return 0u;
#if defined(__aarch64__)
    FxZ63Menu *state = menu_state();
    if (state && page == VA_OPTION_PAGE &&
        fx_z63_fenestra_feature_allowed(state->owner, "item51.view_assist")) {
        uint32_t native = 0u;
        if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &native) == 1u)
            (void)fx_z63_item51_select_view_assist(
                state->owner, native == 1u ? FX_Z63_VIEW_ASSIST_ON :
                                             FX_Z63_VIEW_ASSIST_OFF);
    }
    if (state && (page == FENESTRA_PAGE || page == PHOTO_CATEGORY_PAGE ||
                  page == VIDEO_CATEGORY_PAGE || page == FOCUS_CATEGORY_PAGE ||
                  page == SYSTEM_CATEGORY_PAGE || page == WAVEFORM_SETTINGS_PAGE))
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && fx_z63_item51_master(&state->owner->item51)) {
        int enabled = 0;
        if (state->video_installed) {
            enabled =
                (page == H265_OPTION_PAGE &&
                 fx_z63_fenestra_feature_allowed(state->owner, "h265_quality")) ||
                (page == NRAW_OPTION_PAGE &&
                 fx_z63_fenestra_feature_allowed(state->owner, "nraw_tier")) ||
                (page == DESQ_OPTION_PAGE &&
                 fx_z63_fenestra_feature_allowed(state->owner, "desqueeze")) ||
                (page == NLONR_OPTION_PAGE &&
                 fx_z63_fenestra_feature_allowed(state->owner, "item51.nlog_nr")) ||
                (page == LUT_OPTION_PAGE &&
                 fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut")) ||
                (page == LUT_SETTINGS_PAGE &&
                 fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut"));
        }
        if (!enabled && state->monitor_installed) {
            enabled = (page == VA_OPTION_PAGE &&
                       fx_z63_fenestra_feature_allowed(state->owner, "item51.view_assist")) ||
                      (page == BL_OPTION_PAGE && state->bl_installed) ||
                      ((0) &&
                       fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut") &&
                       fx_z63_fenestra_feature_allowed(state->owner, "item51.view_assist"));
        }
        if (enabled)
            return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && page == FX_Z63_AI_MODEL_PAGE && fx_z63_ai_allowed(state->owner))
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && fx_z63_af_overlay_allowed(state->owner) &&
        page == FX_Z63_AF_OVERLAY_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && (page == FX_Z63_PIXEL_PAGE || page == FX_Z63_PIXEL_FRAMES_PAGE) &&
        fx_z63_pixel_shift_allowed(state->owner))
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && state->sound_installed &&
        fx_z63_wav_shutter_allowed(state->owner) && page == WAV_OPTION_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (custom_option_page(page) || page == FX_Z63_PHOTO_SDR_PAGE ||
        page == WAV_OPTION_PAGE ||
        page == FX_Z63_AI_MODEL_PAGE || page == FX_Z63_AF_OVERLAY_PAGE ||
        page == FX_Z63_PIXEL_PAGE || page == FX_Z63_PIXEL_FRAMES_PAGE ||
        page == PHOTO_CATEGORY_PAGE || page == VIDEO_CATEGORY_PAGE ||
        page == FOCUS_CATEGORY_PAGE || page == SYSTEM_CATEGORY_PAGE)
        return 0u;
#else
    if (page == FX_Z63_AI_MODEL_PAGE || page == FX_Z63_AF_OVERLAY_PAGE ||
        page == FX_Z63_PIXEL_PAGE || page == FX_Z63_PIXEL_FRAMES_PAGE)
        return 0u;
#endif
    return fx_z63_navigate_original(page);
}

int fx_z63_menu_snapshot(FxZ63DebugMenu *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    FxNativePage *page = setup();
    out->page_identity = page ? (uint64_t)page->identity : 0u;
    out->descriptor = (uint64_t)atomic_load_explicit(descriptor(), memory_order_acquire);
    FxZ63Menu *state = menu_state();
    if (state) {
        out->installed = 1u;
        out->rows = state->descriptor.count;
        out->catalog = state->owner
            ? (uint32_t)atomic_load_explicit(&state->owner->fenestra_master_on, memory_order_acquire)
            : 0u;
    }
    return 1;
}
