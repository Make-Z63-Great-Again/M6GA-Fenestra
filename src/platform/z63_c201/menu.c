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
    const FxNativePage *stock_sound_page;
    const FxNativeDescriptor *stock_sound_descriptor;
    const FxNativeRow *stock_sound_rows;
    const uintptr_t *stock_sound_events;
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
    /* About page, allocated the first time the user opens it. */
    FxNativeMenu *_Atomic about;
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

/* Read-only "the stock menu system is up" probe for the Port-judged
 * APP_READY. Mirrors the checks fx_z63_menu_install makes before it
 * publishes, plus the font/attribute roots that the text bank needs, so
 * APP_READY is not raised on a camera whose Setup page, descriptor or text
 * roots are still being initialised. Never writes; false means "not yet". */
int fx_z63_stock_menu_ready(void) {
    FxNativePage *page = setup();
    uintptr_t stock_addr = stock_descriptor_addr();
    if ((page->identity >> 16) != SETUP_PAGE ||
        atomic_load_explicit(descriptor(), memory_order_acquire) != stock_addr)
        return 0;
    if (!stock_descriptor_valid((const FxNativeDescriptor *)stock_addr)) return 0;
    const uint8_t *fonts = (const uint8_t *)atomic_load_explicit(font_root_slot(), memory_order_acquire);
    const uintptr_t *attributes = (const uintptr_t *)atomic_load_explicit(attribute_root_slot(), memory_order_acquire);
    if (!fonts || !attributes) return 0;
    for (uint32_t language = 0u; language < 29u; ++language)
        if (!attributes[language]) return 0;
    return 1;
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

static int video_grades(FxZ63PortState *owner) {
    (void)owner;
    return 0;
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
    int logs = video_logs(s->owner), grades = video_grades(s->owner);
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
    int applied = video_pair(key, type, tone);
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
            entry->desc.id_code != Z63_FEATURE_DEBUG_BRIDGE &&
            entry->desc.id_code != Z63_FEATURE_SAFE_FORMAT &&
            (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) == 0u)
            (void)z63_svc_gate_set(state->owner, entry->desc.id_code, 1);
    }
    return 1u;
}

static uint32_t restore_factory(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    (void)z63_svc_gate_restore_factory(state->owner);
    return 1u;
}

static uint32_t cycle_thermal_policy(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner ||
        !fx_z63_item51_master(&state->owner->item51))
        return 0u;
    uint32_t current = FX_Z63_THERMAL_POLICY_STOCK;
    if (z63_svc_gate_get(state->owner, Z63_FEATURE_THERMAL_STOP))
        current = fx_z63_item51_thermal_policy(state->owner);
    uint32_t next = (current + 1u) % FX_Z63_THERMAL_POLICY_COUNT;
    if (z63_svc_gate_set(state->owner, Z63_FEATURE_THERMAL_STOP,
                         next != FX_Z63_THERMAL_POLICY_STOCK) != Z63_GATE_OK)
        return 0u;
    return fx_z63_item51_set_thermal_policy(state->owner, next) ? 1u : 0u;
}

static uint32_t toggle_feature_code(FxZ63PortState *owner, uint32_t id_code) {
    if (!owner) return 0u;
    int on = z63_svc_gate_get(owner, id_code);
    return z63_svc_gate_set(owner, id_code, on ? 0 : 1) == Z63_GATE_OK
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
FEATURE_TOGGLE(toggle_zh_font, Z63_FEATURE_ZH_FONT)
FEATURE_TOGGLE(toggle_raw_precapture, Z63_FEATURE_RAW_PRECAPTURE)
FEATURE_TOGGLE(toggle_wav_shutter, Z63_FEATURE_WAV_SHUTTER)
FEATURE_TOGGLE(toggle_nlog_nr, Z63_FEATURE_NLOG_NR)
FEATURE_TOGGLE(toggle_log_type, Z63_FEATURE_LOG_TYPE)
FEATURE_TOGGLE(toggle_view_assist, Z63_FEATURE_VIEW_ASSIST)
FEATURE_TOGGLE(toggle_desqueeze, Z63_FEATURE_DESQUEEZE)
FEATURE_TOGGLE(toggle_af_overlay, Z63_FEATURE_AF_SUBJECT_OVERLAY)
FEATURE_TOGGLE(toggle_pixel_shift, Z63_FEATURE_PIXEL_SHIFT)
FEATURE_TOGGLE(toggle_photo_tools, Z63_FEATURE_PHOTO_TOOLS)
FEATURE_TOGGLE(toggle_3d_lut, Z63_FEATURE_3D_LUT)
FEATURE_TOGGLE(toggle_blacklevel, Z63_FEATURE_BLACKLEVEL)
FEATURE_TOGGLE(toggle_thermal_stop, Z63_FEATURE_THERMAL_STOP)
FEATURE_TOGGLE(toggle_photo_enhance, Z63_FEATURE_PHOTO_ENHANCE)
FEATURE_TOGGLE(toggle_safe_format, Z63_FEATURE_SAFE_FORMAT)

/* One explicit menu consent opens both the PTP bridge and A:\FENESTRA card
 * writes; turning it off revokes both. A half-enabled state is normalized. */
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

static uint32_t toggle_dehaze(void *context)
{
    (void)context;
    return fx_z63_dehaze_request_toggle() ? 1u : 0u;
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
    case Z63_FEATURE_ZH_FONT: return (uintptr_t)toggle_zh_font;
    case Z63_FEATURE_RAW_PRECAPTURE: return (uintptr_t)toggle_raw_precapture;
    case Z63_FEATURE_WAV_SHUTTER: return (uintptr_t)toggle_wav_shutter;
    case Z63_FEATURE_NLOG_NR: return (uintptr_t)toggle_nlog_nr;
    case Z63_FEATURE_LOG_TYPE: return (uintptr_t)toggle_log_type;
    case Z63_FEATURE_VIEW_ASSIST: return (uintptr_t)toggle_view_assist;
    case Z63_FEATURE_DESQUEEZE: return (uintptr_t)toggle_desqueeze;
    case Z63_FEATURE_DEBUG_BRIDGE: return (uintptr_t)toggle_developer_mode;
    case Z63_FEATURE_CARD_WRITE: return (uintptr_t)toggle_developer_mode;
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
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        FxZ63NativeExtRow *slot = &state->owner->ext_rows[i];
        slot->setup_bound = 0u;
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

static int build_category_menu(FxZ63Menu *state, FxNativeMenu *menu,
                               uint32_t page_id, uint32_t title_text,
                               uint32_t category,
                               const uintptr_t callbacks[5]) {
    if (!state || !menu || !state->owner || !callbacks) return 0;
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t help[FX_NATIVE_ROWS];
    const z63_extension_gate_t *gate = &state->owner->fenestra_adapter.gate;
    uint32_t count = 0u;
    for (uint32_t i = 0u; i < gate->count && i < Z63_GATE_MAX_FEATURES; ++i) {
        const z63_extension_entry_t *entry = &gate->entries[i];
        if (!entry->registered || entry->desc.category != category ||
            (entry->desc.flags & Z63_EXT_FLAG_HIDDEN) != 0u)
            continue;
        if (!fx_z63_menu_feature_has_category_row(entry->desc.id_code))
            continue;
        uintptr_t action = feature_toggle_action(entry->desc.id_code);
        if (!action) continue;
        /* Stop if the category page is completely full. */
        if (count >= FX_NATIVE_ROWS) return 0;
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
    /* Plugin rows follow the Port rows, sorted by their declared order. */
    FxZ63Menu2Slot *declared[Z63_MENU2_ROWS];
    uint32_t declared_count = z63_menu2_category(state->owner, category, declared,
                                                 FX_NATIVE_ROWS - count < Z63_MENU2_ROWS
                                                     ? FX_NATIVE_ROWS - count : Z63_MENU2_ROWS);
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

static int install_wav_menu(FxZ63Menu *state, const FxNativePage *sound,
    const FxNativeDescriptor *desc, const FxNativeRow *stock_rows,
    const uintptr_t *stock_events);
static void menu_note_subfail(FxZ63PortState *owner, uint32_t bit);

static int sync_layouts(FxZ63Menu *state) {
    if (!state || !state->owner)
        return 0;
    if (!state->sound_installed && state->stock_sound_rows &&
        fx_z63_wav_shutter_config_state.sound_id) {
        if (!install_wav_menu(state, state->stock_sound_page,
                              state->stock_sound_descriptor,
                              state->stock_sound_rows,
                              state->stock_sound_events)) {
            menu_note_subfail(state->owner, FX_Z63_MENU_SUB_WAV);
        }
    }
    uint32_t feature_mask = 0u;
    FxZ63Menu2Slot *nraw_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW);
    FxZ63Menu2Slot *h265_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265);
    if (nraw_slot)
        feature_mask |= FX_Z63_VIDEO_FEATURE_NRAW;
    if (h265_slot)
        feature_mask |= FX_Z63_VIDEO_FEATURE_H265;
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
                              (enable_lut ? UINT32_C(0x400) : 0u) |
                              (nraw_slot ? ((nraw_slot->text_slot + 1u) << 12) : 0u) |
                              (h265_slot ? ((h265_slot->text_slot + 1u) << 18) : 0u);
    if (state->layout_mask == combined)
        return 1;
    if (state->video_installed && state->stock_video_rows && state->stock_video_events) {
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
    uint32_t log = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(owner, &log);
    return log < FX_Z63_LOG_COUNT ? log : FX_Z63_LOG_NLOG;
}

/* An empty folder is a finished scan too: without that the page getter would
 * read the card again on every call. */
static void lut_list_refresh(FxZ63Menu *state) {
    const uint32_t log = lut_current_log(state->owner);
    if (fx_z63_lut3d_scan(state->owner) >= 0)
        state->lut_scanned_log = log;
}

/* About page (page 0x7002). Plain information rows in the stock list style:
 * the label carries the fact and the help line under the list explains it, so
 * no new drawing path is needed. Built on first use to keep the boot-time menu
 * allocation unchanged. */
static FxNativePage *about_page(FxZ63Menu *state) {
    FxNativeMenu *menu = atomic_load_explicit(&state->about, memory_order_acquire);
    if (menu) return &menu->page;
    if (!state->donor_row) return 0;
    FxNativeEntry entries[ABOUT_ROWS];
    for (uint32_t i = 0u; i < ABOUT_ROWS; ++i)
        entries[i] = (FxNativeEntry){ABOUT_ROW_TEXT + i * 2u, ABOUT_ROW_ID + i,
                                     0u, 0u, (uintptr_t)handled, ABOUT_PAGE};
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    const FxNativeMenuProfile profile = {
        setup(), state->donor_row, state->navigation, state->nav_terminal,
        0x2abu, {state->select_events[0], state->select_events[1],
                 state->select_events[2], state->select_events[3]},
        0x712u, FENESTRA_PAGE,
    };
    menu = fx_card_boot_allocate(0, (uint32_t)sizeof(*menu));
    if (!menu) return 0;
    memset(menu, 0, sizeof(*menu));
    if (fx_native_menu_build(menu, &profile, ABOUT_PAGE, ABOUT_TEXT, entries,
                             ABOUT_ROWS, callbacks) != FX_OK) {
        fx_card_boot_release(0, menu);
        return 0;
    }
    for (uint32_t i = 0u; i < ABOUT_ROWS; ++i)
        menu->rows[i].word[1] = ABOUT_ROW_TEXT + i * 2u + 1u;
    FxNativeMenu *expected = 0;
    if (!atomic_compare_exchange_strong_explicit(&state->about, &expected, menu,
            memory_order_acq_rel, memory_order_acquire)) {
        fx_card_boot_release(0, menu);
        menu = expected;
    }
    return &menu->page;
}

/* One install at a time: the settings worker and the Setup page getter can
 * race before owner->menu is published. The full text bank is built once
 * inside this section (no dynamic text_ensure table), so the lock also
 * protects the shared menu state and font-root publication/rollback. */
static _Atomic uint32_t s_menu_install_lock;
static int menu_install_begin(FxZ63PortState *owner) {
    if (!owner || atomic_load_explicit(&owner->menu, memory_order_acquire))
        return 0;
    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(&s_menu_install_lock, &expected, 1u,
            memory_order_acq_rel, memory_order_acquire))
        return 0;
    if (atomic_load_explicit(&owner->menu, memory_order_acquire)) {
        atomic_store_explicit(&s_menu_install_lock, 0u, memory_order_release);
        return 0;
    }
    return 1;
}
static void menu_install_end(void) {
    atomic_store_explicit(&s_menu_install_lock, 0u, memory_order_release);
}

void fx_z63_menu_install(FxZ63PortState *owner) {
    if (!menu_install_begin(owner))
        return;
    atomic_store_explicit(&owner->menu_install_subfail, 0u, memory_order_release);
    FxNativePage *page = setup();
    uintptr_t stock_addr = stock_descriptor_addr();
    if ((page->identity >> 16) != SETUP_PAGE ||
        atomic_load_explicit(descriptor(), memory_order_acquire) != stock_addr) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_SETUP_PAGE);
        menu_install_end();
        return;
    }
    const FxNativeDescriptor *stock = (const FxNativeDescriptor *)stock_addr;
    if (!stock_descriptor_valid(stock)) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_SETUP_DESC);
        menu_install_end();
        return;
    }
    const FxNativeRow *rows = (const FxNativeRow *)stock->rows;
    const FxNativeEvent *navigation = stock_navigation();
    if (rows[DONOR_ROW].word[0] != 912u || navigation[55].event != 0x3f2u) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_DONOR_ROW);
        menu_install_end();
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
        menu_install_end();
        return;
    }

    int used_reserved = owner->menu_reserved != 0;
    FxZ63Menu *state = used_reserved
        ? (FxZ63Menu *)owner->menu_reserved
        : fx_card_boot_allocate(0, (uint32_t)sizeof(*state));
    if (!state) {
        menu_note_reason(owner, FX_Z63_MENU_ERR_ALLOC);
        menu_install_end();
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
        {ABOUT_TEXT, ABOUT_ENTRY_ROW_ID, 1u, 0u, (uintptr_t)handled, ABOUT_PAGE},
    };
    static const uint16_t main_help[9u] = {
        MAIN_HELP_TEXT_BASE, MAIN_HELP_TEXT_BASE + 7u,
        MAIN_HELP_TEXT_BASE + 1u, MAIN_HELP_TEXT_BASE + 3u,
        MAIN_HELP_TEXT_BASE + 4u, MAIN_HELP_TEXT_BASE + 5u,
        MAIN_HELP_TEXT_BASE + 6u, MAIN_HELP_TEXT_BASE + 9u,
        ABOUT_HELP_TEXT,
    };
    if (fx_native_menu_build(&state->menu, &main_profile, FENESTRA_PAGE, FENESTRA_TEXT,
                             main_entries, (uint32_t)(sizeof(main_entries) / sizeof(*main_entries)), callbacks) != FX_OK ||
        fx_native_menu_link(state->entry, state->navigation, main_profile.terminal, main_profile.select_events,
                            (uintptr_t)handled, FENESTRA_PAGE) != FX_OK) {
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_MAIN_BUILD);
        menu_install_end();
        return;
    }
    for (uint32_t i = 0u; i < 9u; ++i)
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
        menu_install_end();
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
                state->files.rows[13].word[0] = R3D_FILE_TEXT;
                video_build(&state->tones, tn, (uintptr_t)video_tone_entry, (uintptr_t)video_pick, LOG_OPT_TEXT);
                state->files.callbacks[4] = (uintptr_t)video_file_refresh;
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
        state->stock_sound_page = sound;
        state->stock_sound_descriptor = sound_descriptor;
        state->stock_sound_rows = sound_rows;
        state->stock_sound_events = sound_events;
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
        menu_install_end();
        return;
    }
    uintptr_t empty = 0u;
    if (fx_card_port_boot_aborted() || !atomic_compare_exchange_strong(&owner->menu, &empty, (uintptr_t)state)) {
        fx_card_boot_release(0, bank);
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_PUBLISH_MENU);
        menu_install_end();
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
        menu_install_end();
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
                menu_install_end();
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
    menu_install_end();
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
        if (page == ABOUT_PAGE) return about_page(state);
        if (page == PHOTO_CATEGORY_PAGE) { sync_declared_pages(state); state->decl_active_category = 1u; return &state->photo_menu.page; }
        if (page == VIDEO_CATEGORY_PAGE) { sync_declared_pages(state); state->decl_active_category = 2u; return &state->video_category_menu.page; }
        if (page == FOCUS_CATEGORY_PAGE) { sync_declared_pages(state); state->decl_active_category = 3u; return &state->focus_menu.page; }
        if (page == SYSTEM_CATEGORY_PAGE) { sync_declared_pages(state); state->decl_active_category = 4u; return &state->system_menu.page; }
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
                                      video_r3d(owner)))
                    return page == VIDEO_FILE ? &state->files.page : &state->tones.page;
#endif
                if (page == VIDEO_PAGE && state->video_feature_mask != 0u)
                    return &state->video_page;

                if (page == NLONR_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "item51.nlog_nr"))
                    return &state->nlonr_menu.page;
                if (page == LUT_OPTION_PAGE &&
                    fx_z63_fenestra_feature_allowed(state->owner, "item51.custom_lut")) {
                    if (state->lut_scanned_log != lut_current_log(state->owner))
                        lut_list_refresh(state);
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
    if (state && state->owner) fx_z63_note_activity(state->owner, FX_Z63_ACT_MENU);
    /* This runs on the UI thread and a scan reads the card, so only the pages
     * that show the LUT list pay for it. */
    if (state && (page == LUT_OPTION_PAGE || page == LUT_SETTINGS_PAGE))
        lut_list_refresh(state);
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
                  page == SYSTEM_CATEGORY_PAGE))
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && page == ABOUT_PAGE)
        return about_page(state)
            ? ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page) : 0u;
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
        if (state->video_installed) {
            enabled =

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
