/* Setup page, Fenestra gate control page, and Item 51 native video menus for C2.01. */
#include "hot_load.h"
#include "fenestra_memory.h"
#include "fenestra_native_font.h"
#include "fenestra_native_menu.h"
#include <stddef.h>
#include "fenestra_gate.h"
#include "port.h"
#include "menu_layout.h"
#include "nraw.h"
#include "item51_runtime.h"
#include "log_interlock.h"
#include "nlog_nr_runtime.h"
#include "view_assist_runtime.h"
#include "imenu.h"
#include "z63_feature_catalog.h"
#include "zh_font_loader.h"
#include "save_diag.h"
#include "sdk_services/z63_dehaze.h"
#include "sdk_services/z63_gate.h"
#include "sdk_services/z63_menu_internal.h"
#include "sdk_services/z63_menu_declare.h"
#include "sdk_services/z63_video_color.h"
#include "../../card_boot_native.h"
#include "fenestra_weak.h"

extern const FxZ63SaveDiag *fx_z63_fenestra_gate_save_diag(void);

#define SETUP_ADDRESS UINT64_C(0xa02912e10)
#define SETUP_DESCRIPTOR UINT64_C(0xa028d5590)
#define VIDEO_PAGE_ADDRESS UINT64_C(0xa02908f10)
#define VIDEO_DESCRIPTOR UINT64_C(0xa028cae10)
#define VIDEO_CALLBACKS UINT64_C(0xa028f55e0)
#define SOUND_PAGE_ID 0x2efu
#define SOUND_STOCK_ROWS 6u
#define SOUND_ROWS 7u
#define SOUND_DESCRIPTOR UINT64_C(0xa028d68a0)
#define MONITOR_PAGE_ADDRESS UINT64_C(0xa0290c270)
#define MONITOR_DESCRIPTOR UINT64_C(0xa028c1f40)
#define MONITOR_HEADER UINT64_C(0x43b48558)
#define MONITOR_ROWS_ADDRESS UINT64_C(0x43b486f0)
#define MONITOR_EVENTS_ADDRESS UINT64_C(0x43b497a0)
#define MONITOR_CALLBACKS UINT64_C(0xa028f6cb0)
#define MONITOR_ROW29_EVENTS UINT64_C(0x43b827e8)
#define FONT_ROOT UINT64_C(0xa0305f980)
#define ATTRIBUTE_ROOT UINT64_C(0xa0305f990)
#define NRAW_FILE_TYPE_ADDRESS UINT64_C(0xa03f0eee0)
#define MENU2_OPT_PAGE 0x700Du
#define MENU2_OWN_PAGE 0x701du
#define ATTACH_SPEC_COUNT 4u
#define ATTACH_MAX_ROWS 8u
#define ATTACH_MAX_OPS 4u
#define MENU_PAGE_OVERRIDE_CAP 4u

typedef struct {
    uint32_t place;
    uint32_t page_id;
    uint32_t sig;
    uint32_t op_count;
    uint32_t op_row_ids[ATTACH_MAX_OPS];
    uint32_t op_row_pos[ATTACH_MAX_OPS];
    FxZ63Menu2Slot *op_slots[ATTACH_MAX_OPS];
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[ATTACH_MAX_ROWS];
    uintptr_t events[ATTACH_MAX_ROWS];
    FxNativeEvent handlers[ATTACH_MAX_OPS][FX_Z63_MENU_HANDLER_EVENTS];
} FxZ63AttachedPage;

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
    FxNativeEvent mon_row_handlers[BL_EVENT_COUNT];
    FxNativeMenu native_opt_menu;
    uint32_t native_opt_place, native_opt_page_id, native_opt_parent;
    uint32_t native_opt_count;
    FxNativeMenu photo_menu, video_category_menu, focus_menu, system_menu;
    uint32_t video_installed, monitor_installed;
    uint32_t video_feature_mask, monitor_feature_mask;
    uint32_t layout_mask, video_row_count;
    _Atomic uint32_t ready;
    FxNativePage sound_page;
    FxNativeDescriptor sound_descriptor;
    FxNativeRow sound_rows[SOUND_ROWS];
    uintptr_t sound_events[SOUND_ROWS];
    FxNativeEvent sound_row_handlers[FX_NATIVE_EVENTS];
    const FxNativePage *stock_sound_page;
    const FxNativeDescriptor *stock_sound_descriptor;
    const FxNativeRow *stock_sound_rows;
    const uintptr_t *stock_sound_events;
    uint32_t sound_installed;
    uint32_t sound_active;
    uint32_t sound_title;
    uint64_t sound_next;
    VideoList files, tones;
    uint32_t video_ready, video_fault;
    /* Generic lazy stock-page attachment buffers (allocated only when a
     * plugin declares rows for that stock page). */
    FxZ63AttachedPage *attached_pages[ATTACH_SPEC_COUNT];
    uint32_t active_attach_idx;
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
    FxNativeMenu own_page_menu, list_page_menu;
    FxZ63Menu2Slot *decl_own[Z63_MENU2_ROWS];
    uint32_t decl_own_count, decl_own_built, decl_dirty;
    uint32_t decl_own_owner, decl_own_page_id, decl_own_parent, decl_own_title;
    uint64_t decl_own_sig;
    uint64_t decl_signature;
    /* Generic dynamic list page state (FX_Z63_MENU2_CONTROL_LIST). */
    FxZ63Menu2Slot *decl_list_slot;
    uint32_t decl_list_page, decl_list_pages, decl_list_start, decl_list_visible;
    uint32_t decl_list_parent;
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
static int video_color_view_copy(FxZ63VideoColorView *view) {
    if (!view || !z63_svc_video_color_ui_view(view) || view->sequence == 0u) {
        if (view)
            memset(view, 0, sizeof(*view));
        return 0;
    }
    return 1;
}
#endif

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
FX_WEAK_DECL(const FxNativePage *, fx_test_z63_video_page, (void));
FX_WEAK_DECL(const FxNativeDescriptor *, fx_test_z63_video_descriptor, (void));
FX_WEAK_DECL(const FxNativePage *, fx_test_z63_monitor_page, (void));
FX_WEAK_DECL(const FxNativeDescriptor *, fx_test_z63_monitor_descriptor, (void));
FX_WEAK_DECL(const FxNativeEvent *, fx_test_z63_monitor_row29_events, (void));
FX_WEAK_DECL(const FxNativePage *, fx_test_z63_sound_page, (void));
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
uint32_t fx_z63_stock_menu_ready_mask(void) {
    uint32_t mask = 0u;
    FxNativePage *page = setup();
    uintptr_t stock_addr = stock_descriptor_addr();
    if ((page->identity >> 16) == SETUP_PAGE) mask |= 1u << 0;
    if (atomic_load_explicit(descriptor(), memory_order_acquire) == stock_addr) mask |= 1u << 1;
    if (stock_descriptor_valid((const FxNativeDescriptor *)stock_addr)) mask |= 1u << 2;
    const uint8_t *fonts = (const uint8_t *)atomic_load_explicit(font_root_slot(), memory_order_acquire);
    const uintptr_t *attributes = (const uintptr_t *)atomic_load_explicit(attribute_root_slot(), memory_order_acquire);
    if (fonts) mask |= 1u << 3;
    if (attributes) {
        mask |= 1u << 4;
        uint32_t all = 1u;
        for (uint32_t language = 0u; language < 29u; ++language)
            if (!attributes[language]) { all = 0u; break; }
        if (all) mask |= 1u << 5;
    }
    return mask;
}

int fx_z63_stock_menu_ready(void) {
    return (fx_z63_stock_menu_ready_mask() & 0x3fu) == 0x3fu;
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

static FxZ63Menu2Slot *video_file_single_slot_at(FxZ63PortState *owner, uint32_t index) {
    if (!owner) return 0;
    FxZ63Menu2Slot *rows[4] = {0};
    uint32_t n = z63_menu2_place_rows(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE, rows, 4u);
    uint32_t seen = 0u;
    for (uint32_t i = 0u; i < n; ++i) {
        if (rows[i]->control == FX_Z63_MENU2_CONTROL_CHOICE && rows[i]->option_count >= 2u)
            continue;
        if (seen == index)
            return rows[i];
        ++seen;
    }
    return 0;
}

static FxZ63Menu2Slot *video_file_single_slot(FxZ63PortState *owner) {
    return video_file_single_slot_at(owner, 0u);
}

static FxZ63Menu2Slot *video_tone_slot(FxZ63PortState *owner) {
    return owner ? z63_menu2_place_slot(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE) : 0;
}

static int video_grades(FxZ63PortState *owner) {
    FxZ63Menu2Slot *slot = video_file_choice_slot(owner);
    if (!slot || !slot->enabled) return 0;
    return z63_menu2_place_available(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                     FX_Z63_MENU2_CONTROL_CHOICE);
}

static uint32_t video_grade_shown(FxZ63PortState *owner, const FxZ63Menu2Slot *slot) {
    uint32_t fallback = (slot && slot->value < slot->option_count) ? slot->value : 0u;
    return z63_menu2_place_current(owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                   FX_Z63_MENU2_CONTROL_CHOICE, fallback);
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
        slot = (id == FILE_SINGLE_ID) ? video_file_single_slot_at(s->owner, 0u)
             : (id == FILE_SINGLE_ID2) ? video_file_single_slot_at(s->owner, 1u)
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
    FxZ63Menu2Slot *single = video_file_single_slot_at(s->owner, 0u);
    if (single) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(single, &ids);
        s->files.rows[13u].word[0] = ids.title;
    }
    FxZ63Menu2Slot *single2 = video_file_single_slot_at(s->owner, 1u);
    if (single2) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(single2, &ids);
        s->files.rows[14u].word[0] = ids.title;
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
        int single = video_file_single_slot_at(s->owner, 0u) != 0;
        int single2 = video_file_single_slot_at(s->owner, 1u) != 0;
        for (unsigned i = 4u; i <= 6u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, !grades);
        fx_z63_bl_stock_row_state((uintptr_t)p, 13u, !single);
        fx_z63_bl_stock_row_state((uintptr_t)p, 14u, !single2);
        if (grades && menu_file_type() == 4u) {
            FxZ63Menu2Slot *choice = video_file_choice_slot(s->owner);
            uint32_t grade = video_grade_shown(s->owner, choice);
            if (choice && grade && grade < choice->option_count && grade <= 3u) {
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
            FxResult changed = (uint32_t)grade == prior ? FX_OK :
                z63_menu2_place_apply(s->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                      FX_Z63_MENU2_CONTROL_CHOICE, (uint32_t)grade);
            if (changed != FX_OK) {
                /* Busy means nothing was written: the next press may try again. */
                if (changed != FX_BUSY) s->video_fault = 1u;
                return;
            }
            if ((uint32_t)grade < slot->option_count)
                (void)z63_menu2_select_value(slot, (uint32_t)grade);
        }
    }
    VIDEO_FN(0x403c2c5cu, void (*)(FxNativePage **))(nav);
}

static void video_file_toggle_pick(FxNativePage **nav) {
    FxZ63Menu *s = menu_state();
    if (!s || !nav || *nav != &s->files.page || s->video_fault ||
        !fx_z63_item51_master(&s->owner->item51) ||
        atomic_load(&s->owner->record.requested) ||
        atomic_load(&s->owner->record.bound) || fx_z63_item51_record_busy())
        return;
    FxZ63Menu2Slot *slot = video_file_single_slot_at(s->owner, 1u);
    if (!slot || slot->control != FX_Z63_MENU2_CONTROL_TOGGLE) return;
    (void)z63_menu2_select(slot);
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
FX_WEAK_DECL(const FxZ63LogDisplayConfig *, z63_svc_video_color_log_display_config, (uint32_t *generation));

/* Wait briefly for the worker to publish the selected curve and HUD badge
 * before returning to Live View, so the first preview transition shows the
 * new state without requiring a second MENU enter/exit cycle. */
static void video_wait_display_sync(uint32_t start_gen, uint32_t want) {
    if (!FX_WEAK_HOOK_PRESENT(z63_svc_video_color_log_display_config))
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
        if (!single) return;
        if (z63_menu2_place_apply(s->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                  FX_Z63_MENU2_CONTROL_TOGGLE, 1u) != FX_OK)
            return;
        (void)z63_menu2_select_value(single, 1u);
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
    if (log != 0u && (!tslot || log >= tslot->option_count || fx_z63_item51_record_busy()))
        return;
    /* File type, quality and tone first: the Log plugin works on the file type
     * it finds and never changes it. */
    int grade = video_grade(parent);
    FxZ63Menu2Slot *grade_slot = grade >= 0 ? video_file_choice_slot(s->owner) : 0;
    int applied = 1;
    int graded = 0;
    if (grade >= 0 && grades && grade_slot) {
        FxResult changed = z63_menu2_place_apply(
            s->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
            FX_Z63_MENU2_CONTROL_CHOICE, (uint32_t)grade);
        if (changed == FX_BUSY) return; /* nothing written yet */
        graded = changed == FX_OK;
        if (graded && (uint32_t)grade < grade_slot->option_count)
            (void)z63_menu2_select_value(grade_slot, (uint32_t)grade);
        if (!graded) {
            applied = 0;
            s->video_fault = 1u;
        }
    }
    if (applied && (prior != type || before != tone || !tslot))
        applied = video_pair(key, type, tone);
    if (!applied) {
        if (graded) {
            z63_menu2_place_revert(s->owner, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                   FX_Z63_MENU2_CONTROL_CHOICE);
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
    if (log != 0u) {
        /* Route Right press on 0x117 to the declaring plugin's own page if it
         * registered any FX_Z63_MENU_PLACE_OWN_PAGE rows. */
        FxZ63Menu2Slot *own_rows[1];
        if (z63_menu2_own_page(s->owner, tslot->owner, own_rows, 1u) > 0u) {
            s->owner->menu2.own_page_owner = tslot->owner;
            FxZ63Menu2Text ids = {0};
            z63_menu2_text_ids(tslot, &ids);
            s->decl_own_parent = VIDEO_TONE;
            s->decl_own_title = ids.title;
        }
#if defined(__aarch64__)
        uint32_t start_gen = 0u;
        if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_log_display_config))
            (void)z63_svc_video_color_log_display_config(&start_gen);
#endif
        /* Single authoritative menu2 event (coalesced in z63_menu2_select_value);
         * avoid dual-enqueueing UI_SELECT_LOG which could race across poll cadences. */
        if (z63_menu2_select_value(tslot, log)) {
#if defined(__aarch64__)
            video_wait_display_sync(start_gen, log);
#endif
        }
        return;
    }
    if (tslot) {
        FxZ63Menu2Slot *own_rows[1];
        if (tone == 2u && z63_menu2_own_page(s->owner, tslot->owner, own_rows, 1u) > 0u) {
            s->owner->menu2.own_page_owner = tslot->owner;
            FxZ63Menu2Text ids = {0};
            z63_menu2_text_ids(tslot, &ids);
            s->decl_own_parent = VIDEO_TONE;
            s->decl_own_title = ids.title;
        }
        if (tone == 2u) {
#if defined(__aarch64__)
            uint32_t start_gen = 0u;
            if (FX_WEAK_HOOK_PRESENT(z63_svc_video_color_log_display_config))
                (void)z63_svc_video_color_log_display_config(&start_gen);
#endif
            if (z63_menu2_select_value(tslot, 0u)) {
#if defined(__aarch64__)
                video_wait_display_sync(start_gen, 0u);
#endif
            }
            return;
        }
        /* Switching to stock SDR/Vivid: update displayed value directly without
         * queueing a conflicting menu2 choice event. */
        tslot->value = 0u;
        (void)z63_svc_video_color_ui_command(FX_Z63_VIDEO_COLOR_UI_STOCK, tone);
        return;
    }
}

static uint64_t video_file_refresh(FxNativePage *p) {
    uint64_t r = VIDEO_FN(0x40590218u, uint64_t (*)(FxNativePage *))(p);
    FxZ63Menu *s = menu_state();
    if (!s || !s->owner || p != &s->files.page) return r;
    video_sync_file_texts(s);
    {
        int grades = video_grades(s->owner);
        int single = video_file_single_slot_at(s->owner, 0u) != 0;
        int single2 = video_file_single_slot_at(s->owner, 1u) != 0;
        for (unsigned i = 4u; i <= 6u; i++)
            fx_z63_bl_stock_row_state((uintptr_t)p, i, !grades);
        fx_z63_bl_stock_row_state((uintptr_t)p, 13u, !single);
        fx_z63_bl_stock_row_state((uintptr_t)p, 14u, !single2);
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

/* Generic stock-page override registry. */
typedef struct {
    _Atomic uint32_t page_id;
    _Atomic(FxZ63PageOverrideFn) fn;
} FxZ63PageOverride;
static FxZ63PageOverride s_page_overrides[MENU_PAGE_OVERRIDE_CAP];

int fx_z63_menu_register_page_override(uint32_t page_id, FxZ63PageOverrideFn fn) {
    if (!page_id) return 0;
    for (uint32_t i = 0u; i < MENU_PAGE_OVERRIDE_CAP; ++i) {
        if (atomic_load_explicit(&s_page_overrides[i].page_id, memory_order_acquire) == page_id) {
            atomic_store_explicit(&s_page_overrides[i].fn, fn, memory_order_release);
            if (!fn)
                atomic_store_explicit(&s_page_overrides[i].page_id, 0u, memory_order_release);
            return 1;
        }
    }
    if (!fn) return 1;
    for (uint32_t i = 0u; i < MENU_PAGE_OVERRIDE_CAP; ++i) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(
                &s_page_overrides[i].page_id, &expected, page_id,
                memory_order_acq_rel, memory_order_acquire)) {
            atomic_store_explicit(&s_page_overrides[i].fn, fn, memory_order_release);
            return 1;
        }
    }
    return 0;
}

static FxZ63PageOverrideFn find_page_override(uint32_t page_id) {
    for (uint32_t i = 0u; i < MENU_PAGE_OVERRIDE_CAP; ++i) {
        if (atomic_load_explicit(&s_page_overrides[i].page_id, memory_order_acquire) == page_id)
            return atomic_load_explicit(&s_page_overrides[i].fn, memory_order_acquire);
    }
    return 0;
}

/* Generic stock-page row/subpage attachment points driven solely by
 * z63.menu v2 declarations. Zero feature names or dedicated pages live here. */
typedef struct {
    uint32_t place;
    uint32_t page_id;
    uint32_t identity;
    uint64_t stock_desc;
    uint64_t stock_cbs;
    uint32_t desc_flags;
    uint32_t stock_count;
    uint32_t donor_index;
    uint32_t op_index;
    uint32_t replace;
} FxZ63AttachSpec;

static const FxZ63AttachSpec k_attach_specs[ATTACH_SPEC_COUNT] = {
    {FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE, 0x2bu, 0x002b0002u,
     UINT64_C(0xa028d8560), UINT64_C(0xa028f3808), UINT32_C(0x80001000), 2u, 1u, 2u, 0u},
    {FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA, 0x2cu, 0x002c0002u,
     UINT64_C(0xa028d85b0), UINT64_C(0xa028f3830), UINT32_C(0x80001008), 5u, 4u, 5u, 0u},
    {FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE, 0x2du, 0x002d0002u,
     UINT64_C(0xa028d8600), UINT64_C(0xa028f36f0), UINT32_C(0x80001008), 2u, 0u, 0u, 1u},
    {FX_Z63_MENU_PLACE_NATIVE_AF_ROW, 0x92u, 0x00920002u,
     UINT64_C(0xa028da590), UINT64_C(0xa028f45a0), UINT32_C(0x80001000), 7u, 1u, 7u, 0u},
};

static int find_attach_spec(uint32_t page_id) {
    for (uint32_t i = 0u; i < ATTACH_SPEC_COUNT; ++i)
        if (k_attach_specs[i].page_id == page_id)
            return (int)i;
    return -1;
}

static uint32_t attached_row_select(void *context) {
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    /* The event record starts with the page the camera has open. Its cursor is
     * the real one; our template's never moves and the page resolved last need
     * not be the page on screen. */
    const FxNativePage *live = context ? *(const FxNativePage *const *)context : 0;
    for (uint32_t i = 0u; live && i < ATTACH_SPEC_COUNT; ++i)
        if (state->attached_pages[i] &&
            live->descriptor == (uintptr_t)&state->attached_pages[i]->descriptor)
            state->active_attach_idx = i;
    if (state->active_attach_idx >= ATTACH_SPEC_COUNT) return 0u;
    FxZ63AttachedPage *ap = state->attached_pages[state->active_attach_idx];
    if (!ap) return 0u;
    if (!live || live->descriptor != (uintptr_t)&ap->descriptor) live = &ap->page;
    uint32_t idx = fx_native_page_row_index(live);
    if (idx >= ap->descriptor.count) return 0u;
    uint32_t row_id = ap->rows[idx].word[6];
    FxZ63Menu2Slot *slot = 0;
    for (uint32_t i = 0u; i < ap->op_count; ++i) {
        if (ap->op_row_ids[i] == row_id) {
            slot = ap->op_slots[i];
            break;
        }
    }
    if (!slot || !slot->in_use) return 0u;
    if (slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE) {
        FxZ63Menu2Text ids = {0};
        z63_menu2_text_ids(slot, &ids);
        state->owner->menu2.own_page_owner = slot->owner;
        state->decl_own_parent = ap->page_id;
        state->decl_own_title = ids.title;
        state->decl_active_category = 0u;
        return 1u;
    }
    if (slot->control == FX_Z63_MENU2_CONTROL_CHOICE &&
        k_attach_specs[state->active_attach_idx].replace) {
        state->native_opt_place = ap->place;
        state->native_opt_page_id = MENU2_OPT_PAGE;
        state->native_opt_parent = ap->page_id;
        return 1u;
    }
    return z63_menu2_select(slot);
}

/* The menu engine keeps its widgets in the page object while a page is open:
 * surface, content and, at +0x48, the set of row cells. It gives them back
 * itself when it leaves the page, and only through these fields (0x403befd4).
 * The cells come from a pool of 140 for the whole camera, and stock code stops
 * for good when it is empty (0x403a90a8), so a page that is built again must
 * hand them over. Entering the page that is already open is such a case: every
 * switch does it. */
typedef struct {
    uintptr_t surface, content;
    uint64_t cells[3];
} FxZ63PageHold;
_Static_assert(offsetof(FxNativePage, unknown) + 2u * sizeof(uint64_t) == 0x48u, "row cells of a native page");
_Static_assert(sizeof(((FxNativePage *)0)->unknown) == sizeof(((FxZ63PageHold *)0)->cells), "engine fields of a native page");

static FxZ63PageHold page_hold(const FxNativePage *page) {
    FxZ63PageHold held = {page->surface, page->content, {0}};
    memcpy(held.cells, page->unknown, sizeof(held.cells));
    return held;
}

static void page_give(FxNativePage *page, const FxZ63PageHold *held) {
    page->surface = held->surface;
    page->content = held->content;
    memcpy(page->unknown, held->cells, sizeof(held->cells));
}

/* fx_native_menu_build refuses a page that already has an identity. */
static FxResult menu_rebuild(FxNativeMenu *menu, const FxNativeMenuProfile *profile,
                             uint32_t page_id, uint32_t title, const FxNativeEntry *entries,
                             uint32_t count, const uintptr_t callbacks[5]) {
    const FxZ63PageHold held = page_hold(&menu->page);
    memset(menu, 0, sizeof(*menu));
    const FxResult result = fx_native_menu_build(menu, profile, page_id, title, entries, count, callbacks);
    page_give(&menu->page, &held);
    return result;
}

static FxNativePage *resolve_attached_page(FxZ63Menu *state, uint32_t spec_idx) {
    if (!state || !state->owner || spec_idx >= ATTACH_SPEC_COUNT)
        return 0;
    if (!fx_z63_item51_master(&state->owner->item51))
        return 0;
    const FxZ63AttachSpec *sp = &k_attach_specs[spec_idx];
    FxZ63Menu2Slot *slots[ATTACH_MAX_OPS] = {0};
    uint32_t max_ops = sp->replace ? 1u : (ATTACH_MAX_ROWS - sp->stock_count);
    if (max_ops > ATTACH_MAX_OPS) max_ops = ATTACH_MAX_OPS;
    uint32_t count = z63_menu2_place_rows(state->owner, sp->place, slots, max_ops);
    if (!count)
        return 0;
    FxNativePage *stock = fx_z63_page_original(2u, sp->page_id);
    if (!stock || stock->identity != sp->identity)
        return 0;
#if defined(__aarch64__)
    if (stock->descriptor != sp->stock_desc || stock->callbacks != sp->stock_cbs)
        return 0;
#endif
    const FxNativeDescriptor *sd = (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    if (!sd || sd->flags != sp->desc_flags || sd->count != sp->stock_count ||
        !sd->rows || !sd->events)
        return 0;
    const FxNativeRow *srows = (const FxNativeRow *)(uintptr_t)sd->rows;
    const uintptr_t *sevents = (const uintptr_t *)(uintptr_t)sd->events;
    if (sp->donor_index >= sp->stock_count || !sevents[sp->donor_index])
        return 0;
    uint32_t sig = count;
    for (uint32_t i = 0u; i < count; ++i) {
        sig = sig * 131u + (slots[i]->text_slot + 1u) * 7u +
              slots[i]->control * 3u + slots[i]->order;
    }
    FxZ63AttachedPage *ap = state->attached_pages[spec_idx];
    if (!ap) {
        ap = (FxZ63AttachedPage *)fx_card_boot_allocate(0, (uint32_t)sizeof(*ap));
        if (!ap) return 0;
        memset(ap, 0, sizeof(*ap));
        ap->place = sp->place;
        ap->page_id = sp->page_id;
        state->attached_pages[spec_idx] = ap;
    }
    if (ap->sig != sig || ap->page.identity != sp->identity) {
        FxZ63PageRowOp ops[ATTACH_MAX_OPS];
        for (uint32_t i = 0u; i < count; ++i) {
            FxZ63Menu2Text ids = {0};
            z63_menu2_text_ids(slots[i], &ids);
            /* A replaced row keeps its stock id: the page's own enter callback
             * looks the current value's row up by id and faults without it. */
            uint32_t row_id = sp->replace ? srows[sp->op_index].word[6]
                                          : 0x7f00u + (spec_idx << 3) + i;
            uint64_t next = sp->page_id;
            if (slots[i]->control == FX_Z63_MENU2_CONTROL_SUBPAGE)
                next = MENU2_OWN_PAGE;
            else if (slots[i]->control == FX_Z63_MENU2_CONTROL_CHOICE && sp->replace)
                next = MENU2_OPT_PAGE;
            ops[i] = (FxZ63PageRowOp){
                .index = sp->op_index,
                .replace = sp->replace,
                .donor_index = sp->donor_index,
                .row_id = row_id,
                .text_id = ids.title,
                .next_page = next,
                .action = (uintptr_t)attached_row_select,
            };
            ap->op_row_ids[i] = row_id;
            ap->op_row_pos[i] = sp->op_index + (sp->replace ? 0u : i);
            ap->op_slots[i] = slots[i];
        }
        uint32_t out_count = 0u;
        if (fx_z63_native_page_apply(ap->rows, ap->events, ATTACH_MAX_ROWS,
                                     ap->handlers, ATTACH_MAX_OPS,
                                     srows, sevents, sp->stock_count,
                                     0x3f2u, ops, count, &out_count) != FX_OK)
            return 0;
        /* The camera also looks this page up while it is open: keep the
         * widgets it stored on entry. */
        const FxZ63PageHold held = page_hold(&ap->page);
        const int entered = ap->page.identity == sp->identity;
        ap->page = *stock;
        if (entered) page_give(&ap->page, &held);
        ap->descriptor = *sd;
        ap->descriptor.rows = (uintptr_t)ap->rows;
        ap->descriptor.events = (uintptr_t)ap->events;
        ap->descriptor.count = (uint16_t)out_count;
        ap->page.descriptor = (uintptr_t)&ap->descriptor;
        ap->op_count = count;
        ap->sig = sig;
    }
    state->active_attach_idx = spec_idx;
    return &ap->page;
}

uint32_t fx_z63_menu_file_type(void) {
    return menu_file_type();
}

static uint32_t handled(void *context) {
    (void)context;
    return 1u;
}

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
static uint32_t page_id_of_category(uint32_t category);
#define MENU2_LIST_PAGE 0x701eu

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
}

/* Runs on whatever task changed a row, usually a plugin worker, and the page
 * it affects may be on screen. A page object must keep its engine-owned
 * surface/content pointers here, so the category pages are left alone: they
 * are rebuilt when the menu task next enters one (fx_z63_menu_page). */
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

/* Only posts the request; the settings worker reads the card. */
static uint32_t hot_load_apply(void *context) {
    (void)context;
    FX_WEAK_DECL(uint32_t, fx_z63_hot_request, (FxZ63PortState *, uint32_t, const char *));
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner || !FX_WEAK_HOOK_PRESENT(fx_z63_hot_request)) return 0u;
    return fx_z63_hot_request(state->owner, FX_Z63_HOT_APPLY, 0) == FX_Z63_HOT_OK ? 1u : 0u;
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
        const FxZ63PageHold held = page_hold(&menu->page);
        memset(menu, 0, sizeof(*menu));
        page_give(&menu->page, &held);
        return 1;
    }
    const FxNativeMenuProfile profile = {
        setup(), state->donor_row, state->navigation, state->nav_terminal,
        0x2abu, {state->select_events[0], state->select_events[1],
                 state->select_events[2], state->select_events[3]},
        0x712u, FENESTRA_PAGE,
    };
    if (menu_rebuild(menu, &profile, page_id, title_text, entries, count, callbacks) != FX_OK) {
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
 * (recorded by fx_z63_menu_page) and its current row index. Rows only move
 * when the page is entered again, so the index matches what is on screen. */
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
    /* The row may be gone, or its slot reused for another place, since this
     * page was built. */
    if (!slot || !slot->in_use || !slot->visible || slot->place != category) return 0u;
    uint32_t result = z63_menu2_select(slot);
    if (result && slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE) {
        FxZ63Menu2Text ids = {0};
        z63_menu2_text_ids(slot, &ids);
        state->owner->menu2.own_page_owner = slot->owner;
        state->decl_own_parent = page_id_of_category(category);
        state->decl_own_title = ids.title;
    }
    return result;
}

/* Master state and every row's (slot, place, order, visibility, value)
 * decide the page contents; anything else must not trigger a rebuild. */
static uint64_t declared_signature(const FxZ63Menu *state) {
    uint64_t signature = atomic_load_explicit(&state->owner->fenestra_master_on, memory_order_acquire);
    for (uint32_t i = 0u; i < Z63_MENU2_ROWS; ++i) {
        const FxZ63Menu2Slot *slot = &state->owner->menu2.slots[i];
        signature = signature * 131u + (slot->in_use ? slot->text_slot * 7u + slot->place * 3u +
                                        slot->order + slot->visible * 5u + slot->value * 11u : 0u);
    }
    return signature;
}

/* Rebuild the four category pages when a plugin row was added, removed or
 * re-ordered. The build clears the whole page object, including the widget
 * pointers the menu engine stored when it entered the page, and the engine
 * dereferences those on the next key press. Call this only before the first
 * entry (install) or from the menu task when it is about to enter a page,
 * never from a plugin or settings worker. */
static void sync_declared_pages(FxZ63Menu *state) {
    if (!state || !state->owner) return;
    const uint64_t signature = declared_signature(state);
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

/* Page of a category (1..4), rebuilt for entry; 0 when it has no rows. Check
 * that before the rebuild: a refused entry leaves the user on the page that is
 * open, which can be this one if its plugin has just stopped. */
static FxNativePage *enter_category(FxZ63Menu *state, uint32_t category) {
    FxNativeMenu *menus[4] = {&state->photo_menu, &state->video_category_menu,
                              &state->focus_menu, &state->system_menu};
    FxZ63Menu2Slot *row;
    if (!category || category > 4u ||
        !z63_menu2_category(state->owner, category, &row, 1u)) return 0;
    sync_declared_pages(state);
    return menus[category - 1u]->descriptor.count ? &menus[category - 1u]->page : 0;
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

static uint32_t page_id_of_category(uint32_t category) {
    static const uint32_t ids[4] = {
        PHOTO_CATEGORY_PAGE, VIDEO_CATEGORY_PAGE,
        FOCUS_CATEGORY_PAGE, SYSTEM_CATEGORY_PAGE,
    };
    return (category >= 1u && category <= 4u) ? ids[category - 1u] : SYSTEM_CATEGORY_PAGE;
}

static uint32_t own_row_select(void *context);
static uint32_t list_row_select(void *context);
static uint32_t list_prev_page(void *context);
static uint32_t list_next_page(void *context);
static int build_list_page(FxZ63Menu *state, FxZ63Menu2Slot *slot, uint32_t page,
                           uint32_t parent_page);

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
        sig = (sig * UINT64_C(1099511628211)) ^ (uint64_t)(state->decl_own[i]->text_slot + 1u) ^
              ((uint64_t)state->decl_own[i]->control << 8);
    sig = (sig * UINT64_C(1099511628211)) ^ title_text;
    /* Avoid rebuilding (and resetting cursor) when nothing structurally changed. */
    if (state->decl_own_owner == owner && state->decl_own_page_id == page_id &&
        state->decl_own_sig == sig && state->own_page_menu.page.identity != 0u) {
        sync_own_page_radio(state);
        return 1;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63Menu2Text ids;
        z63_menu2_text_ids(state->decl_own[i], &ids);
        int is_list = state->decl_own[i]->control == FX_Z63_MENU2_CONTROL_LIST;
        entries[i].text = ids.title;
        entries[i].row = 0x7fc0u + state->decl_own[i]->text_slot;
        entries[i].submenu = is_list ? 1u : 0u;
        entries[i].value = (state->decl_own[i]->control == FX_Z63_MENU2_CONTROL_RADIO &&
                            state->decl_own[i]->value == 1u) ? 1u : 0u;
        entries[i].action = (uintptr_t)own_row_select;
        entries[i].next = is_list ? MENU2_LIST_PAGE : page_id;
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
    if (menu_rebuild(&state->own_page_menu, &profile, page_id, title_text, entries, count, callbacks) != FX_OK)
        return 0;
    for (uint32_t i = 0u; i < count; ++i)
        state->own_page_menu.rows[i].word[1] = help[i];
    state->decl_own_owner = owner;
    state->decl_own_page_id = page_id;
    state->decl_own_sig = sig;
    sync_own_page_radio(state);
    return 1;
}

static void sync_list_page_selection(FxZ63Menu *state) {
    if (!state || !state->decl_list_slot || !state->decl_list_visible) return;
    uint32_t total = 0u, selected = FX_Z63_MENU2_LIST_NO_SELECTION;
    if (!z63_menu2_list_info(state->owner, state->decl_list_slot, &total, &selected))
        return;
    for (uint32_t i = 0u; i < state->decl_list_visible; ++i) {
        uint32_t global = state->decl_list_start + i;
        uint32_t is_on = (selected == global) ? 1u : 0u;
        state->list_page_menu.rows[i].word[4] =
            (state->list_page_menu.rows[i].word[4] & ~UINT32_C(1)) | is_on;
    }
}

static int build_list_page(FxZ63Menu *state, FxZ63Menu2Slot *slot, uint32_t page,
                           uint32_t parent_page) {
    uint32_t total = 0u, selected = FX_Z63_MENU2_LIST_NO_SELECTION;
    if (!state || !slot || !z63_menu2_list_info(state->owner, slot, &total, &selected) || !total)
        return 0;
    uint32_t per = total <= FX_NATIVE_ROWS ? total : 32u;
    uint32_t pages = (total + per - 1u) / per;
    if (page == UINT32_MAX) {
        page = (selected < total) ? (selected / per) : 0u;
    }
    if (page >= pages) page = pages - 1u;
    uint32_t start = page * per;
    uint32_t count = total - start;
    if (count > per) count = per;
    z63_menu2_list_activate(state->owner, slot, page, pages);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t base_txt = z63_menu2_list_text_base();
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        entries[n].text = base_txt + start + i;
        entries[n].row = 0x7f00u + i;
        entries[n].submenu = 0u;
        entries[n].value = (selected == start + i) ? 1u : 0u;
        entries[n].action = (uintptr_t)list_row_select;
        entries[n].next = MENU2_LIST_PAGE;
        ++n;
    }
    if (pages > 1u) {
        entries[n].text = z63_menu2_list_prev_text_id();
        entries[n].row = 0x7f30u;
        entries[n].submenu = 0u;
        entries[n].value = 0u;
        entries[n].action = (uintptr_t)list_prev_page;
        entries[n].next = MENU2_LIST_PAGE;
        ++n;
        entries[n].text = z63_menu2_list_next_text_id();
        entries[n].row = 0x7f31u;
        entries[n].submenu = 0u;
        entries[n].value = 0u;
        entries[n].action = (uintptr_t)list_next_page;
        entries[n].next = MENU2_LIST_PAGE;
        ++n;
    }
    FxZ63Menu2Text ids;
    z63_menu2_text_ids(slot, &ids);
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
    if (menu_rebuild(&state->list_page_menu, &profile, MENU2_LIST_PAGE, ids.title, entries, n, callbacks) != FX_OK)
        return 0;
    state->decl_list_slot = slot;
    state->decl_list_page = page;
    state->decl_list_pages = pages;
    state->decl_list_start = start;
    state->decl_list_visible = count;
    state->decl_list_parent = parent_page;
    sync_list_page_selection(state);
    if (selected >= start && selected < start + count) {
        state->list_page_menu.page.selected = (uint16_t)(selected - start);
        state->list_page_menu.page.tail = 0u;
    }
    return 1;
}

static uint32_t list_row_select(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner || !state->decl_list_slot) return 0u;
    uint32_t idx = fx_native_page_row_index(&state->list_page_menu.page);
    if (idx >= state->decl_list_visible) return 0u;
    uint32_t global = state->decl_list_start + idx;
    uint32_t ok = z63_menu2_list_select(state->owner, state->decl_list_slot, global);
    if (ok) {
        sync_list_page_selection(state);
        state->list_page_menu.page.selected = (uint16_t)idx;
        state->list_page_menu.page.tail = 0u;
    }
    return ok;
}

static uint32_t list_prev_page(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->decl_list_slot || state->decl_list_pages <= 1u) return 0u;
    uint32_t prev = state->decl_list_page ? state->decl_list_page - 1u : state->decl_list_pages - 1u;
    return (uint32_t)build_list_page(state, state->decl_list_slot, prev, state->decl_list_parent);
}

static uint32_t list_next_page(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->decl_list_slot || state->decl_list_pages <= 1u) return 0u;
    uint32_t next = (state->decl_list_page + 1u) % state->decl_list_pages;
    return (uint32_t)build_list_page(state, state->decl_list_slot, next, state->decl_list_parent);
}

static uint32_t own_row_select(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    uint32_t idx = fx_native_page_row_index(&state->own_page_menu.page);
    if (idx >= state->decl_own_count) return 0u;
    FxZ63Menu2Slot *slot = state->decl_own[idx];
    if (slot && slot->control == FX_Z63_MENU2_CONTROL_LIST) {
        state->decl_list_slot = slot;
        state->decl_list_parent = state->decl_own_page_id ? state->decl_own_page_id : MENU2_OWN_PAGE;
        return (uint32_t)build_list_page(state, slot, UINT32_MAX, state->decl_list_parent);
    }
    uint32_t ok = z63_menu2_select(slot);
    if (ok && slot->control == FX_Z63_MENU2_CONTROL_RADIO)
        sync_own_page_radio(state);
    return ok;
}

static uint32_t place_opt_select(void *context) {
    (void)context;
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner || !state->native_opt_place) return 0u;
    FxZ63Menu2Slot *slot = z63_menu2_place_slot(state->owner, state->native_opt_place);
    if (!slot) return 0u;
    uint32_t idx = fx_native_page_row_index(&state->native_opt_menu.page);
    if (idx >= state->native_opt_count) return 0u;
    uint32_t ok = z63_menu2_select_value(slot, idx);
    if (ok) {
        for (uint32_t i = 0u; i < state->native_opt_count; ++i) {
            state->native_opt_menu.rows[i].word[4] =
                (state->native_opt_menu.rows[i].word[4] & ~UINT32_C(1)) | (i == idx ? 1u : 0u);
        }
        state->native_opt_menu.page.selected = (uint16_t)idx;
        state->native_opt_menu.page.tail = 0u;
    }
    return ok;
}

static uint32_t open_place_subpage(uint32_t place, uint32_t parent_page) {
    FxZ63Menu *state = menu_state();
    if (!state || !state->owner) return 0u;
    FxZ63Menu2Slot *slot = z63_menu2_place_slot(state->owner, place);
    if (!slot) return 0u;
    if (slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE) {
        FxZ63Menu2Text ids = {0};
        z63_menu2_text_ids(slot, &ids);
        state->owner->menu2.own_page_owner = slot->owner;
        state->decl_own_parent = parent_page;
        state->decl_own_title = ids.title;
        state->decl_active_category = 0u;
    }
    return 1u;
}

static uint32_t monitor_row_select(void *context) {
    (void)context;
    return open_place_subpage(FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW, MONITOR_PAGE);
}

static uint32_t sound_row_select(void *context) {
    (void)context;
    return open_place_subpage(FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW, SOUND_PAGE_ID);
}

/* Generic option page for any native-page CHOICE or TOGGLE slot declared via
 * z63.menu v2. Shares one FxNativeMenu so adding slots never grows resident RAM. */
static int build_place_option_menu(FxZ63Menu *state, uint32_t place,
                                   uint32_t page_id, uint32_t parent_page,
                                   FxNativePage *parent, const FxNativeRow *donor) {
    if (!state || !state->owner || !parent || !donor) return 0;
    FxZ63Menu2Slot *slot = z63_menu2_place_slot(state->owner, place);
    if (!slot) return 0;
    FxZ63Menu2Text ids = {0};
    z63_menu2_text_ids(slot, &ids);
    FxNativeEntry entries[FX_Z63_MENU2_OPTIONS];
    uint32_t count = 0u;
    if (slot->control == FX_Z63_MENU2_CONTROL_CHOICE) {
        count = slot->option_count <= FX_Z63_MENU2_OPTIONS
                    ? slot->option_count : FX_Z63_MENU2_OPTIONS;
        for (uint32_t i = 0u; i < count; ++i) {
            entries[i].text = ids.option[i];
            entries[i].row = 0x7e50u + i;
            entries[i].submenu = 0u;
            entries[i].value = (slot->value == i) ? 1u : 0u;
            entries[i].action = (uintptr_t)place_opt_select;
            entries[i].next = page_id;
        }
    } else if (slot->control == FX_Z63_MENU2_CONTROL_TOGGLE) {
        static const uint32_t toggle_txt[2] = {BL_OFF_TEXT, BL_ON_TEXT};
        count = 2u;
        for (uint32_t i = 0u; i < 2u; ++i) {
            entries[i].text = toggle_txt[i];
            entries[i].row = 0x7e60u + i;
            entries[i].submenu = 0u;
            entries[i].value = (slot->value == i) ? 1u : 0u;
            entries[i].action = (uintptr_t)place_opt_select;
            entries[i].next = page_id;
        }
    } else {
        return 0;
    }
    const uintptr_t callbacks[5] = {
        (uintptr_t)handled, (uintptr_t)handled, 0x403c32c8u,
        (uintptr_t)handled, (uintptr_t)handled,
    };
    const FxNativeMenuProfile profile = {
        parent, donor, state->navigation, state->nav_terminal, 0x2abu,
        {state->select_events[0], state->select_events[1],
         state->select_events[2], state->select_events[3]},
        0x712u, parent_page,
    };
    if (menu_rebuild(&state->native_opt_menu, &profile, page_id, ids.title, entries, count, callbacks) != FX_OK)
        return 0;
    state->native_opt_place = place;
    state->native_opt_page_id = page_id;
    state->native_opt_parent = parent_page;
    state->native_opt_count = count;
    if (slot->value < count) {
        state->native_opt_menu.page.selected = (uint16_t)slot->value;
        state->native_opt_menu.page.tail = 0u;
    }
    return 1;
}

static int sync_sound_page(FxZ63Menu *state);
static int link_monitor_row(FxZ63Menu *state, const FxZ63Menu2Slot *slot);
static void menu_note_subfail(FxZ63PortState *owner, uint32_t bit);

static int sync_layouts(FxZ63Menu *state) {
    if (!state || !state->owner)
        return 0;
    if (state->stock_sound_rows && !sync_sound_page(state))
        menu_note_subfail(state->owner, FX_Z63_MENU_SUB_WAV);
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
    FxZ63Menu2Slot *sound_row_slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW);
    if (nraw_slot)
        feature_mask |= 1u;
    if (h265_slot)
        feature_mask |= 2u;
    const int enable_va = assist_slot != 0;
    const int enable_mon_row = mon_row_slot != 0;
    const uint32_t combined = (feature_mask |
                              (enable_va ? UINT32_C(0x100) : 0u) |
                              (enable_mon_row ? UINT32_C(0x200) : 0u) |
                              (sound_row_slot ? UINT32_C(0x400) : 0u) |
                              (nraw_slot ? ((nraw_slot->text_slot + 1u) << 12) : 0u) |
                              (h265_slot ? ((h265_slot->text_slot + 1u) << 18) : 0u) |
                              (assist_slot ? ((assist_slot->text_slot + 1u) << 24) : 0u)) ^
                              (tone_slot ? ((tone_slot->text_slot + 1u) << 27) : 0u) ^
                              (mon_row_slot ? ((mon_row_slot->text_slot + 1u) << 22) ^
                                              (mon_row_slot->control << 29) : 0u);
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
        FxZ63PageRowOp ops[2];
        uint32_t op_count = 0u;
        if (nraw_slot) {
            FxZ63Menu2Text ids = {0};
            z63_menu2_text_ids(nraw_slot, &ids);
            ops[op_count++] = (FxZ63PageRowOp){
                .index = 9u, .replace = 1u, .donor_index = 9u,
                .row_id = 0x7f40u, .text_id = ids.title,
                .next_page = NRAW_OPTION_PAGE, .action = (uintptr_t)handled,
            };
        }
        if (h265_slot) {
            FxZ63Menu2Text ids = {0};
            z63_menu2_text_ids(h265_slot, &ids);
            ops[op_count++] = (FxZ63PageRowOp){
                .index = 10u, .replace = 0u, .donor_index = 9u,
                .row_id = 0x7f41u, .text_id = ids.title,
                .next_page = H265_OPTION_PAGE, .action = (uintptr_t)handled,
            };
        }
        uint32_t row_count = 0u;
        if (fx_z63_native_page_apply(state->video_rows, state->video_events,
                                     FX_Z63_VIDEO_ROWS,
                                     state->row_handlers, FX_Z63_MENU_HANDLERS,
                                     state->stock_video_rows, state->stock_video_events,
                                     FX_Z63_VIDEO_STOCK_ROWS, 0x3f2u,
                                     ops, op_count, &row_count) != FX_OK)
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
                                  state->row_handlers[6u],
                                  state->stock_monitor_events,
                                  &monitor_layout) != FX_OK)
            return 0;
        if (enable_mon_row && mon_row_slot && link_monitor_row(state, mon_row_slot)) {
            FxZ63Menu2Text mon_ids = {0};
            z63_menu2_text_ids(mon_row_slot, &mon_ids);
            FxNativeRow *extra_row = &state->monitor_rows[MONITOR_BL_ROW];
            *extra_row = state->stock_monitor_rows[MONITOR_BL_ROW];
            extra_row->word[0] = mon_ids.title;
            extra_row->word[2] = 65535u;
            extra_row->word[4] = (extra_row->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
            extra_row->word[5] = 0xffffu;
            extra_row->word[6] = MONITOR_BL_ROW_ID;
            state->monitor_events[MONITOR_BL_ROW] = (uintptr_t)state->mon_row_handlers;
        } else {
            state->monitor_rows[MONITOR_BL_ROW] = state->stock_monitor_rows[MONITOR_BL_ROW];
            state->monitor_events[MONITOR_BL_ROW] = state->stock_monitor_events[MONITOR_BL_ROW];
        }
        state->monitor_feature_mask = (enable_va ? 1u : 0u) | (enable_mon_row ? 2u : 0u);
    }
    if (atomic_load_explicit(&state->ready, memory_order_acquire) &&
        fx_z63_item51_master(&state->owner->item51) &&
        !state->owner->item51.imenu_ready)
        fx_z63_imenu_prepare(state->owner);
    state->layout_mask = combined;
    return 1;
}

/* Generic Sound menu (0x2EF) extra-row projection driven solely by
 * FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW declarations. */
static int sync_sound_page(FxZ63Menu *state) {
    if (!state || !state->stock_sound_page || !state->stock_sound_descriptor ||
        !state->stock_sound_rows || !state->stock_sound_events)
        return 1;
    FxZ63Menu2Slot *slot =
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW);
    if (!slot) {
        state->sound_active = 0u;
        return 1;
    }
    FxZ63Menu2Text ids = {0};
    z63_menu2_text_ids(slot, &ids);
    uint64_t next = slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE
                        ? MENU2_OWN_PAGE : WAV_OPTION_PAGE;
    /* This runs on every native page lookup, also while the Sound page is
     * open. Copy the stock page once only: a later copy would drop the widget
     * pointers the menu engine stored in ours when it entered the page. */
    if (state->sound_installed && state->sound_title == ids.title && state->sound_next == next) {
        state->sound_active = 1u;
        return 1;
    }
    if (!state->sound_installed)
        state->sound_page = *state->stock_sound_page;
    state->sound_descriptor = *state->stock_sound_descriptor;
    memcpy(state->sound_rows, state->stock_sound_rows,
           SOUND_STOCK_ROWS * sizeof(state->sound_rows[0]));
    memcpy(state->sound_events, state->stock_sound_events,
           SOUND_STOCK_ROWS * sizeof(state->sound_events[0]));
    FxNativeRow *r = &state->sound_rows[SOUND_STOCK_ROWS];
    *r = state->sound_rows[1u];
    r->word[0] = ids.title;
    r->word[2] = 0xffffu;
    r->word[4] = (r->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
    r->word[5] = 0xffffu;
    r->word[6] = 0x7f70u;
    if (fx_native_menu_link(state->sound_row_handlers,
                            (const FxNativeEvent *)(uintptr_t)state->stock_sound_events[2u],
                            state->nav_terminal, state->select_events,
                            (uintptr_t)sound_row_select, next) != FX_OK)
        return 0;
    state->sound_events[SOUND_STOCK_ROWS] = (uintptr_t)state->sound_row_handlers;
    state->sound_descriptor.rows = (uintptr_t)state->sound_rows;
    state->sound_descriptor.events = (uintptr_t)state->sound_events;
    state->sound_descriptor.count = SOUND_ROWS;
    state->sound_page.descriptor = (uintptr_t)&state->sound_descriptor;
    state->sound_title = ids.title;
    state->sound_next = next;
    state->sound_installed = 1u;
    state->sound_active = 1u;
    return 1;
}

/* Generic Monitor menu (0x193) extra-row event rewrite driven solely by
 * FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW declarations. */
static int link_monitor_row(FxZ63Menu *state, const FxZ63Menu2Slot *slot) {
    if (!state || !slot || !state->monitor_installed || !state->stock_monitor_rows ||
        !state->stock_monitor_events ||
        state->stock_monitor_rows[MONITOR_BL_ROW].word[6] != MONITOR_BL_ROW_ID)
        return 0;
    const FxNativeEvent *stock_ev =
        (const FxNativeEvent *)(uintptr_t)state->stock_monitor_events[MONITOR_BL_ROW];
    if (!stock_ev || stock_ev[BL_EVENT_COUNT - 1u].event != UINT64_C(0x3f2))
        return 0;
    memcpy(state->mon_row_handlers, stock_ev, sizeof(state->mon_row_handlers));
    uint64_t next = slot->control == FX_Z63_MENU2_CONTROL_SUBPAGE
                        ? MENU2_OWN_PAGE : BL_OPTION_PAGE;
    uint32_t rewrites = 0u;
    for (uint32_t i = 0u; i < BL_EVENT_COUNT; ++i) {
        uint32_t event = (uint32_t)state->mon_row_handlers[i].event & 65535u;
        for (uint32_t k = 0u; k < 4u; ++k) {
            if (event == state->select_events[k]) {
                state->mon_row_handlers[i].callback = (uintptr_t)monitor_row_select;
                state->mon_row_handlers[i].condition = 0u;
                state->mon_row_handlers[i].next = next;
                ++rewrites;
            }
        }
    }
    return rewrites == 4u &&
           state->mon_row_handlers[BL_EVENT_COUNT - 1u].event == UINT64_C(0x3f2);
}

int fx_z63_menu_monitor_page_active(uint64_t window) {
    FxZ63Menu *state = menu_state();
    if (!state || !state->monitor_installed || !window ||
        !fx_z63_item51_master(&state->owner->item51))
        return 0;
    return *(const uintptr_t *)((const uint8_t *)(uintptr_t)window + 0x50u) ==
           (uintptr_t)&state->monitor_descriptor;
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

static _Atomic uintptr_t s_menu_orig_font;
static _Atomic uintptr_t s_menu_orig_attr;
static _Atomic uintptr_t s_menu_orig_desc;
static _Atomic uintptr_t s_menu_new_font;
static _Atomic uintptr_t s_menu_new_attr;
static _Atomic uintptr_t s_menu_new_desc;

/* Reverse CAS of the three stock Setup/text roots installed by
 * fx_z63_menu_install(). Does not free state/bank so any concurrent UI reader
 * finishes safely against valid memory. Returns bit0=desc, bit1=attr,
 * bit2=font, bit3=already_absent. */
uint32_t fx_z63_menu_uninstall(FxZ63PortState *owner) {
    FxZ63Menu *state = owner ? (FxZ63Menu *)atomic_load_explicit(&owner->menu, memory_order_acquire) : 0;
    uintptr_t new_desc = atomic_load_explicit(&s_menu_new_desc, memory_order_acquire);
    uintptr_t new_attr = atomic_load_explicit(&s_menu_new_attr, memory_order_acquire);
    uintptr_t new_font = atomic_load_explicit(&s_menu_new_font, memory_order_acquire);
    if (!state && !new_desc && !new_attr && !new_font) return 8u;
    uint32_t mask = 0u;
    if (new_desc) {
        uintptr_t cur = new_desc;
        uintptr_t orig = atomic_load_explicit(&s_menu_orig_desc, memory_order_acquire);
        if (atomic_compare_exchange_strong(descriptor(), &cur, orig))
            mask |= 1u;
        atomic_store_explicit(&s_menu_new_desc, 0u, memory_order_release);
    }
    if (new_attr) {
        uintptr_t cur = new_attr;
        uintptr_t orig = atomic_load_explicit(&s_menu_orig_attr, memory_order_acquire);
        if (atomic_compare_exchange_strong(attribute_root_slot(), &cur, orig))
            mask |= 2u;
        atomic_store_explicit(&s_menu_new_attr, 0u, memory_order_release);
    }
    if (new_font) {
        uintptr_t cur = new_font;
        uintptr_t orig = atomic_load_explicit(&s_menu_orig_font, memory_order_acquire);
        if (atomic_compare_exchange_strong(font_root_slot(), &cur, orig))
            mask |= 4u;
        atomic_store_explicit(&s_menu_new_font, 0u, memory_order_release);
    }
    if (state) {
        atomic_store_explicit(&state->ready, 0u, memory_order_release);
        atomic_store_explicit(&owner->menu, 0u, memory_order_release);
    }
    return mask;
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

static void menu_install_locked(FxZ63PortState *owner) {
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
    sound = fx_z63_page_original(2u, SOUND_PAGE_ID);
    sound_descriptor = (const FxNativeDescriptor *)(uintptr_t)SOUND_DESCRIPTOR;
    if (sound && sound->identity == UINT32_C(0x02ef0002) &&
        sound->descriptor == SOUND_DESCRIPTOR &&
        sound_descriptor->flags == UINT32_C(0x80001002) &&
        sound_descriptor->header == UINT64_C(0x43e36d40) &&
        sound_descriptor->rows == UINT64_C(0x43e36e50) &&
        sound_descriptor->events == UINT64_C(0x43e36f58) &&
        sound_descriptor->count == SOUND_STOCK_ROWS) {
        sound_rows = (const FxNativeRow *)sound_descriptor->rows;
        sound_events = (const uintptr_t *)sound_descriptor->events;
        if (sound_rows[2].word[6] != 0x3be1u || !sound_events[2])
            sound = 0;
    } else {
        sound = 0;
    }
#else
    if (FX_WEAK_HOOK_PRESENT(fx_test_z63_video_page) && FX_WEAK_HOOK_PRESENT(fx_test_z63_video_descriptor)) {
        video = fx_test_z63_video_page();
        video_descriptor = fx_test_z63_video_descriptor();
    }
    if (FX_WEAK_HOOK_PRESENT(fx_test_z63_monitor_page) && FX_WEAK_HOOK_PRESENT(fx_test_z63_monitor_descriptor)) {
        monitor = fx_test_z63_monitor_page();
        monitor_descriptor = fx_test_z63_monitor_descriptor();
        if (monitor && monitor_descriptor) {
            monitor_rows = (const FxNativeRow *)monitor_descriptor->rows;
            monitor_events = (const uintptr_t *)monitor_descriptor->events;
            if (FX_WEAK_HOOK_PRESENT(fx_test_z63_monitor_row29_events))
                monitor_row29 = fx_test_z63_monitor_row29_events();
        }
    }
    if (FX_WEAK_HOOK_PRESENT(fx_test_z63_sound_page) && (sound = fx_test_z63_sound_page()) != 0) {
        sound_descriptor = (const FxNativeDescriptor *)sound->descriptor;
        sound_rows = (const FxNativeRow *)sound_descriptor->rows;
        sound_events = (const uintptr_t *)sound_descriptor->events;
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
        {HOT_LOAD_TEXT, 0x7ffau, 0u, 0u, (uintptr_t)hot_load_apply, FENESTRA_PAGE},
        {ABOUT_TEXT, ABOUT_ENTRY_ROW_ID, 1u, 0u, (uintptr_t)handled, ABOUT_PAGE},
    };
    static const uint16_t main_help[10u] = {
        MAIN_HELP_TEXT_BASE, MAIN_HELP_TEXT_BASE + 7u,
        MAIN_HELP_TEXT_BASE + 1u, MAIN_HELP_TEXT_BASE + 3u,
        MAIN_HELP_TEXT_BASE + 4u, MAIN_HELP_TEXT_BASE + 5u,
        MAIN_HELP_TEXT_BASE + 6u, MAIN_HELP_TEXT_BASE + 9u,
        MAIN_HELP_TEXT_BASE + 8u,
        ABOUT_HELP_TEXT,
    };
    if (fx_native_menu_build(&state->menu, &main_profile, FENESTRA_PAGE, FENESTRA_TEXT,
                             main_entries, (uint32_t)(sizeof(main_entries) / sizeof(*main_entries)), callbacks) != FX_OK ||
        fx_native_menu_link(state->entry, state->navigation, main_profile.terminal, main_profile.select_events,
                            (uintptr_t)handled, FENESTRA_PAGE) != FX_OK) {
        if (!used_reserved) fx_card_boot_release(0, state);
        menu_note_reason(owner, FX_Z63_MENU_ERR_MAIN_BUILD);
        return;
    }
    for (uint32_t i = 0u; i < sizeof(main_help) / sizeof(main_help[0]); ++i)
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
                uint32_t tevent = (uint32_t)state->files.toggle_events[i].event & 0xffffu;
                if (tevent == 0x2b8u || tevent == 0x2dbu) {
                    state->files.toggle_events[i].callback = (uintptr_t)video_file_toggle_pick;
                    state->files.toggle_events[i].next = VIDEO_FILE;
                }
            }
            video_bind_moves(&state->files, 0, (uintptr_t)video_move);
            video_bind_moves(&state->tones, 1, (uintptr_t)video_move);
            state->video_ready = 1u;
        }
#endif
    }
    if (monitor && monitor_descriptor && monitor_rows && monitor_events) {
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
    }
    (void)monitor_row29;
    (void)sync_layouts(state);
    if (sound && sound_descriptor && sound_rows && sound_events) {
        state->stock_sound_page = sound;
        state->stock_sound_descriptor = sound_descriptor;
        state->stock_sound_rows = sound_rows;
        state->stock_sound_events = sound_events;
        if (!sync_sound_page(state)) {
            menu_note_subfail(owner, FX_Z63_MENU_SUB_WAV);
        }
    }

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
    sync_declared_pages(state);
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
                atomic_store_explicit(&s_menu_orig_font, (uintptr_t)fonts, memory_order_release);
                atomic_store_explicit(&s_menu_orig_attr, (uintptr_t)attributes, memory_order_release);
                atomic_store_explicit(&s_menu_orig_desc, stock_addr, memory_order_release);
                atomic_store_explicit(&s_menu_new_font, (uintptr_t)bank->fonts, memory_order_release);
                atomic_store_explicit(&s_menu_new_attr, (uintptr_t)bank->attributes, memory_order_release);
                atomic_store_explicit(&s_menu_new_desc, (uintptr_t)&state->descriptor, memory_order_release);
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

/* The settings worker and the Setup page getter can both get here before
 * owner->menu is published, and they would fill the same reserved block. The
 * later one leaves; every page open tries again. */
void fx_z63_menu_install(FxZ63PortState *owner) {
    static _Atomic uint32_t busy;
    uint32_t expected = 0u;
    if (!owner || !atomic_compare_exchange_strong_explicit(&busy, &expected, 1u,
            memory_order_acquire, memory_order_relaxed))
        return;
    menu_install_locked(owner);
    atomic_store_explicit(&busy, 0u, memory_order_release);
}

static int custom_option_page(uint32_t page) {
    return page == H265_OPTION_PAGE || page == NRAW_OPTION_PAGE ||
           page == PRORES_OPTION_PAGE || page == LOG_OPTION_PAGE ||
           page == VA_OPTION_PAGE || page == BL_OPTION_PAGE;
}

FxNativePage *fx_z63_menu_page(uint32_t group, uint32_t id) {
    if (group != 2u) return fx_z63_page_original(group, id);
    uint32_t page = id & 65535u;
    if (page >= 0x7019u && page <= 0x701cu) return 0;
    if (page == PRORES_OPTION_PAGE || page == LOG_OPTION_PAGE) return 0;
    if (page == SETUP_PAGE) {
        FxZ63PortState *owner = fx_z63_port_state();
        if (owner) {
            FX_WEAK_DECL(void, fx_z63_port_request_late_app_ready, (uint32_t));
            if (FX_WEAK_HOOK_PRESENT(fx_z63_port_request_late_app_ready) &&
                !atomic_load_explicit(&owner->app_ready, memory_order_acquire))
                fx_z63_port_request_late_app_ready(3u);
            fx_z63_menu_install(owner);
        }
        return fx_z63_page_original(group, id);
    }
    FxZ63PortState *owner = fx_z63_port_state();
    FxZ63PageOverrideFn override_fn = find_page_override(page);
    int attach_idx = find_attach_spec(page);
    if (owner && !menu_state() &&
        (page == FENESTRA_PAGE || page == VIDEO_PAGE || page == MONITOR_PAGE ||
         page == H265_OPTION_PAGE || page == NRAW_OPTION_PAGE ||
         page == VIDEO_FILE || page == VIDEO_TONE ||
         page == VA_OPTION_PAGE || page == BL_OPTION_PAGE ||
         page == MENU2_OPT_PAGE || page == MENU2_OWN_PAGE || page == MENU2_LIST_PAGE ||
         override_fn != 0 || attach_idx >= 0)) {
        fx_z63_menu_install(owner);
    }
    FxZ63Menu *state = menu_state();
    if (state) {
        if (page == FENESTRA_PAGE) return &state->menu.page;
        if (page == ABOUT_PAGE) return about_page(state);
        if (page >= PHOTO_CATEGORY_PAGE && page <= SYSTEM_CATEGORY_PAGE) {
            const uint32_t category = page - PHOTO_CATEGORY_PAGE + 1u;
            FxNativePage *entered = enter_category(state, category);
            if (entered) state->decl_active_category = category;
            return entered;
        }
        if (page == MENU2_OWN_PAGE) {
            uint32_t plugin = state->owner->menu2.own_page_owner;
            state->decl_active_category = 0u;
            uint32_t parent = state->decl_own_parent ? state->decl_own_parent : SYSTEM_CATEGORY_PAGE;
            uint32_t title = state->decl_own_title ? state->decl_own_title : CAT_SYSTEM_TITLE_TEXT;
            /* A plugin that vanished takes its page with it: stay on the
             * parent page instead of showing a dead list. */
            if (!plugin || !build_own_page(state, plugin, MENU2_OWN_PAGE,
                                           title, parent)) return 0;
            return &state->own_page_menu.page;
        }
        if (page == MENU2_LIST_PAGE) {
            if (!state->decl_list_slot ||
                !build_list_page(state, state->decl_list_slot, state->decl_list_page,
                                 state->decl_list_parent ? state->decl_list_parent : MENU2_OWN_PAGE))
                return 0;
            return &state->list_page_menu.page;
        }
        if (page == MENU2_OPT_PAGE) {
            if (!state->native_opt_place)
                return 0;
            int idx = find_attach_spec(state->native_opt_parent);
            FxZ63AttachedPage *ap = (idx >= 0) ? state->attached_pages[idx] : 0;
            if (!ap || !build_place_option_menu(state, state->native_opt_place,
                                                MENU2_OPT_PAGE, state->native_opt_parent,
                                                &ap->page,
                                                &ap->rows[k_attach_specs[idx].donor_index]))
                return 0;
            return &state->native_opt_menu.page;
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
        if (override_fn) {
            FxNativePage *over = override_fn(state->owner, page);
            if (over) return over;
        }
        if (attach_idx >= 0) {
            FxNativePage *attached = resolve_attached_page(state, (uint32_t)attach_idx);
            if (attached) return attached;
        }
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

                int has_assist = z63_menu2_place_slot(state->owner,
                    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST) != 0;
                if (page == VA_OPTION_PAGE && has_assist && state->monitor_installed) {
                    if (!build_place_option_menu(state, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,
                                                 VA_OPTION_PAGE, MONITOR_PAGE,
                                                 &state->monitor_page,
                                                 &state->monitor_rows[MONITOR_VIEW_ASSIST_ROW]))
                        return 0;
                    return &state->native_opt_menu.page;
                }
            }
            if (state->monitor_installed) {
                FxZ63Menu2Slot *mon_row = z63_menu2_place_slot(state->owner,
                    FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW);
                if (page == MONITOR_PAGE && state->monitor_feature_mask != 0u)
                    return &state->monitor_page;
                if (page == BL_OPTION_PAGE && mon_row) {
                    if (!build_place_option_menu(state, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW,
                                                 BL_OPTION_PAGE, MONITOR_PAGE,
                                                 &state->monitor_page,
                                                 &state->monitor_rows[MONITOR_BL_ROW]))
                        return 0;
                    return &state->native_opt_menu.page;
                }
            }
        }
        if (custom_option_page(page))
            return 0;
        if (state->sound_installed && state->sound_active) {
            FxZ63Menu2Slot *sound_row = z63_menu2_place_slot(state->owner,
                FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW);
            if (sound_row) {
                if (page == SOUND_PAGE_ID) return &state->sound_page;
                if (page == WAV_OPTION_PAGE) {
                    if (!build_place_option_menu(state, FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,
                                                 WAV_OPTION_PAGE, SOUND_PAGE_ID,
                                                 &state->sound_page, &state->sound_rows[1u]))
                        return 0;
                    return &state->native_opt_menu.page;
                }
            }
        }
        if (page == WAV_OPTION_PAGE)
            return 0;
    }
    if (override_fn && owner) {
        FxNativePage *over = override_fn(owner, page);
        if (over) return over;
    }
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
    if (state && (page == PHOTO_CATEGORY_PAGE || page == VIDEO_CATEGORY_PAGE ||
                  page == FOCUS_CATEGORY_PAGE || page == SYSTEM_CATEGORY_PAGE)) {
        if (!enter_category(state, page - PHOTO_CATEGORY_PAGE + 1u)) return 0u;
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && page == FENESTRA_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (state && page == ABOUT_PAGE)
        return about_page(state)
            ? ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page) : 0u;
    if (state && page == MENU2_OWN_PAGE) {
        uint32_t plugin = state->owner->menu2.own_page_owner;
        if (!plugin) return 0u;
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && page == MENU2_LIST_PAGE) {
        if (!state->decl_list_slot) return 0u;
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && page == MENU2_OPT_PAGE) {
        if (!state->native_opt_place) return 0u;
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
        if (state->monitor_installed) {
            int has_assist = z63_menu2_place_slot(state->owner,
                FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST) != 0;
            int has_mon_row = z63_menu2_place_slot(state->owner,
                FX_Z63_MENU_PLACE_NATIVE_MONITOR_ROW) != 0;
            enabled = (page == VA_OPTION_PAGE && has_assist) ||
                      (page == BL_OPTION_PAGE && has_mon_row);
        }
        if (enabled)
            return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    }
    if (state && state->sound_installed && state->sound_active &&
        z63_menu2_place_slot(state->owner, FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW) != 0 &&
        page == WAV_OPTION_PAGE)
        return ((uint64_t (*)(uint32_t, uint32_t))(uintptr_t)0x403be714u)(2u, page);
    if (custom_option_page(page) || page == MENU2_OPT_PAGE ||
        page == WAV_OPTION_PAGE ||
        page == PHOTO_CATEGORY_PAGE || page == VIDEO_CATEGORY_PAGE ||
        page == FOCUS_CATEGORY_PAGE || page == SYSTEM_CATEGORY_PAGE)
        return 0u;
#endif
    if (page == MENU2_OWN_PAGE || page == MENU2_LIST_PAGE || page == MENU2_OPT_PAGE)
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
    /* Pages follow the declared rows when they are next entered. Until then
     * report the rows that entry will show, not the previous build. */
    const int current = state->owner && declared_signature(state) == state->decl_signature;
    const FxNativeMenu *menus[4] = {&state->photo_menu, &state->video_category_menu,
                                    &state->focus_menu, &state->system_menu};
    FxZ63Menu2Slot *rows[Z63_MENU2_ROWS];
    for (uint32_t i = 0u; i < 4u; ++i) {
        uint32_t live = current || !state->owner ? state->decl_cat_count[i]
            : z63_menu2_category(state->owner, i + 1u, rows,
                                 FX_NATIVE_ROWS < Z63_MENU2_ROWS ? FX_NATIVE_ROWS : Z63_MENU2_ROWS);
        if (cat) cat[i] = current ? menus[i]->descriptor.count : live;
        if (decl) decl[i] = live;
    }
}
