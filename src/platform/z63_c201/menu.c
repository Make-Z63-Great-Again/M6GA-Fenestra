/* Setup page, Fenestra gate control page, and Item 51 native video menus for C2.01. */
#include "fenestra_memory.h"
#include "fenestra_native_font.h"
#include "fenestra_native_menu.h"
#include "fenestra_gate.h"
#include "port.h"
#include "menu_layout.h"
#include "photo_menu.h"
#include "photo_tools.h"
#include "nraw.h"
#include "item51_runtime.h"
#include "log_interlock.h"
#include "nlog_nr_runtime.h"
#include "view_assist_runtime.h"
#include "prores.h"
#include "prores_writer_routes.h"
#include "imenu.h"
#include "z63_feature_catalog.h"
#include "zh_font_loader.h"
#include "save_diag.h"
#include "sdk_services/z63_af_overlay.h"
#include "sdk_services/z63_af_overlay_menu_hook.h"
#include "sdk_services/z63_wav_shutter.h"
#include "sdk_services/z63_dehaze.h"
#include "sdk_services/z63_gate.h"
#include "sdk_services/z63_menu_internal.h"
#include "sdk_services/z63_menu_declare.h"
#include "sdk_services/z63_video_color.h"
#include "../../card_boot_native.h"

extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void);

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
    FxNativeMenu nlonr_menu, va_menu, bl_menu;
    FxNativeMenu lut_menu, lut_settings_menu;
    uint32_t lut_scanned_log;
    uint32_t lut_target_log;
    uint32_t lut_list_seq, lut_list_built_count, lut_list_built_log;
    const FxNativePage *lut_video_page;
    const FxNativeRow *lut_video_rows;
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
    FxNativePage af_page;
    FxNativeDescriptor af_descriptor;
    FxNativeRow af_rows[9];
    uintptr_t af_events[9];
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
    /* z63.menu v2: rows projected into each category page, the plugin own
     * page and the Setup extension rows. Port-owned copies only. */
    FxZ63Menu2Slot *decl_cat[4][Z63_MENU2_ROWS];
    uint32_t decl_cat_count[4];
    FxNativeMenu own_page_menu;
    FxZ63Menu2Slot *decl_own[Z63_MENU2_ROWS];
    uint32_t decl_own_count, decl_own_built, decl_dirty;
    uint32_t decl_own_owner, decl_own_page_id;
    uint64_t decl_own_sig;
    uint64_t decl_signature;
    /* Category page (1..4) the user last entered via fx_z63_menu_page. */
    uint32_t decl_active_category;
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

static int video_color_view_copy(FxZ63VideoColorView *view) {
    if (!view || !z63_svc_video_color_ui_view(view) || view->sequence == 0u) {
        if (view)
            memset(view, 0, sizeof(*view));
        return 0;
    }
    return 1;
}

static int video_color_view_active(FxZ63VideoColorView *view) {
    return video_color_view_copy(view) &&
        (view->flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE) != 0u;
}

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
    FxZ63PortState *owner = fx_z63_port_state();
    if (!owner) return 0;
    uintptr_t menu = atomic_load_explicit(&owner->menu, memory_order_acquire);
    if (!menu) return 0;
    FxZ63Menu *state = (FxZ63Menu *)menu;
    return atomic_load_explicit(&state->ready, memory_order_acquire) ? state : 0;
}

int fx_z63_menu_ready_state(FxZ63MenuTextState *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    FxZ63Menu *state = menu_state();
    if (!state) return 0;
    out->owner = state->owner;
    out->status_buf = state->status_buf;
    out->category_buf = state->category_buf;
    return 1;
}

#if defined(__aarch64__)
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

/* ProRes grades are offered on the stock file-type page only while a plugin
 * declared rows for that page, its feature is allowed and the writer
 * preimage matches. Otherwise the camera serves its own page untouched. */
/* Generic slot lookup for stock page 0x116 (Video file type):
 * - A CHOICE row with >= 2 options populates the multi-row variant block.
 * - Any other row (TOGGLE/ACTION/STATUS or single-option CHOICE) populates
 *   the single extra file-type row. Zero plugin names appear here. */
static FxZ63Menu2Slot *video_file_choice_slot(FxZ63PortState *owner) {
    if (!owner) return 0;
    FxZ63Menu2Slot *rows[4] = {0};
    uint32_t n = z63_menu2_place_rows(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE, rows, 4u);
    for (uint32_t i = 0u; i < n; ++i)
        if (rows[i]->control == FX_Z63_MENU2_CONTROL_CHOICE && rows[i]->option_count >= 2u)
            return rows[i];
    return 0;
}

static FxZ63Menu2Slot *video_file_single_slot(FxZ63PortState *owner) {
    if (!owner) return 0;
    FxZ63Menu2Slot *rows[4] = {0};
    uint32_t n = z63_menu2_place_rows(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE, rows, 4u);
    for (uint32_t i = 0u; i < n; ++i)
        if (rows[i]->control != FX_Z63_MENU2_CONTROL_CHOICE || rows[i]->option_count < 2u)
            return rows[i];
    return 0;
}

static FxZ63Menu2Slot *video_tone_slot(FxZ63PortState *owner) {
    return owner ? z63_menu2_place_slot(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) : 0;
}

static int video_grades(FxZ63PortState *owner) {
    FxZ63Menu2Slot *slot = video_file_choice_slot(owner);
    if (!slot) return 0;
#if defined(__aarch64__)
    if (!fx_z63_prores_writer_route_available(owner)) return 0;
#endif
    return 1;
}

static uint32_t video_grade_shown(FxZ63PortState *owner, const FxZ63Menu2Slot *slot) {
    if (slot && slot->value < slot->option_count)
        return slot->value;
    return owner && owner->prores_captured ? (owner->prores_grade & 3u) : 0u;
}

static int video_logs(FxZ63PortState *owner) {
    FxZ63Menu2Slot *slot = video_tone_slot(owner);
    if (!slot || slot->option_count < 2u) return 0;
    int mask = 0;
    for (uint32_t i = 0u; i < slot->option_count && i < 4u; ++i)
        mask |= (int)(1u << i);
    return mask;
}

static int video_single_row(FxZ63PortState *owner) {
    return video_file_single_slot(owner) != 0;
}

static uint64_t video_mark(FxNativePage *p, uint32_t id, uint32_t on) {
    if (on && VIDEO_FN(0x403bf168u, uint32_t (*)(void))() != 1u)
        VIDEO_FN(0x403c0f8cu, void (*)(FxNativePage *, uint32_t))(p, id);
    return VIDEO_FN(0x403c0ffcu, uint64_t (*)(FxNativePage *, uint32_t, uint32_t))(p, id, on);
}

/* Fill help area from the plugin-declared slot help text ID when available. */
static void video_help(FxNativePage *p) {
    FxZ63Menu *s = menu_state();
    if (!s || !s->owner) return;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    uint32_t row = fx_native_page_row_index(p);
    if (!d || row >= d->count) return;
    uint32_t id = ((const FxNativeRow *)d->rows)[row].word[6];
    FxZ63Menu2Slot *slot = 0;
    if (p->identity == 0x1160002u) {
        slot = (id == FILE_SINGLE_ID) ? video_file_single_slot(s->owner)
             : (id >= FILE_EXTRA_ID && id < FILE_EXTRA_ID + 3u) ? video_file_choice_slot(s->owner) : 0;
    } else if (p->identity == 0x1170002u && id >= TONE_EXTRA_A) {
        slot = video_tone_slot(s->owner);
    }
    if (!slot || !slot->help[0][0]) return;
    FxZ63Menu2Text ids;
    z63_menu2_text_ids(slot, &ids);
    int tone = p->identity == 0x1170002u;
    void *list = (uint8_t *)p + 0x18u;
    void *(*find)(uint32_t, void *) = VIDEO_FN(0x403ada94u, void *(*)(uint32_t, void *));
    void *label = find(tone ? 0x636u : 0x637u, list);
    void *frame = find(tone ? 0x634u : 0x631u, list);
    void *area = find(tone ? 0x633u : 0x632u, list);
    if (!label || !frame || !area) return;
    VIDEO_FN(0x4040a1acu, void (*)(void *, uint32_t))(label, ids.help);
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

/* Refresh row text IDs on 0x116/0x117 from the declaring plugin's slots. */
static void video_sync_file_texts(FxZ63Menu *s) {
    if (!s || !s->owner) return;
    FxZ63Menu2Slot *choice = video_file_choice_slot(s->owner);
    if (choice) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(choice, &ids);
        for (unsigned i = 0u; i < 3u && i + 1u < choice->option_count; ++i)
            s->files.rows[4u + i].word[0] = ids.option[i + 1u];
    }
    FxZ63Menu2Slot *single = video_file_single_slot(s->owner);
    if (single) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(single, &ids);
        s->files.rows[13u].word[0] = ids.title;
    }
}

static void video_sync_tone_texts(FxZ63Menu *s) {
    if (!s || !s->owner) return;
    FxZ63Menu2Slot *slot = video_tone_slot(s->owner);
    if (!slot) return;
    FxZ63Menu2Text ids;
    z63_menu2_text_ids(slot, &ids);
    for (unsigned i = 0u; i < 2u && i + 1u < slot->option_count; ++i) {
        s->tones.rows[9u + i].word[0] = ids.option[i + 1u];
        s->tones.rows[11u + i].word[0] = ids.option[i + 1u];
    }
}

static uint64_t video_file_entry(FxNativePage *p) {
    FxZ63Menu *s = menu_state();
    if (s) video_sync_file_texts(s);
    uint64_t r = VIDEO_FN(0x4058fe68u, uint64_t (*)(FxNativePage *))(p);
    if (s) {
        int grades = video_grades(s->owner);
        int single = video_single_row(s->owner);
        for (unsigned i = 4u; i <= 6u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, !grades);
        fx_z63_bl_stock_row_state((uintptr_t)p, 13u, !single);
        if (grades && menu_file_type() == 4u) {
            uint32_t grade = video_grade_shown(s->owner, video_file_choice_slot(s->owner));
            if (grade && grade < FX_Z63_PRO_RES_GRADE_COUNT) {
                video_mark(p, STOCK_PR_HQ, 0u);
                r = video_mark(p, FILE_EXTRA_ID + grade - 1u, 1u);
            }
        }
    }
    video_help(p);
    return r;
}

static void video_file_pick(FxNativePage **nav) {
    FxZ63Menu *s = menu_state();
    if (s && nav && *nav == &s->files.page && !s->video_fault &&
        fx_z63_item51_master(&s->owner->item51) &&
        !atomic_load(&s->owner->record.requested) &&
        !atomic_load(&s->owner->record.bound) && !fx_z63_item51_record_busy()) {
        uint32_t row = fx_native_page_row_index(*nav);
        int grade = row == 3u ? 0 : (row >= 4u && row <= 6u) ? (int)(row - 3u) : -1;
        FxZ63Menu2Slot *slot = video_file_choice_slot(s->owner);
        if (grade >= 0 && slot) {
            uint32_t prior = slot->value;
            if ((uint32_t)grade != prior &&
                fx_z63_prores_menu_apply(s->owner, (uint32_t)grade) != FX_OK) {
                s->video_fault = 1u;
                return;
            }
            if ((uint32_t)grade < slot->option_count)
                (void)z63_menu2_select_value(slot, (uint32_t)grade);
        }
    }
    VIDEO_FN(0x403c2c5cu, void (*)(FxNativePage **))(nav);
}

static uint64_t video_tone_entry(FxNativePage *p) {
    FxZ63Menu *s = menu_state();
    if (!s || p != &s->tones.page) return 0;
    video_sync_tone_texts(s);
    uint32_t parent = video_parent();
    if (parent == FILE_SINGLE_ID) {
        uint64_t r = VIDEO_FN(0x405907dcu, uint64_t (*)(FxNativePage *))(p);
        for (unsigned i = 1u; i < 13u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, 1u);
        fx_z63_bl_stock_row_state((uintptr_t)p, 0u, 0u);
        video_mark(p, s->tones.rows[0].word[6], 1u);
        video_help(p);
        return r;
    }
    if (video_grade(parent) < 0 && parent != STOCK_HV10) {
        uint64_t r = VIDEO_FN(0x405907dcu, uint64_t (*)(FxNativePage *))(p);
        for (unsigned i = 9u; i < 13u; i++) fx_z63_bl_stock_row_state((uintptr_t)p, i, 1u);
        return r;
    }
    int logs = video_logs(s->owner);
    for (unsigned i = 0; i < 13; i++)
        fx_z63_bl_stock_row_state((uintptr_t)p, i, !video_visible(parent, i, logs));
    uint32_t tone = video_get(parent == STOCK_HV10 ? FX_Z63_NLOG_NR_TONE_H265 : FX_Z63_PRO_RES_TONE_KEY);
    uint32_t i = parent == STOCK_HV10 ? (tone <= 2u ? 6u + tone : 6u) : (tone == 2u ? 5u : 4u);
    FxZ63Menu2Slot *tslot = video_tone_slot(s->owner);
    FxZ63VideoColorView view;
    int view_ok = video_color_view_copy(&view);
    if (view_ok && view.format_type != 0u &&
        view.format_type != video_get(FX_Z63_PRO_RES_FILE_TYPE_KEY))
        (void)z63_svc_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    uint32_t log = 0u;
    if (tslot && tslot->value > 0u && tslot->value < tslot->option_count)
        log = tslot->value;
    else if (view_ok && (view.flags & FX_Z63_VIDEO_COLOR_VIEW_ACTIVE) &&
             view.log_selected && view.log_type > 0u && view.log_type < 3u)
        log = view.log_type;
    if (log && (logs & (int)(1u << log)) && tone == 2u)
        i = (parent == STOCK_HV10 ? 10u : 8u) + log;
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

#if defined(__aarch64__)
extern const FxZ63LogDisplayConfig *z63_svc_video_color_log_display_config(uint32_t *generation) __attribute__((weak));

/* Wait briefly for the worker to publish the selected curve and HUD badge
 * before returning to Live View, so the first preview transition shows the
 * new state without requiring a second MENU enter/exit cycle. */
static void video_wait_display_sync(uint32_t start_gen, uint32_t want) {
    if (!z63_svc_video_color_log_display_config)
        return;
    for (uint32_t i = 0u; i < 80u; ++i) {
        uint32_t gen = 0u;
        const FxZ63LogDisplayConfig *cfg = z63_svc_video_color_log_display_config(&gen);
        if (want == 0u) {
            if (!cfg || cfg->selected == 0u)
                return;
        } else if (gen != start_gen && cfg && cfg->selected == want) {
            return;
        }
        if (fx_z63_item51_record_busy() || fx_card_boot_wait_ms(0, 5u) != FX_OK)
            return;
    }
}
#endif

static void video_pick(FxNativePage **nav) {
    FxZ63Menu *s = menu_state();
    if (!s || !nav || *nav != &s->tones.page || s->video_fault ||
        !fx_z63_item51_master(&s->owner->item51) ||
        atomic_load(&s->owner->record.requested) || atomic_load(&s->owner->record.bound)) return;
    uint32_t parent = video_parent(), row = fx_native_page_row_index(*nav);
    if (parent == FILE_SINGLE_ID) {
        if (row != 0u || !video_single_row(s->owner) || fx_z63_item51_record_busy()) return;
        FxZ63Menu2Slot *single = video_file_single_slot(s->owner);
        if (single) (void)z63_menu2_select_value(single, 1u);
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
    int logs = video_logs(s->owner), grades = video_grades(s->owner);
    if (!video_admit(parent, row, logs, grades, fx_z63_item51_record_busy())) return;
    if (video_raw(parent)) {
        VIDEO_FN(0x40590fc0u, void (*)(FxNativePage **))(nav);
        return;
    }
    uint32_t key = parent == STOCK_HV10 ? FX_Z63_NLOG_NR_TONE_H265 : FX_Z63_PRO_RES_TONE_KEY;
    uint32_t type = parent == STOCK_HV10 ? 3u : 4u;
    uint32_t tone = video_row_tone(parent, row);
    uint32_t log = video_row_log(row);
    uint32_t prior = video_get(FX_Z63_PRO_RES_FILE_TYPE_KEY), before = video_get(key);
    if (prior < 1u || prior > 6u || before > (parent == STOCK_HV10 ? 3u : 2u)) return;
    FxZ63Menu2Slot *tslot = video_tone_slot(s->owner);
    if (log != 0u) {
        if (!tslot || log >= tslot->option_count || fx_z63_item51_record_busy())
            return;
#if defined(__aarch64__)
        uint32_t start_gen = 0u;
        if (z63_svc_video_color_log_display_config)
            (void)z63_svc_video_color_log_display_config(&start_gen);
#endif
        /* Single authoritative menu2 event (coalesced in z63_menu2_select_value);
         * avoid dual-enqueueing UI_SELECT_LOG which could race across poll cadences. */
        s->lut_target_log = log;
        if (z63_menu2_select_value(tslot, log)) {
#if defined(__aarch64__)
            video_wait_display_sync(start_gen, log);
#endif
        }
        return;
    }
    if (tslot) {
        if (tone == 2u) {
#if defined(__aarch64__)
            uint32_t start_gen = 0u;
            if (z63_svc_video_color_log_display_config)
                (void)z63_svc_video_color_log_display_config(&start_gen);
#endif
            s->lut_target_log = 0u;
            if (z63_menu2_select_value(tslot, 0u)) {
#if defined(__aarch64__)
                video_wait_display_sync(start_gen, 0u);
#endif
            }
            return;
        }
        /* Switching to stock SDR/Vivid: update displayed value directly without
         * queueing a conflicting N-Log menu2 choice event. */
        tslot->value = 0u;
        (void)z63_svc_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_STOCK, tone);
        return;
    }
    int grade = video_grade(parent);
    FxZ63Menu2Slot *grade_slot = grade >= 0 ? video_file_choice_slot(s->owner) : 0;
    int applied = 1;
    int graded = 0;
    if (grade >= 0 && grades && grade_slot) {
        graded = fx_z63_prores_menu_apply(s->owner, (uint32_t)grade) == FX_OK;
        if (graded && (uint32_t)grade < grade_slot->option_count)
            (void)z63_menu2_select_value(grade_slot, (uint32_t)grade);
        if (!graded) {
            applied = 0;
            s->video_fault = 1u;
        }
    }
    if (applied)
        applied = video_pair(key, type, tone);
    if (!applied) {
        if (graded) {
            fx_z63_prores_master_off(s->owner);
            if (grade_slot)
                (void)z63_menu2_select_value(grade_slot, 0u);
        }
        if (!video_pair(key, prior, before)) s->video_fault = 1u;
        return;
    }
    if (prior != type) {
        VIDEO_FN(0x403e5e70u, void (*)(uint32_t))(0x16du);
        VIDEO_FN(0x40403ad0u, void (*)(uintptr_t, uint32_t, uint32_t))(0x40403a6cu, 3u, 7u);
        VIDEO_FN(0x403fba54u, void (*)(uint32_t))(0x1388u);
        VIDEO_FN(0x403e6ea8u, void (*)(void))();
    }
}

static uint64_t video_file_refresh(FxNativePage *p) {
    uint64_t r = VIDEO_FN(0x40590218u, uint64_t (*)(FxNativePage *))(p);
    FxZ63Menu *s = menu_state();
    if (!s || !s->owner || p != &s->files.page) return r;
    video_sync_file_texts(s);
    {
        int grades = video_grades(s->owner);
        int single = video_single_row(s->owner);
        for (unsigned i = 4u; i <= 6u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, !grades);
        fx_z63_bl_stock_row_state((uintptr_t)p, 13u, !single);
    }
    FxZ63VideoColorView view;
    int view_ok = video_color_view_copy(&view);
    uint32_t actual_type = video_get(FX_Z63_PRO_RES_FILE_TYPE_KEY);
    if (view_ok && view.format_type != 0u && view.format_type != actual_type)
        (void)z63_svc_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_REFRESH, 0u);
    char badge_buf[16];
    const char *badge = "SDR";
    uint32_t tone = video_get(FX_Z63_PRO_RES_TONE_KEY);
    if (tone == 2u) {
        FxZ63Menu2Slot *tslot = video_tone_slot(s->owner);
        if (tslot && tslot->value < tslot->option_count) {
            uint32_t k = 0u;
            for (; k + 1u < sizeof(badge_buf) && tslot->options[tslot->value][k]; ++k) {
                uint16_t u = tslot->options[tslot->value][k];
                badge_buf[k] = (u >= 0x20u && u < 0x7fu) ? (char)u : '?';
            }
            badge_buf[k] = '\0';
            badge = k ? badge_buf : "Log";
        } else {
            badge = "Log";
        }
    }
    VIDEO_FN(0x404066c8u, uint64_t (*)(const char *, uint32_t, uint32_t))(badge, 4u, 0x46u);
    static const uint32_t ids[] = {STOCK_PR_HQ, FILE_EXTRA_ID, FILE_EXTRA_ID + 1u, FILE_EXTRA_ID + 2u};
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


#define WAV_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state && state->owner) \
            (void)fx_z63_wav_shutter_request(state->owner, (value)); \
        return 1u; \
    }
#define NLONR_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_nlog_nr_apply(state->owner, (value)); \
        return 1u; \
    }
#define VA_MODE_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state && state->owner) { \
            FxZ63Menu2Slot *slot = z63_menu2_place_slot(state->owner, \
                FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST); \
            if (slot && (value) < slot->option_count) \
                (void)z63_menu2_select_value(slot, (value)); \
        } \
        (void)z63_svc_video_color_ui_command( \
            FX_Z63_VIDEO_COLOR_UI_ROUTE, (value)); \
        return 1u; \
    }
#define BL_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) (void)fx_z63_item51_select_blacklevel(state->owner, (value)); \
        return 1u; \
    }
#define LUT_STRENGTH_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        (void)z63_svc_video_color_ui_command( \
            FX_Z63_VIDEO_COLOR_UI_STRENGTH, (value)); \
        return 1u; \
    }
#define LUT_KIND_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        (void)z63_svc_video_color_ui_command( \
            FX_Z63_VIDEO_COLOR_UI_KIND, (value)); \
        return 1u; \
    }
#define LUT_PHOTO_LOG_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        (void)z63_svc_video_color_ui_command( \
            FX_Z63_VIDEO_COLOR_UI_PHOTO_LOG, (value)); \
        return 1u; \
    }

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
static void update_lut_option_radio(FxZ63Menu *state, uint32_t sel_row) {
    if (!state || !state->lut_menu.descriptor.count)
        return;
    uint32_t rows = state->lut_menu.descriptor.count;
    for (uint32_t r = 0u; r < rows; ++r) {
        uint32_t w = state->lut_menu.rows[r].word[4] & ~UINT32_C(1);
        if (r == sel_row)
            w |= 1u;
        state->lut_menu.rows[r].word[4] = w;
    }
    if (sel_row < rows)
        state->lut_menu.page.selected = (uint16_t)sel_row;
}

#define LUT_IDX_CHOICE(name, value) \
    static uint32_t name(void *context) { \
        (void)context; \
        FxZ63Menu *state = menu_state(); \
        if (state) \
            update_lut_option_radio(state, 1u + (uint32_t)(value)); \
        (void)z63_svc_video_color_ui_command( \
            FX_Z63_VIDEO_COLOR_UI_SELECT_LUT_IDX, (uint32_t)(value)); \
        return 1u; \
    }
static uint32_t select_lut_off(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (state)
        update_lut_option_radio(state, 0u);
    (void)z63_svc_video_color_ui_command(
        FX_Z63_VIDEO_COLOR_UI_SELECT_LUT_IDX, UINT32_MAX);
    return 1u;
}
LUT_IDX_CHOICE(select_lut_idx_0, 0u)
LUT_IDX_CHOICE(select_lut_idx_1, 1u)
LUT_IDX_CHOICE(select_lut_idx_2, 2u)
LUT_IDX_CHOICE(select_lut_idx_3, 3u)
LUT_IDX_CHOICE(select_lut_idx_4, 4u)
LUT_IDX_CHOICE(select_lut_idx_5, 5u)
LUT_IDX_CHOICE(select_lut_idx_6, 6u)
LUT_IDX_CHOICE(select_lut_idx_7, 7u)
LUT_IDX_CHOICE(select_lut_idx_8, 8u)
LUT_IDX_CHOICE(select_lut_idx_9, 9u)
LUT_IDX_CHOICE(select_lut_idx_10, 10u)
LUT_IDX_CHOICE(select_lut_idx_11, 11u)
LUT_IDX_CHOICE(select_lut_idx_12, 12u)
LUT_IDX_CHOICE(select_lut_idx_13, 13u)
LUT_IDX_CHOICE(select_lut_idx_14, 14u)
LUT_IDX_CHOICE(select_lut_idx_15, 15u)
LUT_IDX_CHOICE(select_lut_idx_16, 16u)
LUT_IDX_CHOICE(select_lut_idx_17, 17u)
LUT_IDX_CHOICE(select_lut_idx_18, 18u)
LUT_IDX_CHOICE(select_lut_idx_19, 19u)
LUT_IDX_CHOICE(select_lut_idx_20, 20u)
LUT_IDX_CHOICE(select_lut_idx_21, 21u)
LUT_IDX_CHOICE(select_lut_idx_22, 22u)
LUT_IDX_CHOICE(select_lut_idx_23, 23u)
LUT_IDX_CHOICE(select_lut_idx_24, 24u)
LUT_IDX_CHOICE(select_lut_idx_25, 25u)
LUT_IDX_CHOICE(select_lut_idx_26, 26u)
LUT_IDX_CHOICE(select_lut_idx_27, 27u)
LUT_IDX_CHOICE(select_lut_idx_28, 28u)
LUT_IDX_CHOICE(select_lut_idx_29, 29u)
LUT_IDX_CHOICE(select_lut_idx_30, 30u)
LUT_IDX_CHOICE(select_lut_idx_31, 31u)
static const uintptr_t k_lut_idx_actions[FX_Z63_LUT3D_LIST_MAX] = {
    (uintptr_t)select_lut_idx_0, (uintptr_t)select_lut_idx_1,
    (uintptr_t)select_lut_idx_2, (uintptr_t)select_lut_idx_3,
    (uintptr_t)select_lut_idx_4, (uintptr_t)select_lut_idx_5,
    (uintptr_t)select_lut_idx_6, (uintptr_t)select_lut_idx_7,
    (uintptr_t)select_lut_idx_8, (uintptr_t)select_lut_idx_9,
    (uintptr_t)select_lut_idx_10, (uintptr_t)select_lut_idx_11,
    (uintptr_t)select_lut_idx_12, (uintptr_t)select_lut_idx_13,
    (uintptr_t)select_lut_idx_14, (uintptr_t)select_lut_idx_15,
    (uintptr_t)select_lut_idx_16, (uintptr_t)select_lut_idx_17,
    (uintptr_t)select_lut_idx_18, (uintptr_t)select_lut_idx_19,
    (uintptr_t)select_lut_idx_20, (uintptr_t)select_lut_idx_21,
    (uintptr_t)select_lut_idx_22, (uintptr_t)select_lut_idx_23,
    (uintptr_t)select_lut_idx_24, (uintptr_t)select_lut_idx_25,
    (uintptr_t)select_lut_idx_26, (uintptr_t)select_lut_idx_27,
    (uintptr_t)select_lut_idx_28, (uintptr_t)select_lut_idx_29,
    (uintptr_t)select_lut_idx_30, (uintptr_t)select_lut_idx_31,
};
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

static uint32_t toggle_developer_mode(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    FxZ63PortState *owner = state->owner;
    const int debug_on =
        fx_z63_fenestra_gate_feature_enabled(owner, Z63_FEATURE_DEBUG_BRIDGE) != 0;
    const int write_on =
        fx_z63_fenestra_gate_feature_enabled(owner, Z63_FEATURE_CARD_WRITE) != 0;
    if (debug_on && write_on) {
        const int wr = fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_CARD_WRITE, 0);
        const int dbg = fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_DEBUG_BRIDGE, 0);
        return wr == Z63_GATE_OK && dbg == Z63_GATE_OK ? 1u : 0u;
    }
    if (debug_on || write_on) {
        (void)fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_CARD_WRITE, 0);
        (void)fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_DEBUG_BRIDGE, 0);
    }
    if (fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_DEBUG_BRIDGE, 1) != Z63_GATE_OK)
        return 0u;
    if (fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_CARD_WRITE, 1) != Z63_GATE_OK) {
        (void)fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_CARD_WRITE, 0);
        (void)fx_z63_fenestra_gate_set_feature(owner, Z63_FEATURE_DEBUG_BRIDGE, 0);
        return 0u;
    }
    return 1u;
}

uint32_t fx_z63_menu_declared_count(const FxZ63PortState *owner) {
    if (!owner) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i)
        if (owner->menu2.slots[i].in_use && owner->menu2.slots[i].visible)
            ++n;
    return n;
}

uint32_t fx_z63_menu_dev_mode_enabled(const FxZ63PortState *owner) {
    if (!owner) return 0u;
    return (fx_z63_fenestra_gate_feature_enabled(owner, Z63_FEATURE_DEBUG_BRIDGE) &&
            fx_z63_fenestra_gate_feature_enabled(owner, Z63_FEATURE_CARD_WRITE))
        ? 1u : 0u;
}

static void sync_declared_pages(FxZ63Menu *state);
static uint32_t declared_row_select(void *context);
#define MENU2_OWN_PAGE 0x701du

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
    if (z63_menu2_is_declared(slot)) {
        FxZ63Menu2Slot *decl = z63_menu2_declared(state->owner, slot);
        return decl ? z63_menu2_select(decl) : 0u;
    }
    return fx_z63_fenestra_gate_dispatch(state->owner, slot, 1u, 0u) == Z63_GATE_OK ? 1u : 0u;
}

static void sync_setup_rows(FxZ63Menu *state) {
    if (!state || !state->owner || !state->donor_row) return;
    FxZ63NativeExtRow *visible[Z63_GATE_MAX_FEATURES];
    uint32_t count = 0u;
    int master_on = atomic_load_explicit(&state->owner->fenestra_master_on, memory_order_acquire) != 0u;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        FxZ63NativeExtRow *slot = &state->owner->ext_rows[i];
        slot->setup_bound = 0u;
        if (master_on && slot->in_use && slot->visible &&
            z63_menu2_is_declared(slot) &&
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
        state->rows[row_idx].word[4] &= ~UINT32_C(0x80);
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
    sync_declared_pages(state);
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

static uint32_t restore_factory(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    (void)z63_svc_gate_restore_factory(state->owner);
    return 1u;
}

static int build_category_menu(FxZ63Menu *state, FxNativeMenu *menu,
                               uint32_t page_id, uint32_t title_text,
                               uint32_t category,
                               const uintptr_t callbacks[5]) {
    if (!state || !menu || !state->owner || !callbacks) return 0;
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t help[FX_NATIVE_ROWS];
    uint32_t count = 0u;
    /* Category pages render ONLY rows declared by loaded plugins via z63.menu v2. */
    FxZ63Menu2Slot *declared[Z63_MENU2_ROWS];
    uint32_t declared_count = z63_menu2_category(state->owner, category, declared,
                                                 FX_NATIVE_ROWS < Z63_MENU2_ROWS
                                                     ? FX_NATIVE_ROWS : Z63_MENU2_ROWS);
    for (uint32_t i = 0u; i < declared_count; ++i) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(declared[i], &ids);
        int subpage = declared[i]->control == FX_Z63_MENU2_CONTROL_SUBPAGE;
        entries[count].text = ids.title;
        entries[count].row = 0x7fc0u + declared[i]->text_slot;
        entries[count].submenu = subpage ? 1u : 0u;
        entries[count].value = 0u;
        entries[count].action = (uintptr_t)declared_row_select;
        entries[count].next = subpage ? MENU2_OWN_PAGE : page_id;
        help[count] = ids.help;
        state->decl_cat[category - 1u][i] = declared[i];
        ++count;
    }
    state->decl_cat_count[category - 1u] = declared_count;
    if (count == 0u) {
        /* Empty category: 0 plugin rows declared. Keep descriptor.count == 0
         * so DIAG reports cat=0 and navigation refuses an empty native list. */
        memset(menu, 0, sizeof(*menu));
        return 1;
    }
    const FxNativeMenuProfile profile = {
        setup(), state->donor_row, state->navigation, state->nav_terminal,
        0x2abu, {state->select_events[0], state->select_events[1],
                 state->select_events[2], state->select_events[3]},
        0x712u, FENESTRA_PAGE,
    };
    /* fx_native_menu_build refuses a page that already has an identity. */
    memset(menu, 0, sizeof(*menu));
    if (fx_native_menu_build(menu, &profile, page_id, title_text,
                             entries, count, callbacks) != FX_OK) {
        /* A failed page has no rows, so no index may map to a plugin slot. */
        state->decl_cat_count[category - 1u] = 0u;
        return 0;
    }
    for (uint32_t i = 0u; i < count; ++i)
        menu->rows[i].word[1] = help[i];
    return 1;
}

/* Select handler for a plugin row inside a category page. Nikon calls a row
 * callback without arguments, so the row comes from the active category page
 * (recorded by fx_z63_menu_page) and its current row index. The page is
 * rebuilt whenever the row set changes, so index and slot always agree. */
static uint32_t declared_row_select(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    uint32_t category = state->decl_active_category;
    if (!category || category > 4u) return 0u;
    FxNativeMenu *menus[4] = {&state->photo_menu, &state->video_category_menu,
                              &state->focus_menu, &state->system_menu};
    FxNativeMenu *menu = menus[category - 1u];
    uint32_t idx = fx_native_page_row_index(&menu->page);
    uint32_t port_rows = menu->descriptor.count - state->decl_cat_count[category - 1u];
    if (idx < port_rows || idx - port_rows >= state->decl_cat_count[category - 1u])
        return 0u;
    FxZ63Menu2Slot *slot = state->decl_cat[category - 1u][idx - port_rows];
    if (!slot || !slot->in_use) return 0u;
    uint32_t result = z63_menu2_select(slot);
    if (result && slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE)
        state->owner->menu2.own_page_owner = slot->owner;
    return result;
}

/* Rebuild the four category pages when a plugin row was added, removed or
 * re-ordered. Native widgets keep the page pointer, so the page identity and
 * backing storage stay put; only rows change. */
static void sync_declared_pages(FxZ63Menu *state) {
    if (!state || !state->owner) return;
    /* Master state and every row's (slot, place, order, visibility, value)
     * decide the page contents; anything else must not trigger a rebuild. */
    uint64_t signature = atomic_load_explicit(&state->owner->fenestra_master_on, memory_order_acquire);
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        const FxZ63Menu2Slot *slot = &state->owner->menu2.slots[i];
        signature = signature * 131u + (slot->in_use ? slot->text_slot * 7u + slot->place * 3u +
                                        slot->order + slot->visible * 5u + slot->value * 11u : 0u);
    }
    if (signature == state->decl_signature && state->decl_own_built)
        return;
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    int built =
        build_category_menu(state, &state->photo_menu, PHOTO_CATEGORY_PAGE,
                            CAT_PHOTO_TITLE_TEXT, Z63_CATEGORY_PHOTO, callbacks) &&
        build_category_menu(state, &state->video_category_menu, VIDEO_CATEGORY_PAGE,
                            CAT_VIDEO_TITLE_TEXT, Z63_CATEGORY_VIDEO, callbacks) &&
        build_category_menu(state, &state->focus_menu, FOCUS_CATEGORY_PAGE,
                            CAT_FOCUS_TITLE_TEXT, Z63_CATEGORY_FOCUS, callbacks) &&
        build_category_menu(state, &state->system_menu, SYSTEM_CATEGORY_PAGE,
                            CAT_SYSTEM_TITLE_TEXT, Z63_CATEGORY_SYSTEM, callbacks);
    if (!built) return;
    state->decl_signature = signature;
    state->decl_own_built = 1u;
}

/* Port-owned page listing one plugin's own rows. It is rebuilt on entry, so
 * a plugin that disappeared leaves nothing behind: the caller answers 0 and
 * the stock router keeps the user on the category page. */
static void sync_own_page_radio(FxZ63Menu *state) {
    if (!state || !state->decl_own_count) return;
    int32_t sel = -1;
    for (uint32_t i = 0u; i < state->decl_own_count; ++i) {
        FxZ63Menu2Slot *s = state->decl_own[i];
        int is_on = (s && s->in_use &&
                     s->control == FX_Z63_MENU2_CONTROL_RADIO &&
                     s->value == 1u) ? 1 : 0;
        if (is_on && sel < 0) sel = (int32_t)i;
        state->own_page_menu.rows[i].word[4] =
            (state->own_page_menu.rows[i].word[4] & ~UINT32_C(1)) | (uint32_t)is_on;
    }
    if (sel >= 0) {
        state->own_page_menu.page.selected = (uint16_t)sel;
        state->own_page_menu.page.tail = 0u;
    }
}

void fx_z63_menu_radio_sync(FxZ63PortState *owner, uint32_t plugin_owner) {
    if (!owner) return;
    uintptr_t mp = atomic_load_explicit(&owner->menu, memory_order_acquire);
    if (!mp) return;
    FxZ63Menu *state = (FxZ63Menu *)mp;
    if (!atomic_load_explicit(&state->ready, memory_order_acquire)) return;
    if (state->decl_own_owner == plugin_owner && state->decl_own_count)
        sync_own_page_radio(state);
}

static uint32_t own_row_select(void *context);
static int build_own_page(FxZ63Menu *state, uint32_t owner, uint32_t page_id,
                          uint32_t title_text, uint32_t parent_page) {
    FxNativeEntry entries[Z63_MENU2_ROWS];
    uint32_t help[Z63_MENU2_ROWS];
    uint32_t count = z63_menu2_own_page(state->owner, owner, state->decl_own, Z63_MENU2_ROWS);
    state->decl_own_count = count;
    if (!count) {
        state->decl_own_owner = 0u;
        state->decl_own_page_id = 0u;
        state->decl_own_sig = 0u;
        return 0;
    }
    uint64_t sig = ((uint64_t)owner << 32) ^ ((uint64_t)page_id << 16) ^
                   ((uint64_t)parent_page << 8) ^ (uint64_t)count;
    for (uint32_t i = 0u; i < count; ++i)
        sig = (sig * UINT64_C(1099511628211)) ^ (uint64_t)(state->decl_own[i]->text_slot + 1u);
    /* Avoid rebuilding (and resetting cursor) when nothing structurally changed. */
    if (state->decl_own_owner == owner && state->decl_own_page_id == page_id &&
        state->decl_own_sig == sig && state->own_page_menu.page.identity != 0u) {
        sync_own_page_radio(state);
        return 1;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(state->decl_own[i], &ids);
        entries[i].text = ids.title;
        entries[i].row = 0x7fc0u + state->decl_own[i]->text_slot;
        entries[i].submenu = 0u;
        entries[i].value = (state->decl_own[i]->control == FX_Z63_MENU2_CONTROL_RADIO &&
                            state->decl_own[i]->value == 1u) ? 1u : 0u;
        entries[i].action = (uintptr_t)own_row_select;
        entries[i].next = page_id;
        help[i] = ids.help;
    }
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    const FxNativeMenuProfile profile = {
        setup(), state->donor_row, state->navigation, state->nav_terminal,
        0x2abu, {state->select_events[0], state->select_events[1],
                 state->select_events[2], state->select_events[3]},
        0x712u, parent_page,
    };
    memset(&state->own_page_menu, 0, sizeof(state->own_page_menu));
    if (fx_native_menu_build(&state->own_page_menu, &profile, page_id,
                             title_text, entries, count, callbacks) != FX_OK)
        return 0;
    for (uint32_t i = 0u; i < count; ++i)
        state->own_page_menu.rows[i].word[1] = help[i];
    state->decl_own_owner = owner;
    state->decl_own_page_id = page_id;
    state->decl_own_sig = sig;
    sync_own_page_radio(state);
    return 1;
}

static uint32_t own_row_select(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    uint32_t idx = fx_native_page_row_index(&state->own_page_menu.page);
    if (idx >= state->decl_own_count) return 0u;
    uint32_t ok = z63_menu2_select(state->decl_own[idx]);
    if (ok && state->decl_own[idx]->control == FX_Z63_MENU2_CONTROL_RADIO)
        sync_own_page_radio(state);
    return ok;
}

static int build_va_option_menu(FxZ63Menu *state) {
    if (!state || !state->monitor_installed) return 0;
    FxZ63Menu2Slot *slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST);
    if (!slot || slot->option_count == 0u) return 1;
    FxZ63Menu2Text ids;
    z63_menu2_text_ids(slot, &ids);
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    static const uintptr_t actions[4] = {
        (uintptr_t)select_va_mode_off, (uintptr_t)select_va_mode_monitor,
        (uintptr_t)select_va_mode_burn, (uintptr_t)select_va_mode_both,
    };
    FxNativeEntry entries[4];
    uint32_t count = slot->option_count <= 4u ? slot->option_count : 4u;
    for (uint32_t i = 0u; i < count; ++i) {
        entries[i].text = ids.option[i];
        entries[i].row = 0x7e50u + i;
        entries[i].submenu = 0u;
        entries[i].value = 0u;
        entries[i].action = actions[i];
        entries[i].next = VA_OPTION_PAGE;
    }
    const FxNativeMenuProfile profile = {
        &state->monitor_page, &state->monitor_rows[MONITOR_VIEW_ASSIST_ROW],
        state->navigation, state->nav_terminal, 0x2abu,
        {state->select_events[0], state->select_events[1],
         state->select_events[2], state->select_events[3]},
        0x712u, MONITOR_PAGE,
    };
    memset(&state->va_menu, 0, sizeof(state->va_menu));
    return fx_native_menu_build(&state->va_menu, &profile, VA_OPTION_PAGE,
                                ids.title, entries, count,
                                callbacks) == FX_OK;
}

static int sync_layouts(FxZ63Menu *state) {
    if (!state || !state->owner)
        return 0;
    uint32_t feature_mask = 0u;
    FxZ63Menu2Slot *nraw_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW);
    FxZ63Menu2Slot *h265_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265);
    FxZ63Menu2Slot *tone_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE);
    FxZ63Menu2Slot *assist_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST);
    FxZ63Menu2Slot *mon_row_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW);
    if (nraw_slot)
        feature_mask |= FX_Z63_VIDEO_FEATURE_NRAW;
    if (h265_slot)
        feature_mask |= FX_Z63_VIDEO_FEATURE_H265;
    const int enable_va = assist_slot != 0;
    const int enable_lut = tone_slot != 0;
    if (enable_lut)
        feature_mask |= FX_Z63_VIDEO_FEATURE_LUT3D;
    const int enable_bl = state->bl_installed && mon_row_slot != 0;
    const uint32_t combined = (feature_mask |
                              (enable_va ? UINT32_C(0x100) : 0u) |
                              (enable_bl ? UINT32_C(0x200) : 0u) |
                              (enable_lut ? UINT32_C(0x400) : 0u) |
                              (nraw_slot ? ((nraw_slot->text_slot + 1u) << 12) : 0u) |
                              (h265_slot ? ((h265_slot->text_slot + 1u) << 18) : 0u) |
                              (assist_slot ? ((assist_slot->text_slot + 1u) << 24) : 0u)) ^
                              (tone_slot ? ((tone_slot->text_slot + 1u) << 27) : 0u);
    if (state->layout_mask == combined) {
#if defined(__aarch64__)
        if (state->video_installed) {
            video_sync_file_texts(state);
            video_sync_tone_texts(state);
        }
#endif
        return 1;
    }
    if (state->video_installed && state->stock_video_rows && state->stock_video_events) {
#if defined(__aarch64__)
        video_sync_file_texts(state);
        video_sync_tone_texts(state);
#endif
        FxZ63Menu2Text nraw_ids = {0}, h265_ids = {0};
        if (nraw_slot) z63_menu2_text_ids(nraw_slot, &nraw_ids);
        if (h265_slot) z63_menu2_text_ids(h265_slot, &h265_ids);
        FxZ63VideoLayout video_layout = {
            .nraw_row = 0x7f40u, .h265_row = 0x7f41u,
            .desq_row = 0x7f42u,
            .lut_row = 0x7f45u,
            .nraw_text = nraw_slot ? nraw_ids.title : NRAW_ROW_TEXT,
            .h265_text = h265_slot ? h265_ids.title : H265_ROW_TEXT,
            .desq_text = DESQ_ROW_TEXT,
            .lut_text = LUT_ROW_TEXT,
            .terminal = 0x3f2u, .nraw_page = NRAW_OPTION_PAGE,
            .h265_page = H265_OPTION_PAGE, .desq_page = DESQ_OPTION_PAGE,
            .nlog_nr_page = NLONR_OPTION_PAGE,
            .lut_page = LUT_OPTION_PAGE,
            .action = (uintptr_t)handled,
            .enable_nlog_nr = 0,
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
        if (enable_bl && mon_row_slot) {
            FxZ63Menu2Text mon_ids = {0};
            z63_menu2_text_ids(mon_row_slot, &mon_ids);
            FxNativeRow *bl_row = &state->monitor_rows[MONITOR_BL_ROW];
            *bl_row = state->stock_monitor_rows[MONITOR_BL_ROW];
            bl_row->word[0] = mon_ids.title;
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

static int install_wav_menu(FxZ63Menu *state,const FxNativePage *sound,
    const FxNativeDescriptor *desc,const FxNativeRow *stock_rows,const uintptr_t *stock_events) {
    const FxZ63WavConfig *c=&fx_z63_wav_shutter_config_state;
    if(!state||state->sound_installed)return 1;
    if(!sound||!desc||!stock_rows||!stock_events||!c->sound_id)return 1;
    state->sound_page=*sound;state->sound_descriptor=*desc;
    state->sound_descriptor.rows=(uintptr_t)state->sound_rows;
    state->sound_descriptor.events=(uintptr_t)state->sound_events;
    state->sound_descriptor.count=FX_Z63_SOUND_ROWS;
    state->sound_page.descriptor=(uintptr_t)&state->sound_descriptor;
    if(fx_z63_wav_shutter_sound_layout_hook(state->sound_rows,state->sound_events,
       state->sound_extra,stock_rows,stock_events,FX_Z63_SOUND_STOCK_ROWS,
       (uintptr_t)handled)!=FX_OK)return 0;
    static const uintptr_t actions[5]={(uintptr_t)select_wav_off,(uintptr_t)select_wav_1,
        (uintptr_t)select_wav_2,(uintptr_t)select_wav_3,(uintptr_t)select_wav_4};
    FxNativeEntry entries[5];
    for(uint32_t i=0u;i<5u;++i) {
        entries[i]=(FxNativeEntry){c->option_text_base+i,c->option_row_base+i,0u,0u,actions[i],c->page_id};
    }
    static const uint32_t events4[4]={0x2b3u,0x2b8u,0x2ccu,0x2dbu};
    const FxNativeMenuProfile p={&state->sound_page,&state->sound_rows[1],
        (const FxNativeEvent *)(uintptr_t)stock_events[2],0x3f2u,0x2abu,
        {events4[0],events4[1],events4[2],events4[3]},0x712u,FX_Z63_SOUND_PAGE};
    const uintptr_t callbacks[5]={(uintptr_t)handled,(uintptr_t)handled,0x403c32c8u,
        (uintptr_t)handled,(uintptr_t)handled};
    if(fx_native_menu_build(&state->wav_menu,&p,c->page_id,c->title_text_id,
       entries,5u,callbacks)!=FX_OK)return 0;
    state->sound_installed=1u;return 1;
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

int fx_z63_menu_blacklevel_page_active(uint64_t window) {
    FxZ63Menu *state = menu_state();
    if (!state || !state->monitor_installed || !state->bl_installed || !window ||
        !fx_z63_item51_master(&state->owner->item51))
        return 0;
    return *(const uintptr_t *)((const uint8_t *)(uintptr_t)window + 0x50u) ==
           (uintptr_t)&state->monitor_descriptor;
}

static uint32_t lut_selected_row(uint32_t list_log, uint32_t count) {
    FxZ63VideoColorView view;
    if (video_color_view_copy(&view) && view.log_type == list_log &&
        view.lut_selected && view.lut_file_idx < count)
        return 1u + view.lut_file_idx;
    return 0u;
}

static int build_lut_option_menu(FxZ63Menu *state, uint32_t count,
                                 uint32_t list_log, uint32_t list_seq) {
    if (!state || !state->lut_video_page || !state->lut_video_rows)
        return 0;
    if (count > FX_Z63_LUT3D_LIST_MAX)
        count = FX_Z63_LUT3D_LIST_MAX;
    uint32_t sel_row = lut_selected_row(list_log, count);
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    const FxNativeMenuProfile video_profile = {
        state->lut_video_page, &state->lut_video_rows[NRAW_DONOR_ROW],
        state->navigation, state->nav_terminal, 0x2abu,
        {state->select_events[0], state->select_events[1],
         state->select_events[2], state->select_events[3]},
        0x712u, VIDEO_PAGE,
    };
    FxNativeEntry lut_entries[FX_NATIVE_ROWS];
    uint32_t n = 0u;
    lut_entries[n++] = (FxNativeEntry){
        LUT_OFF_TEXT, 0x7e70u, 0u, sel_row == 0u ? 1u : 0u,
        (uintptr_t)select_lut_off, LUT_OPTION_PAGE
    };
    for (uint32_t i = 0u; i < count && n + 1u < FX_NATIVE_ROWS; ++i) {
        uint32_t row_idx = n;
        lut_entries[n++] = (FxNativeEntry){
            LUT_LIST_TEXT_BASE + i, 0x7ea0u + i, 0u,
            row_idx == sel_row ? 1u : 0u,
            k_lut_idx_actions[i], LUT_OPTION_PAGE
        };
    }
    lut_entries[n++] = (FxNativeEntry){
        LUT_SETTINGS_TEXT, 0x7e79u, 0u, 0u, (uintptr_t)handled, LUT_SETTINGS_PAGE
    };
    memset(&state->lut_menu, 0, sizeof(state->lut_menu));
    if (fx_native_menu_build(&state->lut_menu, &video_profile,
                             LUT_OPTION_PAGE, LUT_TITLE_TEXT,
                             lut_entries, n, callbacks) != FX_OK)
        return 0;
    state->lut_menu.page.selected = (uint16_t)sel_row;
    state->lut_list_seq = list_seq;
    state->lut_list_built_count = count;
    state->lut_list_built_log = list_log;
    return 1;
}

static uint32_t lut_current_log(const FxZ63PortState *owner);

uint32_t fx_z63_menu_active_lut_log(void) {
    FxZ63Menu *state = menu_state();
    if (!state)
        return FX_Z63_LOG_NLOG;
    return lut_current_log(state->owner);
}

static void sync_lut_option_menu(FxZ63Menu *state) {
    if (!state || !state->lut_video_page || !state->lut_video_rows)
        return;
    uint32_t cur_log = lut_current_log(state->owner);
    uint32_t count = 0u, list_seq = 0u;
    if (!z63_svc_video_color_lut_list(cur_log, &count, &list_seq, 0))
        return;
    if (state->lut_list_seq != list_seq ||
        state->lut_list_built_log != cur_log ||
        state->lut_list_built_count != count)
        (void)build_lut_option_menu(state, count, cur_log, list_seq);
    else
        update_lut_option_radio(state, lut_selected_row(cur_log, count));
}

static int install_lut_menus(FxZ63Menu *state,
                             const FxNativePage *video,
                             const FxNativeRow *video_rows,
                             const FxNativePage *monitor,
                             const FxNativeRow *monitor_rows) {
    if (!state || !video || !video_rows || !monitor || !monitor_rows)
        return 0;
    state->lut_video_page = video;
    state->lut_video_rows = video_rows;
    state->lut_scanned_log = UINT32_MAX;
    state->lut_target_log = UINT32_MAX;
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
    return build_lut_option_menu(state, 0u, FX_Z63_LOG_NLOG, 0u) &&
           fx_native_menu_build(&state->lut_settings_menu, &video_profile,
                                LUT_SETTINGS_PAGE, LUT_SETTINGS_TITLE_TEXT,
                                lut_settings_entries,
                                (uint32_t)(sizeof(lut_settings_entries) /
                                           sizeof(*lut_settings_entries)),
                                callbacks) == FX_OK;
}

static void menu_note_reason(FxZ63PortState *owner, uint32_t reason) {
    if (owner)
        atomic_store_explicit(&owner->menu_install_reason, reason, memory_order_release);
}

static void menu_note_subfail(FxZ63PortState *owner, uint32_t bit) {
    if (owner)
        atomic_fetch_or_explicit(&owner->menu_install_subfail, bit, memory_order_release);
}

void fx_z63_menu_reserve(FxZ63PortState *owner) {
    if (!owner || owner->menu_reserved ||
        atomic_load_explicit(&owner->menu, memory_order_acquire))
        return;
    /* Pure RAM allocation before plugin workers start; zero card or UI I/O. */
    owner->menu_reserved = fx_card_boot_allocate(0, (uint32_t)sizeof(FxZ63Menu));
}

static uint32_t lut_current_log(const FxZ63PortState *owner) {
    FxZ63Menu *state = menu_state();
    FxZ63VideoColorView view;
    int view_ok = video_color_view_copy(&view) && view.log_type < FX_Z63_LOG_COUNT;
    if (state && state->lut_target_log < FX_Z63_LOG_COUNT) {
        if (view_ok && view.log_type == state->lut_target_log)
            state->lut_target_log = UINT32_MAX;
        else
            return state->lut_target_log;
    }
    if (owner) {
        FxZ63Menu2Slot *tslot = z63_menu2_place_slot(
            (FxZ63PortState *)owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE);
        if (tslot && tslot->value < FX_Z63_LOG_COUNT)
            return tslot->value;
    }
    return view_ok ? view.log_type : FX_Z63_LOG_NLOG;
}

/* The plugin scans asynchronously. Enqueue once per Log selection; rendering
 * never blocks the UI thread on card I/O. */
static void lut_list_refresh(FxZ63Menu *state) {
    const uint32_t log = lut_current_log(state->owner);
    FxZ63VideoColorView view;
    if (video_color_view_copy(&view) &&
        z63_svc_video_color_ui_command(
            FX_Z63_VIDEO_COLOR_UI_SCAN, log))
        state->lut_scanned_log = log;
}

void fx_z63_menu_install(FxZ63PortState *owner) {
    if (!owner || atomic_load_explicit(&owner->menu, memory_order_acquire))
        return;
    atomic_store_explicit(&owner->menu_install_subfail, 0u, memory_order_release);
    FxNativePage *page = setup();
    uintptr_t stock_addr = stock_descriptor_addr();
    if ((page->identity >> 16) != SETUP_PAGE ||
        atomic_load_explicit(descriptor(), memory_order_acquire) != stock_addr) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_SETUP_PAGE);
        return;
    }
    const FxNativeDescriptor *stock = (const FxNativeDescriptor *)stock_addr;
    if (!stock_descriptor_valid(stock)) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_SETUP_DESC);
        return;
    }
    const FxNativeRow *rows = (const FxNativeRow *)stock->rows;
    const FxNativeEvent *navigation = stock_navigation();
    if (rows[DONOR_ROW].word[0] != 912u || navigation[55].event != 0x3f2u) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_DONOR_ROW);
        return;
    }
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
        video_descriptor->count != FX_Z63_VIDEO_STOCK_ROWS) {
        video = 0; video_descriptor = 0;
        menu_note_subfail(owner, FX_Z63_MENU_SUB_VIDEO);
    } else {
        video_rows = (const FxNativeRow *)video_descriptor->rows;
        video_events = (const uintptr_t *)video_descriptor->events;
        if (video_rows[NRAW_DONOR_ROW].word[6] != FX_Z63_VIDEO_NRAW_STOCK_ROW_ID ||
            !video_events[NRAW_DONOR_ROW] ||
            video_rows[19].word[6] != FX_Z63_VIDEO_ISO_STOCK_ROW_ID ||
            !video_events[19]) {
            video = 0; video_descriptor = 0; video_rows = 0; video_events = 0;
            menu_note_subfail(owner, FX_Z63_MENU_SUB_VIDEO);
        }
    }
    monitor = (const FxNativePage *)(uintptr_t)MONITOR_PAGE_ADDRESS;
    monitor_descriptor = (const FxNativeDescriptor *)(uintptr_t)MONITOR_DESCRIPTOR;
    if (monitor->identity != UINT32_C(0x01930002) ||
        monitor->descriptor != MONITOR_DESCRIPTOR || monitor->callbacks != MONITOR_CALLBACKS ||
        monitor_descriptor->flags != UINT32_C(0x80001200) ||
        monitor_descriptor->header != MONITOR_HEADER ||
        monitor_descriptor->rows != MONITOR_ROWS_ADDRESS ||
        monitor_descriptor->events != MONITOR_EVENTS_ADDRESS ||
        monitor_descriptor->count != FX_Z63_MONITOR_STOCK_ROWS) {
        monitor = 0; monitor_descriptor = 0;
        menu_note_subfail(owner, FX_Z63_MENU_SUB_MONITOR);
    } else {
        monitor_rows = (const FxNativeRow *)monitor_descriptor->rows;
        monitor_events = (const uintptr_t *)monitor_descriptor->events;
        if (monitor_rows[MONITOR_VIEW_ASSIST_ROW].word[6] !=
                FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID ||
            !monitor_events[MONITOR_VIEW_ASSIST_ROW]) {
            monitor = 0; monitor_descriptor = 0; monitor_rows = 0; monitor_events = 0;
            menu_note_subfail(owner, FX_Z63_MENU_SUB_MONITOR);
        } else {
            monitor_row29 = (const FxNativeEvent *)(uintptr_t)MONITOR_ROW29_EVENTS;
            if (monitor_rows[MONITOR_BL_ROW].word[6] != MONITOR_BL_ROW_ID ||
                monitor_events[MONITOR_BL_ROW] != (uintptr_t)monitor_row29 ||
                monitor_row29[BL_EVENT_COUNT - 1u].event != UINT64_C(0x3f2))
                monitor_row29 = 0;
        }
    }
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
            !video_events[NRAW_DONOR_ROW] || !video_events[19]) {
            video = 0; video_descriptor = 0; video_rows = 0; video_events = 0;
            menu_note_subfail(owner, FX_Z63_MENU_SUB_VIDEO);
        }
    }
    if (!fonts || !attributes || !attributes[1]) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_FONTS);
        return;
    }

    int used_reserved = owner->menu_reserved != 0;
    FxZ63Menu *state = used_reserved
        ? (FxZ63Menu *)owner->menu_reserved
        : fx_card_boot_allocate(0, (uint32_t)sizeof(*state));
    if (!state) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_ALLOC);
        return;
    }
    memset(state, 0, sizeof(*state));
    state->owner = owner;
    state->lut_scanned_log = UINT32_MAX;
    lut_list_refresh(state);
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
    /* Fenestra page owns only Port system controls: master switch, status,
     * developer mode (USB debug & card-write consent), empty category
     * containers for plugin-declared rows, and factory restore. */
    const FxNativeEntry main_entries[] = {
        {MASTER_SWITCH_TEXT, 0x7ff1u, 0u, 0u, (uintptr_t)toggle_master, FENESTRA_PAGE},
        {MASTER_STATUS_TEXT, 0x7ff2u, 0u, 0u, (uintptr_t)handled, FENESTRA_PAGE},
        {DEV_MODE_TEXT, 0x7ff9u, 0u, 0u, (uintptr_t)toggle_developer_mode, FENESTRA_PAGE},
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
    if (fx_native_menu_build(&state->menu, &main_profile, FENESTRA_PAGE, FENESTRA_TEXT,
                             main_entries, (uint32_t)(sizeof(main_entries) / sizeof(*main_entries)), callbacks) != FX_OK ||
        fx_native_menu_link(state->entry, state->navigation, main_profile.terminal, main_profile.select_events,
                            (uintptr_t)handled, FENESTRA_PAGE) != FX_OK) {
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_MAIN_BUILD);
        return;
    }
    for (uint32_t i = 0u; i < 8u; ++i)
        state->menu.rows[i].word[1] = main_help[i];
    if (!build_category_menu(state, &state->photo_menu, PHOTO_CATEGORY_PAGE,
                             CAT_PHOTO_TITLE_TEXT, Z63_CATEGORY_PHOTO, callbacks) ||
        !build_category_menu(state, &state->video_category_menu, VIDEO_CATEGORY_PAGE,
                             CAT_VIDEO_TITLE_TEXT, Z63_CATEGORY_VIDEO, callbacks) ||
        !build_category_menu(state, &state->focus_menu, FOCUS_CATEGORY_PAGE,
                             CAT_FOCUS_TITLE_TEXT, Z63_CATEGORY_FOCUS, callbacks) ||
        !build_category_menu(state, &state->system_menu, SYSTEM_CATEGORY_PAGE,
                             CAT_SYSTEM_TITLE_TEXT, Z63_CATEGORY_SYSTEM, callbacks)) {
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_CATEGORY_BUILD);
        return;
    }
    if (video && video_descriptor && video_rows && video_events) {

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
        if (fx_native_menu_build(&state->nlonr_menu, &option_profile, NLONR_OPTION_PAGE,
                                 NLONR_TITLE_TEXT, nlonr_entries,
                                 (uint32_t)(sizeof(nlonr_entries) / sizeof(*nlonr_entries)),
                                 callbacks) != FX_OK) {
            menu_note_subfail(owner, FX_Z63_MENU_SUB_VIDEO);
        } else {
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
                video_build(&state->tones, tn, (uintptr_t)video_tone_entry, (uintptr_t)video_pick, LOG_OPT_TEXT);
                state->files.callbacks[4] = (uintptr_t)video_file_refresh;
                /* OK on the four ProRes rows applies the pressed grade before
                 * Nikon's confirm opens the tone page. */
                for (unsigned i = 0u; i < 16u; ++i) {
                    uint32_t event = (uint32_t)state->files.actions[i].event & 0xffffu;
                    if (event == 0x2b8u || event == 0x2dbu)
                        state->files.actions[i].callback = (uintptr_t)video_file_pick;
                }
                video_bind_moves(&state->files, 0, (uintptr_t)video_move);
                video_bind_moves(&state->tones, 1, (uintptr_t)video_move);
                state->video_ready = 1u;
            }
#endif
        }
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
            menu_note_subfail(owner, FX_Z63_MENU_SUB_MONITOR);
        } else {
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
                menu_note_subfail(owner, FX_Z63_MENU_SUB_BL);
            }
        }
    }
    if (state->video_installed && state->monitor_installed &&
        !install_lut_menus(state, video, video_rows, monitor, monitor_rows)) {
        menu_note_subfail(owner, FX_Z63_MENU_SUB_LUT);
    }
    (void)sync_layouts(state);
    if (sound && sound_descriptor && sound_rows && sound_events) {
        if (!install_wav_menu(state, sound, sound_descriptor,
                              sound_rows, sound_events)) {
            menu_note_subfail(owner, FX_Z63_MENU_SUB_WAV);
        }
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
            menu_note_subfail(owner, FX_Z63_MENU_SUB_PHOTO);
            goto photo_done;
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
            menu_note_subfail(owner, FX_Z63_MENU_SUB_PHOTO);
            goto photo_done;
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
            menu_note_subfail(owner, FX_Z63_MENU_SUB_PHOTO);
            goto photo_done;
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
            menu_note_subfail(owner, FX_Z63_MENU_SUB_PHOTO);
            goto photo_done;
        }
        state->photo_stock_image = page_image;
        state->photo_stock_area = page_area;
        state->photo_stock_tone = page_tone;
        state->photo_installed = 1u;
    }
photo_done:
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
    state->rows[0].word[4] &= ~UINT32_C(0x80);
    state->rows[0].word[6] = 0x7ff0u;
    state->events[0] = (uintptr_t)state->entry;
    state->descriptor.rows = (uintptr_t)state->rows;
    state->descriptor.events = (uintptr_t)state->events;
    sync_setup_rows(state);
    (void)sync_layouts(state);

    FxNativeTextBank *bank = 0;
    if (fx_native_text_bank_create((FxIndexMemory){0, fx_card_boot_allocate, fx_card_boot_release}, fonts, attributes,
                                   FENESTRA_TEXT, 29u, z63_menu2_text_end(), fonts[912],
                                   ((const uint8_t *)attributes[1])[912], &bank) != FX_OK) {
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_TEXT_BANK);
        return;
    }
    uintptr_t empty = 0u;
    if (fx_card_port_boot_aborted() || !atomic_compare_exchange_strong(&owner->menu, &empty, (uintptr_t)state)) {
        fx_card_boot_release(0, bank);
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_PUBLISH_MENU);
        return;
    }
    uintptr_t stock_font = (uintptr_t)fonts;
    uintptr_t stock_attributes = (uintptr_t)attributes;
    /* Stock widgets can retain either generation of the resource roots. */
    if (!atomic_compare_exchange_strong(font_root, &stock_font, (uintptr_t)bank->fonts)) {
        fx_card_boot_release(0, bank);
        atomic_store_explicit(&owner->menu, 0u, memory_order_release);
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_PUBLISH_FONTS);
        return;
    }
    if (atomic_compare_exchange_strong(attribute_root, &stock_attributes, (uintptr_t)bank->attributes)) {
        uintptr_t stock_descriptor = stock_addr;
        if (!fx_card_port_boot_aborted()) {
            atomic_store_explicit(&state->ready, 1u, memory_order_release);
            if (atomic_compare_exchange_strong(descriptor(), &stock_descriptor, (uintptr_t)&state->descriptor)) {
                owner->menu_reserved = 0;
                menu_note_reason(owner, FX_Z63_MENU_OK);
                if (fx_z63_item51_master(&owner->item51))
                    fx_z63_imenu_prepare(owner);
                return;
            }
            atomic_store_explicit(&state->ready, 0u, memory_order_release);
        }
        uintptr_t new_attributes = (uintptr_t)bank->attributes;
        (void)atomic_compare_exchange_strong(attribute_root, &new_attributes, (uintptr_t)attributes);
    }
    uintptr_t new_font = (uintptr_t)bank->fonts;
    (void)atomic_compare_exchange_strong(font_root, &new_font, (uintptr_t)fonts);
    /* The bank was visible to stock readers, but the menu descriptor was never published. */
    atomic_store_explicit(&owner->menu, 0u, memory_order_release);
    if (!used_reserved) fx_card_boot_release(0, state);
    menu_note_reason(owner, FX_Z63_MENU_ERR_PUBLISH_DESC);
}

static int custom_option_page(uint32_t page) {
    return page == H265_OPTION_PAGE || page == NRAW_OPTION_PAGE ||
           page == DESQ_OPTION_PAGE || page == PRORES_OPTION_PAGE ||
           page == NLONR_OPTION_PAGE ||
           page == LOG_OPTION_PAGE || page == VA_OPTION_PAGE ||
           page == BL_OPTION_PAGE || page == LUT_OPTION_PAGE ||
           0 || page == LUT_SETTINGS_PAGE ||
           0;
}

FxNativePage *fx_z63_menu_page(uint32_t group, uint32_t id) {
    if (group != 2u) return fx_z63_page_original(group, id);
    uint32_t page = id & 65535u;
    if (page == 0x701au || page == 0x701cu) return 0;
    if (page == PRORES_OPTION_PAGE || page == LOG_OPTION_PAGE) return 0;
    if (page == SETUP_PAGE) {
        FxZ63PortState *owner = fx_z63_port_state();
        if (owner) {
            extern void fx_z63_port_request_late_app_ready(uint32_t) __attribute__((weak));
            if (fx_z63_port_request_late_app_ready &&
                !atomic_load_explicit(&owner->app_ready, memory_order_acquire))
                fx_z63_port_request_late_app_ready(3u);
            fx_z63_menu_install(owner);
        }
        return fx_z63_page_original(group, id);
    }
    FxZ63PortState *owner = fx_z63_port_state();
    if (owner && !menu_state() &&
        (page == FENESTRA_PAGE || page == VIDEO_PAGE || page == MONITOR_PAGE ||
         page == H265_OPTION_PAGE || page == NRAW_OPTION_PAGE ||
         page == DESQ_OPTION_PAGE || page == VIDEO_FILE || page == VIDEO_TONE ||
         page == NLONR_OPTION_PAGE || page == VA_OPTION_PAGE ||
         page == BL_OPTION_PAGE || page == FRAME_PAGE_ID ||
         page == LUT_OPTION_PAGE || 0 ||
         page == LUT_SETTINGS_PAGE || 0 ||
         page == FX_Z63_AF_OVERLAY_PAGE ||
         page == FX_Z63_PHOTO_IMAGE_PAGE || page == FX_Z63_PHOTO_AREA_PAGE ||
         page == FX_Z63_PHOTO_TONE_PAGE || page == FX_Z63_PHOTO_SDR_PAGE ||
         page == 0x92u || page == 0x266u || page == 0x169u || page == 0x16au)) {
        fx_z63_menu_install(owner);
    }
    FxZ63Menu *state = menu_state();
    if (state) {
        if (page == FENESTRA_PAGE) return &state->menu.page;
        if (page == PHOTO_CATEGORY_PAGE) { sync_declared_pages(state); if (!state->photo_menu.descriptor.count) return 0; state->decl_active_category = 1u; return &state->photo_menu.page; }
        if (page == VIDEO_CATEGORY_PAGE) { sync_declared_pages(state); if (!state->video_category_menu.descriptor.count) return 0; state->decl_active_category = 2u; return &state->video_category_menu.page; }
        if (page == FOCUS_CATEGORY_PAGE) { sync_declared_pages(state); if (!state->focus_menu.descriptor.count) return 0; state->decl_active_category = 3u; return &state->focus_menu.page; }
        if (page == SYSTEM_CATEGORY_PAGE) { sync_declared_pages(state); if (!state->system_menu.descriptor.count) return 0; state->decl_active_category = 4u; return &state->system_menu.page; }
        if (page == MENU2_OWN_PAGE) {
            uint32_t plugin = state->owner->menu2.own_page_owner;
            state->decl_active_category = 0u;
            /* A plugin that vanished takes its page with it: stay on the
             * category page instead of showing a dead list. */
            if (!plugin || !build_own_page(state, plugin, MENU2_OWN_PAGE,
                                           CAT_SYSTEM_TITLE_TEXT, SYSTEM_CATEGORY_PAGE)) return 0;
            return &state->own_page_menu.page;
        }
        if (page == NRAW_OPTION_PAGE || page == H265_OPTION_PAGE) {
            uint32_t place = page == NRAW_OPTION_PAGE
                ? FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW
                : FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265;
            FxZ63Menu2Slot *slot = z63_menu2_place_slot(state->owner, place);
            if (!slot || !fx_z63_item51_master(&state->owner->item51)) return 0;
            FxZ63Menu2Text ids;
            z63_menu2_text_ids(slot, &ids);
            state->owner->menu2.own_page_owner = slot->owner;
            state->decl_active_category = 0u;
            if (!build_own_page(state, slot->owner, page, ids.title, VIDEO_PAGE)) return 0;
            return &state->own_page_menu.page;
        }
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
            fx_z63_item51_opengate_available(state->owner, menu_file_type()))
            return &state->frame_page;
        if (page == FX_Z63_PHOTO_SDR_PAGE)
            return 0;
        if (fx_z63_item51_master(&state->owner->item51)) {
            if (state->video_installed) {
#if defined(__aarch64__)
                if (video_custom_page(page, fx_z63_item51_master(&state->owner->item51),
                                      (int)state->video_ready, (int)state->video_fault,
                                      video_grades(owner), video_logs(owner),
                                      video_single_row(owner)))
                    return page == VIDEO_FILE ? &state->files.page : &state->tones.page;
#endif
                if (page == VIDEO_PAGE && state->video_feature_mask != 0u)
                    return &state->video_page;

                FxZ63VideoColorView color_view;
                int has_tone = z63_menu2_place_slot(state->owner,
                    FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) != 0;
                int has_assist = z63_menu2_place_slot(state->owner,
                    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST) != 0;
                if (has_tone || video_color_view_active(&color_view)) {
                    if (page == LUT_OPTION_PAGE) {
                        if (state->lut_scanned_log !=
                            lut_current_log(state->owner))
                            lut_list_refresh(state);
                        sync_lut_option_menu(state);
                        return &state->lut_menu.page;
                    }
                    if (page == LUT_SETTINGS_PAGE)
                        return &state->lut_settings_menu.page;
                }
                if (page == VA_OPTION_PAGE && has_assist && state->monitor_installed)
                    return &state->va_menu.page;
            }
            if (state->monitor_installed) {
                int has_mon_row = z63_menu2_place_slot(state->owner,
                    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW) != 0;
                if (page == MONITOR_PAGE &&
                    (state->monitor_feature_mask != 0u || (state->bl_installed && has_mon_row)))
                    return &state->monitor_page;
                if (page == BL_OPTION_PAGE && state->bl_installed && has_mon_row)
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
        FxNativePage *af_overlay =
            fx_z63_af_overlay_menu_project(state->owner, page);
        if (af_overlay) return af_overlay;
        if (page == FX_Z63_AF_OVERLAY_PAGE) return 0;
    }
    if (page == FX_Z63_AF_OVERLAY_PAGE)
        return 0;
    return fx_z63_page_original(group, id);
}

/* All Fenestra-added text IDs (>= stock text count) use fid 2 (ZH_CN), which
 * the C2.01 Port replaces with the MiSans HIF when master switch is on. */
int fx_z63_menu_font(int32_t language, int32_t id) {
    FxZ63PortState *owner = fx_z63_port_state();
    if (owner && id >= (int32_t)FENESTRA_TEXT &&
        atomic_load_explicit(&owner->font_active, memory_order_acquire))
        return (int)Z63_FONT_FID_ZH_CN;
    return fx_z63_font_original(language, id);
}

uint64_t fx_z63_menu_navigate(uint32_t page) {
    if (page == PRORES_OPTION_PAGE || page == LOG_OPTION_PAGE) return 0u;
#if defined(__aarch64__)
    FxZ63Menu *state = menu_state();
    /* Instant lookup from Port per-Log RAM cache; only enqueue/wait on cold miss. */
    if (state && page == LUT_OPTION_PAGE) {
        uint32_t cnt = 0u, list_seq = 0u;
        uint32_t want_log = lut_current_log(state->owner);
        uint32_t start_seq = z63_svc_video_color_lut_list_seq(want_log);
        int have_list = z63_svc_video_color_lut_list(want_log, &cnt, &list_seq, 0) &&
                        list_seq != 0u;
        if (!have_list) {
            lut_list_refresh(state);
            for (uint32_t i = 0u; i < 160u; ++i) {
                if (z63_svc_video_color_lut_list(want_log, &cnt, &list_seq, 0) &&
                    list_seq != start_seq)
                    break;
                if (fx_z63_item51_record_busy() ||
                    fx_card_boot_wait_ms(0, 5u) != FX_OK)
                    break;
            }
        }
        sync_lut_option_menu(state);
    }
    if (state && (page == PHOTO_CATEGORY_PAGE || page == VIDEO_CATEGORY_PAGE ||
                  page == FOCUS_CATEGORY_PAGE || page == SYSTEM_CATEGORY_PAGE)) {
        sync_declared_pages(state);
        uint32_t cnt = page == PHOTO_CATEGORY_PAGE ? state->photo_menu.descriptor.count
                     : page == VIDEO_CATEGORY_PAGE ? state->video_category_menu.descriptor.count
                     : page == FOCUS_CATEGORY_PAGE ? state->focus_menu.descriptor.count
                     : state->system_menu.descriptor.count;
        if (!cnt) return 0u;
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && page == FENESTRA_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && page == MENU2_OWN_PAGE) {
        uint32_t plugin = state->owner->menu2.own_page_owner;
        if (!plugin) return 0u;
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && (page == NRAW_OPTION_PAGE || page == H265_OPTION_PAGE)) {
        uint32_t place = page == NRAW_OPTION_PAGE
            ? FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW
            : FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265;
        if (!fx_z63_item51_master(&state->owner->item51) ||
            !z63_menu2_place_owner(state->owner, place))
            return 0u;
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && fx_z63_item51_master(&state->owner->item51)) {
        int enabled = 0;
        FxZ63VideoColorView color_view;
        int color_live = video_color_view_active(&color_view);
        if (state->video_installed) {
            int has_tone = z63_menu2_place_slot(state->owner,
                FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) != 0;
            enabled = (page == LUT_OPTION_PAGE || page == LUT_SETTINGS_PAGE) &&
                      (has_tone || color_live);
        }
        if (!enabled && state->monitor_installed) {
            int has_assist = z63_menu2_place_slot(state->owner,
                FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST) != 0;
            int has_mon_row = z63_menu2_place_slot(state->owner,
                FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW) != 0;
            enabled = (page == VA_OPTION_PAGE && has_assist) ||
                      (page == BL_OPTION_PAGE && state->bl_installed && has_mon_row);
        }
        if (enabled)
            return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && fx_z63_af_overlay_allowed_port(state->owner) &&
        page == FX_Z63_AF_OVERLAY_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && state->sound_installed &&
        fx_z63_wav_shutter_allowed(state->owner) &&
        page == WAV_OPTION_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (custom_option_page(page) || page == FX_Z63_PHOTO_SDR_PAGE ||
        page == WAV_OPTION_PAGE ||
        page == FX_Z63_AF_OVERLAY_PAGE ||
        page == PHOTO_CATEGORY_PAGE || page == VIDEO_CATEGORY_PAGE ||
        page == FOCUS_CATEGORY_PAGE || page == SYSTEM_CATEGORY_PAGE)
        return 0u;
#else
    if (page == FX_Z63_AF_OVERLAY_PAGE)
        return 0u;
#endif
    if (page == MENU2_OWN_PAGE)
        return 0u;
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

void fx_z63_menu_cat_stats(const FxZ63PortState *owner, uint32_t cat[4], uint32_t decl[4]) {
    if (cat) cat[0] = cat[1] = cat[2] = cat[3] = 0u;
    if (decl) decl[0] = decl[1] = decl[2] = decl[3] = 0u;
    (void)owner;
    FxZ63Menu *state = menu_state();
    if (!state) return;
    if (cat) {
        cat[0] = state->photo_menu.descriptor.count;
        cat[1] = state->video_category_menu.descriptor.count;
        cat[2] = state->focus_menu.descriptor.count;
        cat[3] = state->system_menu.descriptor.count;
    }
    if (decl) {
        for (uint32_t i = 0u; i < 4u; ++i)
            decl[i] = state->decl_cat_count[i];
    }
}
