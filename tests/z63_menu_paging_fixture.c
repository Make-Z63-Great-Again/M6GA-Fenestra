#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/platform/z63_c201/z63_features.h"
#include "src/platform/common/port_bootpkg.h"
#include "src/platform/z63_c201/native_menus/native_page_override.h"
#include "src/platform/z63_c201/native_menus/menu2_projection.h"

#ifdef FX_CARD_PORT_INPUTS
#define SYSTEM_BUILTINS 11u
#else
#define SYSTEM_BUILTINS 8u
#endif

static FxPortState g_port;
static FxZ63FeatureState g_fs;
static FxNativeMenu g_core;
static FxPtp g_ptp;
static FxStartupService g_startup;
static FxNativePage *g_current;
static FxNativeVisibilityProfile g_vis;
static FxPortHal g_hal;
static FxPortFeatureHooks g_hooks;
static FxNativeRow g_donor_row;
static FxNativeEvent g_nav[4];
static uint32_t g_destination;
static uint32_t g_refreshed;
static FxNativePage *g_last_refresh_page;
static uint8_t g_vis_called[Z63_MENU2_SLOTS];
static uint8_t g_row_visible[Z63_MENU2_SLOTS];
static uint8_t g_arrow_visible[Z63_MENU2_SLOTS];
static uintptr_t g_expected_content;
static int g_check_content;

static void *test_current_page(void) { return g_current; }

static uint32_t g_checked_row, g_checked_on, g_checked_calls;
static void test_reset_check(FxNativePage *page, uint32_t id, uint32_t on) {
    assert(page == &g_fs.list_menu.page);
    ++g_checked_calls;
    if (on) { g_checked_row = id; g_checked_on = on; }
}

static int g_gui_locked;
/* In this fixture the stock N-RAW row and the new percentage have separate value widgets. */
static _Alignas(8) uint32_t g_nraw_value[70], g_rate_value[70];
static unsigned g_rate_aligned;
static void *quality_find(uint32_t row, void *content) {
    assert(g_gui_locked && g_current && content == (void *)g_current->content && row == 0x31b5u);
    return g_nraw_value;
}
static void *quality_child(void *row, uint32_t id) {
    assert(g_gui_locked && id == 0x4dc0u && (row == g_current || row == g_nraw_value));
    return row == g_current ? g_rate_value : g_nraw_value;
}
static void quality_align(void *widget, uint32_t mode) {
    assert(g_gui_locked && widget == g_rate_value && mode == g_nraw_value[6]);
    ++g_rate_aligned;
    g_rate_value[6] = mode;
}
static uint8_t g_widget_enabled[Z63_MENU2_SLOTS];
static int g_config_visible;
static FxNativePage *g_open_during_lock;
void test_gui_lock(void *p) {
    (void)p;
    assert(!g_gui_locked);
    if (g_open_during_lock) {
        /* Navigation finished while the refresh task waited for the GUI. */
        g_fs.projection.pending_ticks = 30u;
        atomic_store(&g_fs.projection.pending_open, (uintptr_t)g_open_during_lock);
        g_open_during_lock = 0;
    }
    g_gui_locked = 1;
}
void test_gui_unlock(void *p) { (void)p; assert(g_gui_locked); g_gui_locked = 0; }
void *test_gui_find_row(uint32_t row, void *content) {
    (void)content;
    assert(g_gui_locked && row - Z63_ROW_M2_BASE < Z63_MENU2_SLOTS);
    return g_current;
}
void test_gui_mark_dirty(void *p, uint32_t dirty) { assert(p == g_current && dirty); }
void test_gui_submit(void *p, uint32_t mask, uint32_t arg) { (void)p; (void)mask; (void)arg; }
FxResult fx_native_text_prepare(const FxNativeTextProfile *profile, FxNativePage *page, uint32_t row,
                                uint32_t label, uint32_t value, int enabled, FxNativeUi *ui) {
    (void)profile; (void)value; (void)ui;
    assert(page == g_current && g_gui_locked && !atomic_load(&g_fs.menu2.lock));
    assert(row - Z63_ROW_M2_BASE < Z63_MENU2_SLOTS && label >= Z63_TEXT_M2_BASE);
    if (profile && profile->value_lookup == (uintptr_t)quality_child && value) {
        g_rate_value[2] = value;
        g_rate_value[3] = 2u;
        g_rate_value[6] = 2u; /* common source-2 text preparation */
    }
    g_widget_enabled[row - Z63_ROW_M2_BASE] = (uint8_t)enabled;
    return FX_OK;
}

const FxPortHal *fx_port_hal(void) { return &g_hal; }
const FxNativeEvent *fx_port_nav_table(const FxPortState *s) { (void)s; return g_nav; }
uint64_t test_navigate_group(uint32_t group, uint32_t id) {
    assert(!atomic_load(&g_fs.menu2.lock) && !g_destination);
    g_destination = (id << 16) | group;
    return 1u;
}
FxPortState *fx_port_state(void) { return &g_port; }
#ifdef FX_CARD_PORT_INPUTS
static FxWorkerWait loader_wait = {.initialized = 1u};
static unsigned wakes;
FxWorkerWait *fx_port_core_loader_wait(FxPortState *s) { assert(s == &g_port); return &loader_wait; }
void fx_worker_wait_signal(void *w) { assert(w == &loader_wait && !g_fs.menu2.lock); ++wakes; }
#endif
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
FxNativeMenu *fx_port_core_menu(FxPortState *s) { (void)s; return &g_core; }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return &g_ptp; }
FxStartupService *fx_port_core_startup(FxPortState *s) { (void)s; return &g_startup; }
static int g_ptp_active;
int fx_port_menu_ptp_active(void) { return g_ptp_active; }
uint32_t fx_port_noop(void *p) { (void)p; return 1u; }
uint32_t fx_port_page_opened(void *p) { (void)p; return 1u; }
uint32_t fx_native_ui_page_close(void *p) { (void)p; return 1u; }
uint32_t fx_port_manage_modules_from(FxPortState *s, const FxNativePage *parent) {
    (void)s; (void)parent; return 1u;
}
uint32_t fx_port_enable_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_reset_settings(void *p) { (void)p; return 1u; }
uint32_t fx_port_usb_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_clear_nvm_action(void *p) { (void)p; return 1u; }
void fx_z63_font_detach(FxPortState *s) { (void)s; }
void fx_linux_revoke(void) {}
void fx_ptp_enable(FxPtp *p, int on) { (void)p; (void)on; }
void fx_z63_module_services_stop_all(void) {}
void fx_z63_rewrite_resume(void) {}
int fx_z63_opengate_can_toggle(void) { return 0; }
int32_t test_card_open(const char *p, uint32_t f, uint32_t a) { abort(); }
uint32_t test_card_read(int32_t fd, void *p, uint32_t n, uint32_t *done) { abort(); }
uint32_t test_card_write(int32_t fd, const void *p, uint32_t n, uint32_t *done, void *x) { abort(); }
uint32_t test_card_close(int32_t fd) { abort(); }
int power_status_refuses(uint32_t kind) { (void)kind; return 0; }
uint32_t test_card_unlink(const char *p) { abort(); }
uint32_t test_card_rename(const char *a, const char *b) { abort(); }
static uint32_t g_level, g_requested;
int fx_z63_nlog_nr_menu_level(uint32_t owner, uint32_t generation, uint32_t *level) {
    assert(owner == 7u && generation == 3u);
    *level = g_level;
    return fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_NLOG_NR);
}
int fx_z63_nlog_nr_apply(uint32_t level) { g_requested = level; return 0; }
static FxNativePage g_stock_setup;
#define CUSTOM_ID 0x3a5u
#define MOCK_PAGES (11u + Z63_DYNAMIC_PAGE_MAX + 3u)
static FxNativePage g_stock_native[MOCK_PAGES];
static FxNativeDescriptor g_stock_native_desc[MOCK_PAGES];
static FxNativeRow g_stock_native_rows[MOCK_PAGES][97];
static uintptr_t g_stock_native_events[MOCK_PAGES][97];

static int find_mock_native(uint32_t id) {
    if (id == 0x33bu) return MOCK_PAGES - 2u;
    if (id == 0x60eu) return MOCK_PAGES - 1u;
    if (id >= CUSTOM_ID && id <= CUSTOM_ID + Z63_DYNAMIC_PAGE_MAX) return 11 + (int)(id - CUSTOM_ID);
    static const uint32_t k_ids[11] = {
        43u, 44u, 45u, 0x10au, 0x116u, 0x117u, 0x193u, 0x92u, 0x266u, 0x16au, 0x2efu
    };
    for (int i = 0; i < 11; ++i)
        if (k_ids[i] == id) return i;
    return -1;
}

FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    if (group == 2u && id == FX_PORT_SETUP_ID) return &g_stock_setup;
    if (group == 2u || group == 1u || group == 3u || group == 15u) {
        int idx = find_mock_native(id);
        if (idx >= 0) return &g_stock_native[idx];
    }
    return 0;
}

static void reset_visibility_log(void) {
    memset(g_vis_called, 0, sizeof(g_vis_called));
    memset(g_row_visible, 0, sizeof(g_row_visible));
    memset(g_arrow_visible, 0, sizeof(g_arrow_visible));
}

static void check_page_content(const FxNativePage *page) {
    if (g_check_content) assert(page && page->content == g_expected_content);
}

FxResult fx_native_row_visibility(const FxNativeVisibilityProfile *profile,
                                  FxNativePage *page, uint32_t row, int visible) {
    assert(profile == &g_vis);
    assert(page == g_current);
    check_page_content(page);
    if (row == g_hal.menu.setup_row_id_fenestra) { g_config_visible = visible; return FX_OK; }
    if (page == &g_fs.list_menu.page) {
        assert(g_gui_locked && !atomic_load(&g_fs.menu2.lock));
        assert(row - Z63_ROW_LIST_BASE < FX_NATIVE_ROWS);
        g_row_visible[row - Z63_ROW_LIST_BASE] = visible != 0;
        return FX_OK;
    }
    assert(row >= Z63_ROW_M2_BASE && row < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS);
    uint32_t idx = row - Z63_ROW_M2_BASE;
    g_vis_called[idx] = 1u;
    g_row_visible[idx] = visible ? 1u : 0u;
    return FX_OK;
}

static unsigned lut_reflows;
FxResult fx_native_row_reflow(const FxNativeLayoutProfile *profile, FxNativePage *page) {
    assert(page == g_current && page == &g_fs.list_menu.page && profile == g_hal.ui.layout);
    assert(g_gui_locked && !atomic_load(&g_fs.menu2.lock) && page->unknown[2]);
    unsigned count = 0u;
    for (unsigned i = 0; i < FX_NATIVE_ROWS; ++i)
        if (g_row_visible[i]) { assert(i == count); ++count; }
    assert(fx_native_page_row_index(page) < count);
    page->count = (uint16_t)count;
    ++lut_reflows;
    return FX_OK;
}

FxResult fx_native_row_arrow(const FxNativeVisibilityProfile *profile,
                             FxNativePage *page, uint32_t row, int submenu) {
    assert(profile == &g_vis);
    assert(page == g_current);
    check_page_content(page);
    assert(row >= Z63_ROW_M2_BASE && row < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS);
    g_arrow_visible[row - Z63_ROW_M2_BASE] = submenu ? 1u : 0u;
    return FX_OK;
}

FxNativeMenuProfile fx_port_make_menu_profile(const FxPortState *s, const FxNativePage *parent,
                                              const FxNativeRow *template_row, uint64_t back) {
    (void)s;
    (void)template_row;
    FxNativeMenuProfile profile;
    memset(&profile, 0, sizeof(profile));
    profile.page = parent ? parent : &g_core.page;
    profile.row = &g_donor_row;
    profile.navigation = g_nav;
    profile.terminal = 2u;
    profile.back_event = g_hal.menu.nav_back_event;
    profile.select_events[0] = 1u;
    profile.select_events[1] = 0xffffu;
    profile.select_events[2] = 0xffffu;
    profile.select_events[3] = 0xffffu;
    profile.stay = FX_PORT_MENU_STAY_SELECTOR;
    profile.back = back;
    return profile;
}

void fx_port_refresh_page(FxPortState *s, FxNativePage *page) {
    ++g_refreshed;
    g_last_refresh_page = page;
    if (s && page && g_current == page) {
        check_page_content(page);
        if (page == &g_fs.list_menu.page) test_gui_lock(0);
        assert(fx_z63_prepare_menu_page(s, page) == (page != &g_fs.list_menu.page));
        if (page == &g_fs.list_menu.page) test_gui_unlock(0);
        check_page_content(page);
    }
}

static void setup_common(void) {
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    memset(&g_core, 0, sizeof(g_core));
    memset(&g_ptp, 0, sizeof(g_ptp));
    g_port.feature_state = &g_fs;
    atomic_store(&g_port.menu_attached, 1u);
    fx_z63_menu_svc_init(&g_fs);
    fx_z63_gate_init(&g_fs);
    atomic_store(&g_fs.gate.booted, 1u);

    g_core.page.identity = UINT32_C(0x00010002);
    g_core.descriptor.header = (uintptr_t)g_core.header;
    g_core.descriptor.rows = (uintptr_t)g_core.rows;
    g_core.descriptor.events = (uintptr_t)g_core.events;
    g_core.descriptor.count = 1u;
    g_core.page.descriptor = (uintptr_t)&g_core.descriptor;
    g_core.page.callbacks = (uintptr_t)g_core.callbacks;

    memset(&g_donor_row, 0, sizeof(g_donor_row));
    memset(g_nav, 0, sizeof(g_nav));
    g_nav[0].event = 1u;
    g_nav[1] = (FxNativeEvent){3u, (uintptr_t)fx_port_noop, 0u, FX_PORT_MENU_BACK_SELECTOR};
    g_nav[2] = (FxNativeEvent){4u, (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop, FX_PORT_MENU_BACK_SELECTOR};
    g_nav[3].event = 2u;

    memset(&g_vis, 0, sizeof(g_vis));
    g_vis.row_bytes = 0x70u;

    memset(&g_hooks, 0, sizeof(g_hooks));
    g_hooks.lookup_page = fx_z63_lookup_page;
    g_hooks.prepare_menu_page = fx_z63_prepare_menu_page;
    g_hooks.row_value = fx_z63_row_value;
    g_hooks.override_core_menu = fx_z63_override_core_menu;

    memset(&g_hal, 0, sizeof(g_hal));
    g_hal.menu.nav_terminal = 2u;
    g_hal.menu.nav_back_event = 3u;
    g_hal.menu.page_close_cb = (uintptr_t)fx_port_noop;
    g_hal.menu.setup_row_id_fenestra = 0x7ff0u;
    g_hal.ui.current_page = test_current_page;
    g_hal.ui.visibility = &g_vis;
    g_hal.features = &g_hooks;

    g_current = 0;
    g_refreshed = 0u;
    g_last_refresh_page = 0;
    g_expected_content = 0u;
    g_check_content = 0;
    g_ptp_active = 0;
    reset_visibility_log();
}

static void put_slot(uint32_t idx, uint32_t place, uint32_t owner, uint32_t control,
                     int32_t order, uint32_t visible) {
    assert(idx < Z63_MENU2_SLOTS);
    FxZ63Menu2Slot *slot = &g_fs.menu2.slots[idx];
    memset(slot, 0, sizeof(*slot));
    slot->in_use = 1u;
    slot->gate_code = idx + 1u;
    slot->owner = owner;
    slot->generation = 1u;
    g_fs.menu2.indexed = 0u;
    slot->place = place;
    slot->control = control;
    slot->order = (uint32_t)order;
    slot->visible = visible ? 1u : 0u;
    slot->enabled = 1u;
    snprintf(slot->id, sizeof(slot->id), "slot_%u", idx);
}

static uint32_t slot_text(uint32_t idx) {
    return Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE;
}

static int slot_from_text(uint32_t text) {
    if (text < Z63_TEXT_M2_BASE) return -1;
    uint32_t offset = text - Z63_TEXT_M2_BASE;
    if (offset % Z63_TEXT_M2_STRIDE) return -1;
    uint32_t idx = offset / Z63_TEXT_M2_STRIDE;
    return idx < Z63_MENU2_SLOTS ? (int)idx : -1;
}

static int find_text_row(const FxNativePage *page, uint32_t text) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    for (uint32_t i = 0u; i < d->count; ++i)
        if (rows[i].word[0] == text) return (int)i;
    return -1;
}

static uint32_t first_dynamic_row(const FxNativePage *page) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    for (uint32_t i = 0u; i < d->count; ++i)
        if (rows[i].word[6] == Z63_ROW_M2_BASE + i) return i;
    return d->count;
}

static void prepare_page(FxNativePage *page, uintptr_t content) {
    g_current = page;
    g_expected_content = content;
    g_check_content = 1;
    page->content = content;
    reset_visibility_log();
    assert(fx_z63_prepare_menu_page(&g_port, page) == 1);
    assert(page->content == content);
}

static uint32_t invoke_select(FxNativePage *page, uint32_t row) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    assert(row < d->count);
    assert(page->identity);
    page->selected = (uint16_t)row;
    page->tail = 0u;
    g_current = page;
    const FxNativeEvent *handler = (const FxNativeEvent *)((const uintptr_t *)d->events)[row];
    assert((handler->event & 65535u) == 1u);
    if (handler->next == Z63_PAGE_OWN || (handler->next == Z63_PAGE_LIST && page != &g_fs.list_menu.page))
        assert(handler->condition && handler->callback == (uintptr_t)fx_port_noop);
    if (handler->condition && !((uint32_t (*)(void *))handler->condition)(0)) return 0u;
    assert(handler->callback != 0u);
    return ((uint32_t (*)(void *))handler->callback)(0);
}

static void save_builtins(const FxNativePage *page, FxNativeRow out[SYSTEM_BUILTINS]) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    for (uint32_t i = 0u; i < SYSTEM_BUILTINS; ++i) out[i] = rows[i];
}

static void check_builtins(const FxNativePage *page, const FxNativeRow saved[SYSTEM_BUILTINS]) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    for (uint32_t i = 0u; i < SYSTEM_BUILTINS; ++i) {
        assert(rows[i].word[0] == saved[i].word[0]);
        assert(rows[i].word[6] == saved[i].word[6]);
        assert(rows[i].word[4] == saved[i].word[4]);
    }
}

static uint32_t collect_page(const FxNativePage *page, uint32_t first, uint8_t seen[Z63_MENU2_SLOTS],
                             uint32_t *total, uint32_t *page_items) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    uint32_t next_row = UINT32_MAX;
    uint32_t prev_count = 0u;
    *page_items = 0u;
    for (uint32_t i = first; i < d->count; ++i) {
        uint32_t row_id = rows[i].word[6];
        assert(row_id == Z63_ROW_M2_BASE + i);
        uint32_t phys = row_id - Z63_ROW_M2_BASE;
        assert(g_vis_called[phys] == 1u);
        uint32_t text = rows[i].word[0];
        if (!g_row_visible[phys]) {
            assert(text == Z63_TEXT_EMPTY);
            continue;
        }
        if (text == Z63_TEXT_LIST_PREV) {
            assert(i == first);
            assert(g_arrow_visible[phys] == 0u);
            ++prev_count;
            continue;
        }
        if (text == Z63_TEXT_LIST_NEXT) {
            assert(next_row == UINT32_MAX);
            assert(g_arrow_visible[phys] == 0u);
            next_row = i;
            continue;
        }
        int slot = slot_from_text(text);
        assert(slot >= 0);
        assert(!seen[slot]);
        seen[slot] = 1u;
        ++(*total);
        ++(*page_items);
    }
    if (g_fs.menu_page[0] > 0u) assert(prev_count == 1u);
    return next_row;
}

static void test_128_rows_with_builtins(void) {
    setup_common();
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i)
        put_slot(i, FX_Z63_MENU_PLACE_CAT_SYSTEM, 1u, FX_Z63_MENU2_CONTROL_TOGGLE,
                 (int32_t)(Z63_MENU2_SLOTS - 1u - i), 1u);

    int handled = 0;
    FxNativePage *page = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_SYSTEM, &handled);
    assert(handled == 1 && page);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    assert(d->count == FX_NATIVE_ROWS);
    assert(first_dynamic_row(page) == SYSTEM_BUILTINS);

    FxNativeRow saved[SYSTEM_BUILTINS];
    save_builtins(page, saved);
#ifdef FX_CARD_PORT_INPUTS
    assert(saved[0].word[6] == 0x7ff8u && (saved[0].word[4] & 0x20800041u) == 0x20800001u && saved[0].word[5] == 0x125eu);
    assert(saved[1].word[6] == 0x7ff7u && (saved[1].word[4] & 0x20800041u) == 0x20800001u && saved[1].word[5] == 0x125eu);
    assert(saved[2].word[6] == Z63_ROW_DEV_MODE && (saved[2].word[4] & 0x20800041u) == 0x20800001u && saved[2].word[5] == 0x125eu);
    assert(saved[3].word[6] == 0x7ff5u && (saved[3].word[4] & 0x20800041u) == 0x20800001u && saved[3].word[5] == 0x125eu);
    assert(saved[4].word[6] == Z63_ROW_STATUS);
    assert(saved[5].word[6] == 0x7ff4u);
    assert(saved[6].word[6] == 0x7ffau && (saved[6].word[4] & 0x20800000u) == 0u);
    assert(saved[7].word[6] == 0x7ffbu);
    assert(saved[8].word[6] == Z63_ROW_RESTORE);
    assert(saved[9].word[6] == 0x7ff9u);
    assert(saved[10].word[6] == Z63_ROW_ABOUT);
#else
    assert(saved[0].word[6] == 0x7ff7u && (saved[0].word[4] & 0x20800041u) == 0x20800001u && saved[0].word[5] == 0x125eu);
    assert(saved[1].word[6] == Z63_ROW_DEV_MODE && (saved[1].word[4] & 0x20800041u) == 0x20800001u && saved[1].word[5] == 0x125eu);
    assert(saved[2].word[6] == 0x7ff5u && (saved[2].word[4] & 0x20800041u) == 0x20800001u && saved[2].word[5] == 0x125eu);
    assert(saved[3].word[6] == Z63_ROW_STATUS);
    assert(saved[4].word[6] == 0x7ff4u);
    assert(saved[5].word[6] == Z63_ROW_RESTORE);
    assert(saved[6].word[6] == 0x7ff9u);
    assert(saved[7].word[6] == Z63_ROW_ABOUT);
#endif

    const uintptr_t content = (uintptr_t)0x12345678u;
    prepare_page(page, content);
    check_builtins(page, saved);
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    const uint32_t first_text = rows[SYSTEM_BUILTINS].word[0];
    assert(slot_from_text(first_text) == (int)(Z63_MENU2_SLOTS - 1u));
    assert(g_row_visible[first_dynamic_row(page) - 0u] == 1u);
    assert(first_dynamic_row(page) == SYSTEM_BUILTINS);

    uint8_t seen[Z63_MENU2_SLOTS];
    memset(seen, 0, sizeof(seen));
    uint32_t total = 0u;
    uint32_t page_items = 0u;
    uint32_t page_index = 0u;
    uint32_t pages = 0u;

    for (;;) {
        assert(g_fs.menu_page[3] == page_index);
        assert(page->content == content);
        check_builtins(page, saved);
        uint32_t next_row = collect_page(page, SYSTEM_BUILTINS, seen, &total, &page_items);
        assert(page_items > 0u);
        ++pages;
        if (next_row == UINT32_MAX) break;

        uint32_t expected = page_index + 1u;
        reset_visibility_log();
        g_current = page;
        g_expected_content = content;
        g_check_content = 1;
        invoke_select(page, next_row);
        assert(g_fs.menu_page[3] == expected);
        assert(page->content == content);
        page_index = expected;
        const FxNativeRow *next_rows = (const FxNativeRow *)d->rows;
        assert(next_rows[SYSTEM_BUILTINS].word[0] == Z63_TEXT_LIST_PREV);
    }

    assert(pages >= 2u);
    assert(total == Z63_MENU2_SLOTS);
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) assert(seen[i] == 1u);

    while (g_fs.menu_page[3] > 0u) {
        const FxNativeRow *current_rows = (const FxNativeRow *)d->rows;
        assert(current_rows[SYSTEM_BUILTINS].word[0] == Z63_TEXT_LIST_PREV);
        uint32_t expected = g_fs.menu_page[3] - 1u;
        reset_visibility_log();
        g_current = page;
        g_expected_content = content;
        g_check_content = 1;
        invoke_select(page, SYSTEM_BUILTINS);
        assert(g_fs.menu_page[3] == expected);
        assert(page->content == content);
        check_builtins(page, saved);
    }

    const FxNativeRow *final_rows = (const FxNativeRow *)d->rows;
    assert(final_rows[SYSTEM_BUILTINS].word[0] == first_text);
    assert(find_text_row(page, Z63_TEXT_LIST_PREV) < 0);
    assert(find_text_row(page, Z63_TEXT_LIST_NEXT) >= 0);
}

static void test_registry_busy_keeps_page(void) {
    const uint32_t ids[] = {Z63_PAGE_CAT_PHOTO, Z63_PAGE_CAT_SYSTEM, Z63_PAGE_OWN};
    const uint32_t places[] = {FX_Z63_MENU_PLACE_CAT_PHOTO, FX_Z63_MENU_PLACE_CAT_SYSTEM,
                               FX_Z63_MENU_PLACE_OWN_PAGE};
    for (unsigned c = 0; c < 3; ++c) {
        setup_common();
        g_fs.menu2.own_page_owner = 11u;
        for (uint32_t i = 0; i < 40; ++i)
            put_slot(i, places[c], 11u, FX_Z63_MENU2_CONTROL_TOGGLE, (int32_t)i, 1u);
        int handled = 0;
        FxNativePage *page = fx_z63_lookup_page(&g_port, 2u, ids[c], &handled);
        assert(page && handled);
        prepare_page(page, 77u);
        int next = find_text_row(page, Z63_TEXT_LIST_NEXT);
        assert(next >= 0 && invoke_select(page, (uint32_t)next));
        int prev = find_text_row(page, Z63_TEXT_LIST_PREV);
        assert(prev >= 0);
        atomic_store(&g_fs.menu2.dirty, 1u);
        atomic_store(&g_fs.menu2.lock, 1u);
        fx_z63_refresh_pending_menu(&g_port);
        assert(g_fs.menu2.dirty && find_text_row(page, Z63_TEXT_LIST_PREV) == prev);
        atomic_store(&g_fs.menu2.lock, 0u);
        uint32_t before = g_refreshed;
        fx_z63_refresh_pending_menu(&g_port);
        assert(!g_fs.menu2.dirty && g_refreshed == before + 1u);
        assert(find_text_row(page, Z63_TEXT_LIST_PREV) == prev);
    }
}

static void test_dirty_hidden_and_row_values(void) {
    setup_common();
    for (uint32_t i = 0u; i < 40u; ++i)
        put_slot(i, FX_Z63_MENU_PLACE_CAT_PHOTO, 2u, FX_Z63_MENU2_CONTROL_TOGGLE, (int32_t)i, 1u);

    int handled = 0;
    FxNativePage *page = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_PHOTO, &handled);
    assert(handled == 1 && page);
    const uintptr_t content = (uintptr_t)0x22334455u;
    prepare_page(page, content);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    assert(first_dynamic_row(page) == 0u);
    assert(slot_from_text(rows[0].word[0]) == 0);

    int next_row = find_text_row(page, Z63_TEXT_LIST_NEXT);
    assert(next_row >= 0);
    reset_visibility_log();
    g_current = page;
    g_expected_content = content;
    g_check_content = 1;
    invoke_select(page, (uint32_t)next_row);
    assert(g_fs.menu_page[0] == 1u);
    assert(page->content == content);

    /* Hiding and reordering slots must clamp the old page and refresh current widgets. */
    for (uint32_t i = 0u; i < 40u; ++i) {
        FxZ63Menu2Slot *slot = &g_fs.menu2.slots[i];
        slot->visible = (i >= 5u && i < 10u) ? 1u : 0u;
        if (slot->visible) slot->order = i - 5u;
    }
    g_fs.menu2.slots[5].visible = 0u; /* four visible remain after the initial clamp pass */
    atomic_store(&g_fs.menu2.dirty, 1u);
    uint32_t before = g_refreshed;
    reset_visibility_log();
    g_current = page;
    g_expected_content = content;
    g_check_content = 1;
    fx_z63_refresh_pending_menu(&g_port);
    assert(atomic_load(&g_fs.menu2.dirty) == 0u);
    assert(g_refreshed == before + 1u);
    assert(g_last_refresh_page == page);
    assert(g_fs.menu_page[0] == 0u);
    assert(page->content == content);
    assert(find_text_row(page, Z63_TEXT_LIST_PREV) < 0);
    assert(find_text_row(page, Z63_TEXT_LIST_NEXT) < 0);

    const FxNativeRow *refreshed = (const FxNativeRow *)d->rows;
    uint8_t visible_items = 0u;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t row_id = refreshed[i].word[6];
        assert(row_id == Z63_ROW_M2_BASE + i);
        if (g_row_visible[i]) {
            int slot = slot_from_text(refreshed[i].word[0]);
            assert(slot >= 6 && slot <= 9);
            ++visible_items;
        } else {
            assert(refreshed[i].word[0] == Z63_TEXT_EMPTY);
        }
    }
    assert(visible_items == 4u);

    /* row_value follows the row's current text-to-slot mapping and stays disabled for hidden rows. */
    int enabled = -1;
    int row_handled = 0;
    uint32_t row_id = refreshed[0].word[6];
    (void)fx_z63_row_value(&g_port, page, row_id, &enabled, &row_handled);
    assert(row_handled == 1 && enabled == 1);
    int shown_slot = slot_from_text(refreshed[0].word[0]);
    assert(shown_slot >= 6);
    g_fs.menu2.slots[shown_slot].visible = 0u;
    enabled = -1;
    row_handled = 0;
    (void)fx_z63_row_value(&g_port, page, row_id, &enabled, &row_handled);
    assert(row_handled == 1 && enabled == 0);
    g_fs.menu2.slots[shown_slot].visible = 1u;

    uint32_t unused_row = FX_NATIVE_ROWS - 1u;
    assert(g_row_visible[unused_row] == 0u);
    enabled = -1;
    row_handled = 0;
    (void)fx_z63_row_value(&g_port, page, Z63_ROW_M2_BASE + unused_row, &enabled, &row_handled);
    assert(row_handled == 1 && enabled == 0);

    /* A dirty flag clears even when the current page is not an owned menu page, without refresh. */
    g_current = &g_core.page;
    atomic_store(&g_fs.menu2.dirty, 1u);
    before = g_refreshed;
    fx_z63_refresh_pending_menu(&g_port);
    assert(atomic_load(&g_fs.menu2.dirty) == 0u);
    assert(g_refreshed == before);
}

static void check_back(FxNativePage *page, const FxNativePage *parent) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    assert((page->identity & 65535u) == 2u && d->count);
    g_current = page;
    for (uint32_t i = 0; i < d->count; ++i) {
        const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[i];
        for (uint32_t k = 1u; k <= 2u; ++k) {
            assert(ev[k].event == g_nav[k].event && ev[k].condition == g_nav[k].condition);
            g_destination = 0u;
            ((uint32_t (*)(void *))ev[k].callback)(0);
            if (ev[k].next != FX_PORT_MENU_STAY_SELECTOR) {
                assert(!g_destination && ev[k].callback == g_nav[k].callback);
                g_destination = ((uint32_t)ev[k].next << 16) | 2u;
            }
            assert(g_destination == parent->identity);
        }
    }
}

static uint32_t own_title(void) {
    uint32_t id;
    memcpy(&id, g_fs.own_menu.header + 68u, sizeof(id));
    return id;
}

static void test_rebind_subpage_and_list(void) {
    setup_common();
    put_slot(0u, FX_Z63_MENU_PLACE_CAT_PHOTO, 11u, FX_Z63_MENU2_CONTROL_SUBPAGE, 0, 1u);
    put_slot(1u, FX_Z63_MENU_PLACE_CAT_PHOTO, 22u, FX_Z63_MENU2_CONTROL_SUBPAGE, 1, 1u);
    put_slot(2u, FX_Z63_MENU_PLACE_CAT_PHOTO, 1u, FX_Z63_MENU2_CONTROL_LIST, 2, 1u);
    put_slot(3u, FX_Z63_MENU_PLACE_CAT_PHOTO, 1u, FX_Z63_MENU2_CONTROL_LIST, 3, 1u);
    g_fs.menu2.slots[2].list_total = 12u;
    g_fs.menu2.slots[3].list_total = 2u;

    int handled = 0;
    FxNativePage *photo = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_PHOTO, &handled);
    assert(handled == 1 && photo);
    const uintptr_t photo_content = (uintptr_t)0x33445566u;
    prepare_page(photo, photo_content);
    const FxNativeDescriptor *pd = (const FxNativeDescriptor *)photo->descriptor;
    const FxNativeRow *prows = (const FxNativeRow *)pd->rows;
    assert(slot_from_text(prows[0].word[0]) == 0);
    assert(slot_from_text(prows[1].word[0]) == 1);
    assert(slot_from_text(prows[2].word[0]) == 2);
    assert(slot_from_text(prows[3].word[0]) == 3);
    assert(g_arrow_visible[0] == 1u && g_arrow_visible[1] == 1u);
    assert(g_arrow_visible[2] == 1u && g_arrow_visible[3] == 1u);

    /* First subpage binds owner 11 and builds the stable own-menu page once. */
    reset_visibility_log();
    g_current = photo;
    g_expected_content = photo_content;
    g_check_content = 1;
    invoke_select(photo, 0u);
    assert(g_fs.menu2.own_page_owner == 11u);
    assert(g_fs.menu_page[7] == 0u);
    assert(g_fs.own_built == 0u);
    assert(photo->content == photo_content);

    put_slot(10u, FX_Z63_MENU_PLACE_OWN_PAGE, 11u, FX_Z63_MENU2_CONTROL_TOGGLE, 0, 1u);
    put_slot(11u, FX_Z63_MENU_PLACE_OWN_PAGE, 11u, FX_Z63_MENU2_CONTROL_TOGGLE, 1, 1u);
    put_slot(12u, FX_Z63_MENU_PLACE_OWN_PAGE, 22u, FX_Z63_MENU2_CONTROL_TOGGLE, 0, 1u);
    put_slot(13u, FX_Z63_MENU_PLACE_OWN_PAGE, 22u, FX_Z63_MENU2_CONTROL_TOGGLE, 1, 1u);

    handled = 0;
    FxNativePage *own = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &handled);
    assert(handled == 1 && own && own == &g_fs.own_menu.page);
    assert(own_title() == slot_text(0u));
    check_back(own, photo);
    const uintptr_t own_content = (uintptr_t)0x44556677u;
    prepare_page(own, own_content);
    const FxNativeDescriptor *od = (const FxNativeDescriptor *)own->descriptor;
    const FxNativeRow *orows = (const FxNativeRow *)od->rows;
    assert(slot_from_text(orows[0].word[0]) == 10);
    assert(slot_from_text(orows[1].word[0]) == 11);
    assert(g_row_visible[2] == 0u && g_row_visible[3] == 0u);

    /* Rebinding to owner 22 reuses the stable page/widget content. */
    prepare_page(photo, photo_content);
    reset_visibility_log();
    g_current = photo;
    g_expected_content = photo_content;
    g_check_content = 1;
    invoke_select(photo, 1u);
    assert(g_fs.menu2.own_page_owner == 22u);
    assert(g_fs.menu_page[7] == 0u);
    assert(g_fs.own_built == 1u);
    assert(own == &g_fs.own_menu.page);
    assert(own->content == own_content);
    prepare_page(own, own_content);
    assert(own_title() == slot_text(1u));
    orows = (const FxNativeRow *)od->rows;
    assert(slot_from_text(orows[0].word[0]) == 12);
    assert(slot_from_text(orows[1].word[0]) == 13);
    assert(g_row_visible[2] == 0u && g_row_visible[3] == 0u);

    atomic_store(&g_fs.menu2.dirty, 1u);
    uint32_t before_refresh = g_refreshed;
    reset_visibility_log();
    g_current = own;
    g_expected_content = own_content;
    g_check_content = 1;
    fx_z63_refresh_pending_menu(&g_port);
    assert(atomic_load(&g_fs.menu2.dirty) == 0u);
    assert(g_refreshed == before_refresh + 1u);
    assert(g_last_refresh_page == own);
    assert(own->content == own_content);

    /* First list binding builds from the new slot and retains its parent page. */
    prepare_page(photo, photo_content);
    reset_visibility_log();
    g_current = photo;
    g_expected_content = photo_content;
    g_check_content = 1;
    invoke_select(photo, 2u);
    assert(g_fs.menu2.list_slot_idx == 2u);
    assert(g_fs.menu2.list_page == 0u);
    assert(g_fs.menu2.list_parent == (photo->identity >> 16));
    assert(g_fs.list_built == 0u);
    assert(photo->content == photo_content);

    handled = 0;
    FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
    assert(handled == 1 && list && list == &g_fs.list_menu.page);
    check_back(list, photo);
    const FxNativeDescriptor *ld = (const FxNativeDescriptor *)list->descriptor;
    const FxNativeRow *lrows = (const FxNativeRow *)ld->rows;
    assert(ld->count == 11u);
    assert(lrows[0].word[0] == Z63_TEXT_LIST_BASE);
    assert(lrows[9].word[0] == Z63_TEXT_LIST_BASE + 9u);
    assert(lrows[10].word[0] == Z63_TEXT_LIST_NEXT);

    /* The active list selection is marked via native reset_check, and paging keeps its page. */
    {
        FxNativeLayoutProfile layout = {0};
        uint64_t native_rows[2] = {0};
        layout.reset_check = (uintptr_t)test_reset_check;
        g_hal.ui.layout = &layout;
        g_fs.menu2.slots[g_fs.menu2.list_slot_idx].list_selected = 11u;
        g_fs.menu2.list_page = 0u;
        g_fs.list_built = 0u;
        g_checked_calls = g_checked_on = 0u;
        list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
        assert(g_checked_calls == 0u); /* lookup precedes native page initialization */
        g_current = list;
        assert(fx_z63_prepare_menu_page(&g_port, list) == 0);
        assert(g_checked_calls == 0u); /* no native check objects yet */
        list->unknown[2] = (uintptr_t)native_rows;
        g_current = photo;
        assert(fx_z63_prepare_menu_page(&g_port, list) == 0);
        assert(g_checked_calls == 0u); /* a different page is current */
        g_current = list;
        assert(fx_z63_prepare_menu_page(&g_port, list) == 0);
        assert(g_checked_calls == 10u && g_checked_on == 0u);
        g_fs.menu2.list_page = 1u;
        g_fs.list_built = 0u;
        list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
        g_checked_calls = g_checked_on = 0u;
        list->unknown[2] = (uintptr_t)native_rows;
        assert(fx_z63_prepare_menu_page(&g_port, list) == 0);
        assert(g_checked_row == Z63_ROW_LIST_BASE + 11u && g_checked_on == 1u);
        g_hal.ui.layout = 0;
        g_fs.menu2.list_page = 0u;
        g_fs.list_built = 0u;
        list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
    }

    /* List next/prev pages rebuild and return to the original item. */
    g_current = list;
    invoke_select(list, 10u);
    assert(g_fs.menu2.list_page == 1u);
    assert(g_fs.list_built == 0u);
    handled = 0;
    list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
    assert(handled == 1 && list == &g_fs.list_menu.page);
    ld = (const FxNativeDescriptor *)list->descriptor;
    lrows = (const FxNativeRow *)ld->rows;
    assert(ld->count == 3u);
    assert(lrows[0].word[0] == Z63_TEXT_LIST_PREV);
    assert(lrows[1].word[0] == Z63_TEXT_LIST_BASE + 10u);
    assert(lrows[2].word[0] == Z63_TEXT_LIST_BASE + 11u);
    check_back(list, photo);
    g_current = list;
    invoke_select(list, 0u);
    assert(g_fs.menu2.list_page == 0u);
    assert(g_fs.list_built == 0u);
    handled = 0;
    list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
    assert(handled == 1 && list == &g_fs.list_menu.page);
    ld = (const FxNativeDescriptor *)list->descriptor;
    lrows = (const FxNativeRow *)ld->rows;
    assert(lrows[0].word[0] == Z63_TEXT_LIST_BASE);

    /* Rebinding to a second list slot selects its own item count and empty navigation edges. */
    prepare_page(photo, photo_content);
    reset_visibility_log();
    g_current = photo;
    g_expected_content = photo_content;
    g_check_content = 1;
    invoke_select(photo, 3u);
    assert(g_fs.menu2.list_slot_idx == 3u);
    assert(g_fs.menu2.list_page == 0u);
    assert(g_fs.list_built == 0u);
    assert(photo->content == photo_content);
    handled = 0;
    list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &handled);
    assert(handled == 1 && list == &g_fs.list_menu.page);
    ld = (const FxNativeDescriptor *)list->descriptor;
    lrows = (const FxNativeRow *)ld->rows;
    assert(ld->count == 2u);
    assert(lrows[0].word[0] == Z63_TEXT_LIST_BASE);
    assert(lrows[1].word[0] == Z63_TEXT_LIST_BASE + 1u);
    assert(find_text_row(list, Z63_TEXT_LIST_PREV) < 0);
    assert(find_text_row(list, Z63_TEXT_LIST_NEXT) < 0);

    /* A replacement in the same slot must not rename the retained page. */
    g_fs.menu2.slots[1].token = 72u;
    uint64_t cookie = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 72u, &cookie, 0, 0) == FX_OK);
    put_slot(1u, FX_Z63_MENU_PLACE_NATIVE_SETUP, 33u, FX_Z63_MENU2_CONTROL_TOGGLE, 0, 1u);
    prepare_page(own, own_content);
    assert(own_title() == Z63_TEXT_EMPTY);
}

static uint32_t register_owned_row(const char *id, uint32_t place, uint32_t options, uint32_t owner_id) {
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .place = place,
        .control = options ? FX_Z63_MENU2_CONTROL_CHOICE : FX_Z63_MENU2_CONTROL_TOGGLE,
        .option_count = options, .enabled = 1u, .visible = 1u};
    strcpy(row.id, id);
    for (uint32_t i = 0u; i < options; ++i) row.options[i][0] = (uint16_t)('0' + i);
    row.help_zh[0] = 'H';
    FxPlatformOwner owner = {.owner = owner_id, .generation = 3u};
    FxServiceRequest q = {.bytes = sizeof(row)};
    FxServiceReply a = {0};
    uint64_t cookie = 1u;
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    memcpy(q.data, &row, sizeof(row));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner, 42u, &cookie, &q, &a) == FX_OK);
    return (uint32_t)a.value[0];
}

static uint32_t register_row(const char *id, uint32_t place, uint32_t options) {
    return register_owned_row(id, place, options, 7u);
}

#include "src/platform/z63_c201/module_services/ms_addrs.h"
static uint8_t scene_movie, scene_ready;
static uint32_t scene_recording, scene_starts;
int fx_z63_app_ready(void) { return scene_ready; }
uint32_t fx_z63_recording_phase(void) { return scene_recording; }
const volatile uint8_t *fx_test_view(uint64_t addr, uint64_t bytes) {
    static uint8_t shooting = 1;
    static uint32_t pipeline = 2;
    if (addr == Z63_GRID_MODE_ADDR && bytes == 1) return &scene_movie;
    if (addr == Z63_DS_SHOOTING_SCREEN && bytes == 1) return &shooting;
    if (addr == Z63_DS_PIPE_STATE && bytes == 4) return (uint8_t *)&pipeline;
    return 0;
}
static FxResult start_scene(FxPortState *s, uint32_t i, uint32_t ticket, FxDemandCheck valid) {
    assert(i == 6u && valid(s, i, ticket));
    if (++scene_starts == 1) {
        scene_recording = 1u;
        assert(!valid(s, i, ticket));
        return FX_INTERRUPTED;
    }
    s->deferred_slots &= ~(UINT64_C(1) << i);
    return FX_OK;
}
static uint64_t test_session;
static uint32_t attempts, cancel_request;
uint64_t fx_z63_debug_session(void) { return test_session; }
static FxResult start_requested(FxPortState *s, uint32_t i, uint32_t ticket, FxDemandCheck valid) {
    assert(s == &g_port && valid(s, i, ticket));
    assert(i == 0u || i == 3u);
    ++attempts;
    if (cancel_request) {
        if (i == 0u) {
            FxNativePage other = {0}, *origin = g_current;
            g_current = &other;
            assert(!valid(s, i, ticket)); /* Left while the package was open. */
            g_current = origin;
            fx_z63_pixel_request(0);
        }
        else ++test_session;
        assert(!valid(s, i, ticket));
        return FX_INTERRUPTED;
    }
    if (attempts == 2) return FX_BUDGET;
    assert(s->deferred_slots & (UINT64_C(1) << i));
    s->deferred_slots &= ~(UINT64_C(1) << i);
    return FX_OK;
}

static void test_static_switches(void) {
    setup_common();
    static const struct { const char *stem, *key; uint32_t place; } cases[] = {
        {"pixshift", "pixel_shift", 1}, {"cfgmenu", "cfgmenu", 4}, {"safefmt", "safe_format", 4},
        {"dbgbrdg", "debug_bridge", 19}, {"afoverly", "af_subject_overlay", 3},
        {"gridunlk", "grid_unlock", 18}, {"nrawtier", "nraw_tier", 2},
    };
    uint8_t rows[7][384] = {0};
    for (unsigned i = 0; i < 7; ++i) {
        strcpy((char *)rows[i], cases[i].stem);
        snprintf((char *)rows[i] + 16, 32, "%s%s", i == 4 ? "" : "org.m6ga.", cases[i].key);
        strcpy((char *)rows[i] + 48, cases[i].key);
        memcpy(rows[i] + 80, &cases[i].place, 4);
        rows[i][88] = 1; rows[i][92] = 'T'; rows[i][188] = 'H';
    }
    uint64_t launch = UINT64_MAX;
    rows[6][48] = 'X';
    assert(fx_z63_install_switches(&g_port, *rows, 7, &launch) == FX_INTEGRITY);
    assert(!g_fs.menu2.catalog_count && !g_fs.menu2.slots[0].in_use);
    rows[6][48] = 'n';
    g_fs.gate.enabled_mask = UINT64_C(0x01dfffff);
    g_fs.gate.master_only = 1u;
    assert(fx_z63_install_switches(&g_port, *rows, 7, &launch) == FX_OK && !launch);
    assert(g_fs.gate.enabled_mask == Z63_GATE_DEFAULT_MASK);
    g_fs.gate.master_only = 0u;
    rows[0][380] = 2;
    assert(fx_z63_install_switches(&g_port, *rows, 7, &launch) == FX_INTEGRITY);
    rows[0][380] = 1; rows[3][380] = 2;
    assert(!fx_z63_install_switches(&g_port, *rows, 7, &launch) && !launch && !g_port.deferred_slots);
    assert(!fx_z63_pixel_pending());
    g_fs.gate.enabled_mask |= (UINT64_C(1) << 23) | (UINT64_C(1) << 41);
    assert(!fx_z63_install_switches(&g_port, *rows, 7, &launch) && !launch && g_port.deferred_slots == 9);
    assert(fx_z63_pixel_pending() == 1);
    test_session = 0; g_fs.gate.dev_mode = 1;
    fx_z63_demand_tick(&g_port, start_requested);
    assert(!attempts);
    g_fs.gate.dev_mode = 0;
    fx_z63_pixel_request(1); fx_z63_pixel_request(1);
    assert(fx_z63_pixel_pending() == 2);
    cancel_request = 1;
    fx_z63_demand_tick(&g_port, start_requested);
    assert(attempts == 1 && fx_z63_pixel_pending() == 1);
    cancel_request = 0;
    fx_z63_pixel_request(1);
    fx_z63_demand_tick(&g_port, start_requested);
    fx_z63_demand_tick(&g_port, start_requested);
    assert(attempts == 2 && fx_z63_pixel_pending() == 3);
    fx_z63_pixel_request(1);
    fx_z63_demand_tick(&g_port, start_requested);
    fx_z63_pixel_request(0); fx_z63_pixel_request(1);
    fx_z63_demand_tick(&g_port, start_requested);
    assert(attempts == 3 && g_port.deferred_slots == 8);
    test_session = 75; cancel_request = 1;
    fx_z63_demand_tick(&g_port, start_requested);
    assert(attempts == 4 && g_port.deferred_slots == 8);
    cancel_request = 0;
    fx_z63_demand_tick(&g_port, start_requested);
    fx_z63_demand_tick(&g_port, start_requested);
    assert(attempts == 5 && !g_port.deferred_slots);
    g_fs.gate.dev_mode = 0; test_session = 0;
    rows[0][380] = FX_BOOTPKG_PIXEL_IDLE; rows[3][380] = FX_BOOTPKG_USB_IDLE;
    rows[5][380] = FX_BOOTPKG_SCENE;
    assert(fx_z63_install_switches(&g_port, *rows, 7, &launch) == FX_INTEGRITY); /* grid stays resident */
    rows[5][380] = 0; rows[4][380] = rows[6][380] = FX_BOOTPKG_SCENE;
    g_fs.gate.enabled_mask |= (UINT64_C(1) << 22) | (UINT64_C(1) << 7);
    scene_ready = 1u;
    assert(!fx_z63_install_switches(&g_port, *rows, 7, &launch));
    assert(launch == 16 && g_port.deferred_slots == 73 && g_port.reclaim_slots == 9);
    scene_movie = 1;
    fx_z63_demand_tick(&g_port, start_scene);
    assert(scene_starts == 1 && scene_recording && g_port.deferred_slots == 73);
    fx_z63_demand_tick(&g_port, start_scene);
    scene_recording = 0;
    for (unsigned i = 0; i < 100; ++i) {
        scene_movie = (uint8_t)(i & 1u);
        fx_z63_demand_tick(&g_port, start_scene);
    }
    assert(scene_starts == 2 && g_port.deferred_slots == 9);
    assert(!fx_z63_install_switches(&g_port, *rows, 7, &launch));
    assert(launch == 64 && g_port.deferred_slots == 25);
    g_fs.gate.enabled_mask &= ~((UINT64_C(1) << 22) | (UINT64_C(1) << 7));
    scene_ready = rows[4][380] = rows[6][380] = 0;
    rows[0][380] = rows[3][380] = 0;
    assert(!fx_z63_install_switches(&g_port, *rows, 7, &launch) && launch == 9);
    g_fs.gate.enabled_mask = Z63_GATE_DEFAULT_MASK;
    assert(!fx_z63_install_switches(&g_port, *rows, 7, &launch) && !launch);
    int handled = 0;
    FxNativePage *page = fx_z63_lookup_page(&g_port, 2, Z63_PAGE_CAT_PHOTO, &handled);
    assert(handled && page);
    prepare_page(page, 99u);
    assert(find_text_row(page, slot_text(0)) == 0);
#ifdef FX_CARD_PORT_INPUTS
    wakes = 0;
#endif
    assert(invoke_select(page, 0) && g_fs.gate.dirty);
#ifdef FX_CARD_PORT_INPUTS
    assert(wakes == 1);
#endif
    assert(g_fs.gate.next_mask == (Z63_GATE_DEFAULT_MASK | (UINT64_C(1) << 23)));
    assert(g_fs.gate.enabled_mask == Z63_GATE_DEFAULT_MASK && !g_fs.menu2.slots[0].event_count);
    assert(invoke_select(page, 0) && g_fs.gate.next_mask == Z63_GATE_DEFAULT_MASK);
    assert(!g_fs.gate.dev_mode && fx_z63_gate_safe_format(&g_port, 0));
    g_fs.gate.enabled_mask |= (UINT64_C(1) << 45) | (UINT64_C(1) << 7) | 2u;
    g_fs.gate.master_on = 0;
    assert(fx_z63_install_switches(&g_port, *rows, 7, &launch) == FX_OK && !launch);
    g_fs.gate.master_on = 1;
    assert(fx_z63_install_switches(&g_port, *rows, 7, &launch) == FX_OK && launch == 0x60u);
    memset(rows, 0, sizeof(rows));
    assert(g_fs.menu2.slots[6].title[0][0] == 'T' && g_fs.menu2.slots[6].help[0][0] == 'H');
    FxZ63Menu2Slot *shown[3];
    uint32_t handle = register_row("nraw.gate", FX_Z63_MENU_PLACE_CAT_VIDEO, 0);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_VIDEO, shown, 3) == 1);
    assert(shown[0] == &g_fs.menu2.slots[handle - 1]);
    assert(!shown[0]->event_count && !shown[0]->value); /* No replay of an enable after registration. */
    assert(fx_z63_dispatch_m2_locked(&g_fs, page, handle - 1));
    assert(shown[0]->event_count == 1 && shown[0]->events[0].value == 1);
    assert(fx_z63_dispatch_m2_locked(&g_fs, page, handle - 1));
    assert(shown[0]->event_count == 2 && !shown[0]->events[1].value);
    assert(!(g_fs.gate.next_mask & (UINT64_C(1) << 7)));
    register_row("nraw.level", FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW, 2);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW, shown, 3) == 1);
    uint64_t cookie = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_VIDEO, shown, 3) == 1);
    assert(shown[0] == &g_fs.menu2.slots[6] && !shown[0]->value);
    assert(fx_z63_dispatch_m2_locked(&g_fs, page, 6) && shown[0]->value);
    assert(!fx_z63_gate_restore_factory(&g_port) && !shown[0]->value && !g_fs.gate.next_mask);
}

static void test_movie_rate_group(void) {
    const uint64_t nraw = UINT64_C(1) << 7, rate = UINT64_C(1) << 52, both = nraw | rate;
    const uint32_t video = FX_Z63_MENU_PLACE_CAT_VIDEO;
    const char *stem[] = {"vidrate", "cfgmenu", "nrawtier"};
    const char *id[] = {"vidrate", "cfgmenu", "nraw_tier"};
    uint8_t rows[3][384] = {0};
    for (uint32_t i = 0; i < 3; ++i) {
        strcpy((char *)rows[i], stem[i]);
        snprintf((char *)rows[i] + 16, 32, "org.m6ga.%s", id[i]);
        strcpy((char *)rows[i] + 48, id[i]);
        rows[i][80] = i == 1 ? FX_Z63_MENU_PLACE_CAT_SYSTEM : video;
        rows[i][88] = 1; rows[i][92] = 'T';
        if (i != 1) rows[i][380] = FX_BOOTPKG_SCENE;
    }
    uint64_t launch;
    FxZ63Menu2Slot *shown[4];
    const uint64_t prior[] = {0, nraw, rate, both};
    scene_ready = scene_movie = 1;
    for (unsigned k = 0; k < 4; ++k) {
        setup_common();
        g_fs.gate.enabled_mask = Z63_GATE_DEFAULT_MASK | prior[k];
        g_fs.gate.restore_mask = prior[k] & rate;
        assert(fx_z63_install_switches(&g_port, *rows, 3, &launch) == FX_OK);
        assert(launch == (k == 3 ? 5u : 0u));
        assert(g_fs.gate.next_mask == (Z63_GATE_DEFAULT_MASK | (k == 3 ? both : 0)));
        assert(g_fs.gate.enabled_mask == g_fs.gate.next_mask);
        assert(fx_z63_menu2_place_slots(&g_fs, video, shown, 4) == 1);
        assert(shown[0] == &g_fs.menu2.slots[0] && shown[0]->value == (k == 3));
        assert(!fx_z63_toggle_locked(&g_fs, 2)); /* No independent hidden edge. */
        if (k == 3) break;
        assert(fx_z63_dispatch_m2_locked(&g_fs, 0, 0));
        assert(g_fs.gate.next_mask == (Z63_GATE_DEFAULT_MASK | both));
        assert(g_fs.switch_pending == 5 && g_fs.gate.dirty);
        assert(fx_z63_dispatch_m2_locked(&g_fs, 0, 0));
        assert(g_fs.gate.next_mask == Z63_GATE_DEFAULT_MASK);
    }
    /* Both cold starts must receive ON. A saved private NRT1 OFF loses to this event. */
    uint32_t nr = register_owned_row("nrawtier.gate", video, 0, 3) - 1;
    assert(fx_z63_menu2_place_slots(&g_fs, video, shown, 4) == 1 && shown[0] == g_fs.menu2.slots);
    uint32_t vr = register_owned_row("vidrate.gate", video, 0, 1) - 1;
    FxZ63Menu2Slot *a = &g_fs.menu2.slots[nr], *b = &g_fs.menu2.slots[vr];
    assert(a->visible && b->visible && a->gate_code != b->gate_code);
    assert(a->value && b->value && a->event_count == 1 && b->event_count == 1);
    assert(a->events[0].value == 1 && b->events[0].value == 1 && !g_fs.gate.restore_mask);
    assert(fx_z63_menu2_place_slots(&g_fs, video, shown, 4) == 1 && shown[0] == b);
    register_owned_row("nraw.level", FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW, 2, 3);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW, shown, 4) == 1);
    g_fs.switch_enable = g_fs.switch_failed = 7;
    assert(fx_z63_dispatch_m2_locked(&g_fs, 0, vr));
    assert(g_fs.switch_enable == 2 && g_fs.switch_failed == 2 && g_fs.switch_pending == 5);
    assert(!(g_fs.gate.next_mask & both) && !a->value && !b->value);
    assert(a->event_count == 1 && b->event_count == 1 && !a->events[0].value && !b->events[0].value);
    assert(fx_z63_dispatch_m2_locked(&g_fs, 0, vr));
    assert(a->event_count == 2 && b->event_count == 2 && a->events[1].value && b->events[1].value);
    assert(g_fs.gate.next_mask == (Z63_GATE_DEFAULT_MASK | both));
    uint64_t cookie = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_menu2_place_slots(&g_fs, video, shown, 4) == 1 && shown[0] == g_fs.menu2.slots);
    assert(shown[0]->value && !fx_z63_gate_restore_factory(&g_port) && !shown[0]->value);
    scene_ready = scene_movie = 0;
}

static void test_protection_and_dynamic_gates(void) {
    setup_common();
    uint32_t h = register_row("safefmt.gate", FX_Z63_MENU_PLACE_CAT_SYSTEM, 0u);
    assert(g_fs.menu2.slots[h - 1u].gate_code == Z63_FEATURE_SAFE_FORMAT);
    FxZ63Menu2Update u = {.handle = h, .value = 1u, .enabled = 1u, .visible = 1u};
    FxServiceRequest q = {.bytes = sizeof(u)};
    FxServiceReply a = {0};
    uint64_t cookie = 1u;
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
    memcpy(q.data, &u, sizeof(u));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, 0, 42u, &cookie, &q, &a) == FX_OK);
    FxZ63Menu2Slot *rows[2];
    unsigned n = fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_SYSTEM, rows, 2u);
#ifdef FX_CARD_PORT_INPUTS
    assert(n == 0u);
    int handled = 0;
    FxNativePage *sys = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_SYSTEM, &handled);
    assert(sys && handled && find_text_row(sys, FX_PORT_TEXT_BASE + 23u) == 0);
    assert(invoke_select(sys, 0u));
    assert(!fx_z63_gate_safe_format(&g_port, 0) && atomic_load(&g_fs.gate.dirty));
    assert(!fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_SAFE_FORMAT));
    assert(invoke_select(sys, 0u));
    assert(fx_z63_gate_safe_format(&g_port, 0) && fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_SAFE_FORMAT));
#else
    assert(n == 1u && rows[0]->gate_code == Z63_FEATURE_SAFE_FORMAT);
#endif
    g_fs.menu2.gate_used[0] |= Z63_GATE_BIT_NRAW_OPENGATE;
    for (unsigned i = 0; i < 70u; ++i) {
        char id[32];
        snprintf(id, sizeof(id), "dynamic.%u", i);
        register_row(id, FX_Z63_MENU_PLACE_CAT_PHOTO, 0u);
        uint32_t code = fx_z63_gate_lookup_code(&g_fs, id);
        assert(code >= Z63_MENU2_GATE_BASE && !fx_z63_gate_get_feature(&g_fs, code));
        assert(!fx_z63_gate_set_feature(&g_port, code, 1) && fx_z63_gate_get_feature(&g_fs, code));
        assert(!fx_z63_gate_set_feature(&g_port, code, 0) && !fx_z63_gate_get_feature(&g_fs, code));
        assert(g_fs.gate.enabled_mask == Z63_GATE_DEFAULT_MASK);
    }
    uint32_t code = fx_z63_gate_lookup_code(&g_fs, "dynamic.0");
    assert(!fx_z63_gate_set_feature(&g_port, code, 1));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42u, &cookie, 0, 0) == FX_OK);
    assert(fx_z63_gate_set_feature(&g_port, code, 1) == Z63_GATE_ERR_NOT_FOUND);
    register_row("reused", FX_Z63_MENU_PLACE_CAT_PHOTO, 0u);
    assert(!fx_z63_gate_get_feature(&g_fs, code));
}

static void test_setup_native_projection(void) {
    setup_common();
    memset(&g_stock_setup, 0, sizeof(g_stock_setup));
    g_stock_setup.identity = (FX_PORT_SETUP_ID << 16) | 2u;
    g_port.setup.count = 3u;
    for (uint32_t i = 0u; i < 3u; ++i) {
        g_port.rows[i].word[0] = 100u + i;
        g_port.rows[i].word[6] = 200u + i;
        g_port.events[i] = (uintptr_t)g_nav;
    }

    /* No NATIVE_SETUP slots -> falls straight through to stock Setup page. */
    int handled = 0;
    FxNativePage *sp = fx_z63_lookup_page(&g_port, 2u, FX_PORT_SETUP_ID, &handled);
    assert(handled == 0 && sp == 0);

    g_port.rows[0].word[0] = FX_PORT_TEXT_BASE;
    g_port.rows[0].word[4] = 0x1010c0u;
    g_port.rows[0].word[6] = g_hal.menu.setup_row_id_fenestra;
    static FxNativeEvent setup_ev0[2];
    setup_ev0[0] = (FxNativeEvent){1u, (uintptr_t)fx_port_noop, 0u, FX_PORT_FENESTRA_ID};
    setup_ev0[1] = (FxNativeEvent){g_hal.menu.nav_terminal, 0u, 0u, 0u};
    g_port.events[0] = (uintptr_t)setup_ev0;
    /* Legacy registrations and updates must never add a second entry or gate Extensions. */
    assert(register_row("cfgmenu.gate", FX_Z63_MENU_PLACE_NATIVE_SETUP, 0u) == 1u);
    FxZ63Menu2Update upd = {.handle = 1u, .enabled = 1u, .visible = 1u};
    FxServiceRequest q = {.bytes = sizeof(upd)};
    FxServiceReply a = {0};
    uint64_t cookie = 1u;
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_UPDATE;
    for (int on = 0; on <= 1; ++on) {
        assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_CFGMENU, on));
        upd.value = (uint32_t)on;
        memcpy(q.data, &upd, sizeof(upd));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, 0, 42u, &cookie, &q, &a) == FX_OK);
        assert(!fx_z63_lookup_page(&g_port, 2u, FX_PORT_SETUP_ID, &handled) && !handled);
        assert(fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_CFGMENU) == on);
    }
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42u, &cookie, 0, 0) == FX_OK);
    assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_CFGMENU, 0));
    assert(register_row("theme.page", FX_Z63_MENU_PLACE_NATIVE_SETUP, 0u) == 1u);
    FxZ63Menu2Slot *sl = &g_fs.menu2.slots[0];

    /* Must NEVER appear under CAT_SYSTEM. */
    FxZ63Menu2Slot *cat_slots[4];
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_SYSTEM, cat_slots, 4u) == 0u);

    /* Projected onto native Setup page after the 3 stock rows. */
    handled = 0;
    sp = fx_z63_lookup_page(&g_port, 2u, FX_PORT_SETUP_ID, &handled);
    assert(handled == 1 && sp != 0);
    const FxNativeDescriptor *sd = (const FxNativeDescriptor *)sp->descriptor;
    assert(sd->count == 4u);
    const FxNativeRow *srows = (const FxNativeRow *)sd->rows;
    assert(srows[0].word[0] == FX_PORT_TEXT_BASE && !(srows[0].word[4] & 0x80u) && srows[2].word[0] == 102u);
    assert(srows[3].word[0] == Z63_TEXT_M2_BASE && !(srows[3].word[4] & 0x80u));
    assert(srows[3].word[1] == Z63_TEXT_M2_BASE + 1u);
    assert(srows[3].word[6] == Z63_ROW_M2_BASE);

    /* Enabled state matches master_on && slot enabled. */
    int en = 0, rv_handled = 0;
    (void)fx_z63_row_value(&g_port, sp, Z63_ROW_M2_BASE, &en, &rv_handled);
    assert(rv_handled == 1 && en == 1);

    /* Clicking toggles value and pushes one menu2 event. */
    g_current = sp;
    g_config_visible = -1;
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_config_visible == -1 && g_row_visible[0] && g_widget_enabled[0]);
    /* Root page lookup must never return NULL (stock 0x403c4a6c dereferences [x0, #80]). */
    int blocked = 0;
    assert(!fx_z63_lookup_page(&g_port, 2u, FX_PORT_FENESTRA_ID, &blocked) && !blocked);
    /* Preserve the existing entry events even with the legacy bit cleared. */
    const FxNativeEvent *ev0 = (const FxNativeEvent *)((const uintptr_t *)sd->events)[0u];
    assert(ev0 == setup_ev0 && ev0[0].next == FX_PORT_FENESTRA_ID && !ev0[0].condition);
    sp->selected = 3u;
    sp->tail = 0u;
    const FxNativeEvent *ev3 = (const FxNativeEvent *)((const uintptr_t *)sd->events)[3u];
    assert(ev3 && (ev3[0].event & 65535u) == 1u && ev3[0].callback != 0u);
    ((uint32_t (*)(void *))ev3[0].callback)(0);
    assert(sl->value == 1u);
    assert(sl->event_count == 1u);
    assert(sl->events[0].event == 1u && sl->events[0].value == 1u);
    assert(!fx_z63_gate_restore_factory(&g_port));
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_config_visible == -1 && g_row_visible[0] && !ev0[0].condition);
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42u, &cookie, 0, 0) == FX_OK);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_config_visible == -1 && !g_row_visible[0]);

    /* Warm restart: cached Setup page rebinds same-ID row on next open even if another plugin registers first. */
    sp->surface = 102u;
    sp->content = 101u;
    g_current = 0;
    FxZ63Menu2Row other = {.size = sizeof(other), .version = FX_Z63_MENU2_VERSION,
        .place = FX_Z63_MENU_PLACE_CAT_PHOTO, .control = FX_Z63_MENU2_CONTROL_TOGGLE,
        .enabled = 1u, .visible = 1u};
    strcpy(other.id, "warm.other");
    FxPlatformOwner owner2 = {.owner = 9u, .generation = 4u};
    FxServiceRequest q2 = {.bytes = sizeof(other)};
    FxServiceReply a2 = {0};
    q2.arg[2] = (FX_Z63_MENU2_VERSION << 8) | FX_Z63_MENU2_REGISTER;
    memcpy(q2.data, &other, sizeof(other));
    cookie = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner2, 99u, &cookie, &q2, &a2) == FX_OK);
    assert(a2.value[0] == 2u);
    FxZ63Menu2Row theme2 = {.size = sizeof(theme2), .version = FX_Z63_MENU2_VERSION,
        .place = FX_Z63_MENU_PLACE_NATIVE_SETUP, .control = FX_Z63_MENU2_CONTROL_TOGGLE,
        .enabled = 1u, .visible = 1u};
    strcpy(theme2.id, "theme.page");
    memcpy(q2.data, &theme2, sizeof(theme2));
    assert(fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, &owner2, 100u, &cookie, &q2, &a2) == FX_OK);
    assert(a2.value[0] == 1u);
    handled = 0;
    assert(fx_z63_lookup_page(&g_port, 2u, FX_PORT_SETUP_ID, &handled) == sp && handled == 1);
    g_current = sp;
    g_config_visible = -1;
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_row_visible[0] && g_config_visible == -1 && !ev0[0].condition);
}

static void init_mock_native_page(uint32_t id, uint16_t stock_count) {
    int idx = find_mock_native(id);
    assert(idx >= 0 && stock_count <= 97u);
    memset(&g_stock_native[idx], 0, sizeof(g_stock_native[idx]));
    memset(&g_stock_native_desc[idx], 0, sizeof(g_stock_native_desc[idx]));
    for (uint16_t r = 0u; r < stock_count; ++r) {
        memset(&g_stock_native_rows[idx][r], 0, sizeof(FxNativeRow));
        g_stock_native_rows[idx][r].word[0] = 500u + (uint32_t)idx * 10u + r;
        g_stock_native_rows[idx][r].word[6] = 600u + (uint32_t)idx * 10u + r;
        g_stock_native_events[idx][r] = (uintptr_t)g_nav;
    }
    g_stock_native_desc[idx].rows = (uintptr_t)g_stock_native_rows[idx];
    g_stock_native_desc[idx].events = (uintptr_t)g_stock_native_events[idx];
    g_stock_native_desc[idx].count = stock_count;
    g_stock_native[idx].identity = (id << 16) | 2u;
    g_stock_native[idx].descriptor = (uintptr_t)&g_stock_native_desc[idx];
}

static void test_nr_native_choice(void) {
    setup_common();
    init_mock_native_page(0x117u, 2u);
    assert(register_row("nlog_nr.gate", FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE, 0u) == 1u);
    /* Simulate the optional four-label declaration from a WLM, independent of the gate. */
    assert(register_row("nlog_nr.level", FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE, 4u) == 2u);
    int h = 0;
    g_current = fx_z63_lookup_page(&g_port, 2u, 0x117u, &h);
    assert(g_current && h && find_text_row(g_current, slot_text(1)) == 3);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_row_visible[0] && !g_row_visible[1]);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)g_current->descriptor;
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[3];
    uint32_t (*click)(void *) = (uint32_t (*)(void *))ev[0].callback;
    g_current->selected = 3u;
    assert(!click(0));
    assert(!fx_z63_gate_set_feature(&g_port, Z63_FEATURE_NLOG_NR, 1));
    for (g_level = 0u; g_level < 4u; ++g_level) {
        fx_z63_refresh_pending_menu(&g_port);
        assert(g_row_visible[1] && g_fs.menu2.slots[1].value == g_level);
        assert(click(0) && g_requested == (g_level + 1u) % 4u);
        assert(!g_fs.menu2.slots[0].event_count && !g_fs.menu2.slots[1].event_count);
    }
    uint64_t cookie = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 42u, &cookie, 0, 0) == FX_OK);
    assert(!g_fs.menu2.slots[1].in_use && !click(0));
}

static void reg_mock_slot(uint32_t slot_idx, uint32_t place, int32_t order,
                          uint32_t control, const char *id) {
    FxZ63Menu2Slot *sl = &g_fs.menu2.slots[slot_idx];
    memset(sl, 0, sizeof(*sl));
    sl->in_use = 1u;
    sl->visible = 1u;
    sl->enabled = 1u;
    g_fs.menu2.indexed = 0u;
    sl->place = place;
    sl->control = control;
    sl->order = (uint32_t)order;
    sl->option_count = (control == FX_Z63_MENU2_CONTROL_CHOICE) ? 3u : 0u;
    sl->help[0][0] = 'H';
    strcpy(sl->id, id);
}

static void prepare_lut(FxNativePage *list) {
    static uint64_t state[FX_NATIVE_ROWS];
    static const FxNativeLayoutProfile layout = {.reset_check = (uintptr_t)test_reset_check};
    g_current = list;
    g_expected_content = list->content = 34u;
    list->unknown[2] = (uintptr_t)state;
    list->count = FX_NATIVE_ROWS;
    g_hal.ui.layout = &layout;
    g_checked_calls = g_checked_on = 0u;
    test_gui_lock(0);
    assert(!fx_z63_prepare_menu_page(&g_port, list));
    test_gui_unlock(0);
}

static void test_lut_native_scroll(void) {
    setup_common();
    int h = 0, enabled = 1;
    atomic_store(&g_fs.gate.master_on, 1u);
    g_fs.menu2.own_page_owner = 11u;
    uint16_t labels[FX_Z63_MENU2_LIST_MAX][FX_Z63_MENU2_LIST_LABEL_UTF16] = {{0}};
    for (unsigned i = 0; i < 2; ++i) {
        put_slot(i, FX_Z63_MENU_PLACE_OWN_PAGE, 11u, FX_Z63_MENU2_CONTROL_LIST, (int)i, 1u);
        strcpy(g_fs.menu2.slots[i].id, i ? "videocol.look" : "videocol.file");
    }
    FxNativePage *own = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &h);
    assert(h && own);
    prepare_page(own, 33u);
    fx_z63_row_value(&g_port, own, Z63_ROW_M2_BASE, &enabled, &h);
    assert(h && !enabled && !invoke_select(own, 0u));
    const uint32_t sizes[] = {17u, 32u, 18u, FX_NATIVE_ROWS, FX_NATIVE_ROWS + 1u, 32u};
    for (unsigned pass = 0; pass < sizeof(sizes) / sizeof(*sizes); ++pass) {
        unsigned idx = pass & 1u;
        FxZ63Menu2Slot *sl = &g_fs.menu2.slots[idx];
        uint32_t total = sizes[pass];
        sl->list_labels = labels;
        sl->list_total = total;
        sl->list_selected = total - 1u;
        sl->event_count = sl->event_head = 0u;
        prepare_page(own, 33u);
        fx_z63_row_value(&g_port, own, Z63_ROW_M2_BASE + idx, &enabled, &h);
        assert(h && enabled && invoke_select(own, idx));
        FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
        assert(h && list);
        check_back(list, own);
        prepare_lut(list);
        const FxNativeDescriptor *d = (const FxNativeDescriptor *)list->descriptor;
        const FxNativeRow *rows = (const FxNativeRow *)d->rows;
        assert(d->count == FX_NATIVE_ROWS);
        assert(rows[fx_native_page_row_index(list)].word[0] == Z63_TEXT_LIST_BASE + total - 1u);
        assert(g_checked_on && g_checked_row == Z63_ROW_LIST_BASE + fx_native_page_row_index(list));
        if (total > FX_NATIVE_ROWS) {
            assert(rows[0].word[0] == Z63_TEXT_LIST_PREV && list->count == 6u);
            assert(invoke_select(list, 5u) && sl->events[0].value == total - 1u);
            assert(invoke_select(list, 0u));
            fx_z63_refresh_pending_menu(&g_port);
            assert(rows[1].word[0] == Z63_TEXT_LIST_BASE + 20u && list->count == 12u);
            assert(invoke_select(list, 11u));
            fx_z63_refresh_pending_menu(&g_port);
            assert(rows[1].word[0] == Z63_TEXT_LIST_BASE + 30u && list->count == 6u);
            continue;
        }
        assert(list->count == total && !g_fs.menu2.list_page);
        for (unsigned i = 0; i < total; ++i)
            assert(rows[i].word[6] == Z63_ROW_LIST_BASE + i && rows[i].word[0] == Z63_TEXT_LIST_BASE + i);
        /* The native viewport stores a row offset separately from its cursor. */
        list->tail = total - 5u;
        list->selected = 3u;
        const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[total - 2u];
        uint32_t before = g_refreshed;
        assert(((uint32_t (*)(void *))ev[0].callback)(0));
        assert(sl->event_count == 1u && sl->events[0].value == total - 2u);
        assert(sl->list_selected == total - 1u && before == g_refreshed);
        uintptr_t checks = list->unknown[2];
        atomic_store(&g_fs.menu2.dirty, 1u);
        sl->list_total = 3u;
        sl->list_selected = 1u;
        assert(!((uint32_t (*)(void *))ev[0].callback)(0));
        fx_z63_refresh_pending_menu(&g_port);
        assert(list->count == 3u && fx_native_page_row_index(list) == 2u);
        assert(list->unknown[2] == checks && g_checked_row == Z63_ROW_LIST_BASE + 1u);
        assert(sl->event_count == 1u && !g_row_visible[3]);
        check_back(list, own);
        g_current = own;
        assert(((uint32_t (*)(void *))ev[0].callback)(0) && sl->event_count == 1u);
    }
    g_fs.menu2.slots[0].list_labels = g_fs.menu2.slots[1].list_labels = 0;
    fx_z63_menu_svc_free(&g_fs);
}

static void test_native_busy_owner_switch(void) {
    setup_common();
    int handled = 0;
    init_mock_native_page(0x92u, 2u);
    put_slot(127u, FX_Z63_MENU_PLACE_NATIVE_AF_ROW, 11u, FX_Z63_MENU2_CONTROL_SUBPAGE, 1, 1u);
    put_slot(11u, FX_Z63_MENU_PLACE_NATIVE_AF_ROW, 22u, FX_Z63_MENU2_CONTROL_SUBPAGE, 2, 1u);
    put_slot(126u, FX_Z63_MENU_PLACE_OWN_PAGE, 11u, FX_Z63_MENU2_CONTROL_LIST, 0, 1u);
    put_slot(12u, FX_Z63_MENU_PLACE_OWN_PAGE, 22u, FX_Z63_MENU2_CONTROL_TOGGLE, 0, 1u);
    FxNativePage *p = fx_z63_lookup_page(&g_port, 2u, 0x92u, &handled);
    assert(handled && p && find_text_row(p, slot_text(127u)) == 2);
    assert(find_text_row(p, slot_text(11u)) == 3);
    atomic_store(&g_fs.menu2.dirty, 0u);
    for (uint32_t i = 0; i < 8u; ++i) {
        uint32_t who = i & 1u, before = g_refreshed;
        uint32_t previous = slot_text(who ? 126u : 12u), target = slot_text(who ? 12u : 126u);
        g_fs.menu2.own_parent_row = 0x30ffu; /* Earlier stock-linked M3 child. */
        assert(invoke_select(p, 2u + who) && !g_fs.menu2.dirty);
        assert(!g_fs.menu2.own_parent_row);
        FxNativePage *own = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &handled);
        assert(handled && own && own_title() == slot_text(who ? 11u : 127u));
        atomic_store(&g_fs.menu2.lock, 1u);
        prepare_page(own, 99u);
        assert(g_fs.menu2.dirty);
        assert(find_text_row(own, previous) < 0);
        atomic_store(&g_fs.menu2.lock, 0u);
        fx_z63_refresh_pending_menu(&g_port);
        assert(find_text_row(own, target) == 0 && find_text_row(own, previous) < 0);
        assert(!g_fs.menu2.dirty && g_refreshed == before + 1u);
        check_back(own, p);
        g_current = p;
        fx_z63_refresh_pending_menu(&g_port);
        assert(g_refreshed == before + 1u);
    }
    fx_z63_menu_svc_free(&g_fs);
}

static void test_native_back_routes(void) {
    setup_common();
    int h = 0;
    init_mock_native_page(0x92u, 2u);
    init_mock_native_page(0x266u, 2u);
    init_mock_native_page(0x60eu, 17u);
    g_stock_native[find_mock_native(0x60eu)].identity = (0x60eu << 16) | 3u;
    const uint32_t places[] = {FX_Z63_MENU_PLACE_NATIVE_AF_ROW, FX_Z63_MENU_PLACE_NATIVE_PAGE(3u, 0x60eu)};
    for (uint32_t i = 0; i < 2u; ++i) {
        put_slot(2u * i, places[i], 11u, FX_Z63_MENU2_CONTROL_SUBPAGE, 0, 1u);
        put_slot(2u * i + 1u, places[i], 11u, FX_Z63_MENU2_CONTROL_LIST, 1, 1u);
    }
    put_slot(4u, FX_Z63_MENU_PLACE_OWN_PAGE, 11u, FX_Z63_MENU2_CONTROL_LIST, 0, 1u);
    put_slot(5u, FX_Z63_MENU_PLACE_OWN_PAGE, 11u, FX_Z63_MENU2_CONTROL_SUBPAGE, 1, 1u);
    g_fs.menu2.slots[3].token = 71u;
    const uint32_t ids[] = {0x92u, 0x60eu, 0x266u};
    for (uint32_t i = 0; i < 3u; ++i) {
        const FxNativePage *stock = &g_stock_native[find_mock_native(ids[i])];
        uint32_t first = ((const FxNativeDescriptor *)stock->descriptor)->count;
        FxNativePage *p = fx_z63_lookup_page(&g_port, stock->identity & 65535u, ids[i], &h);
        assert(p);
        atomic_store(&g_fs.menu2.lock, 1u);
        assert(!invoke_select(p, first) && !invoke_select(p, first + 1u));
        atomic_store(&g_fs.menu2.lock, 0u);
        atomic_store(&g_fs.menu2.dirty, 0u);
        assert(invoke_select(p, first) && !g_fs.menu2.dirty);
        FxNativePage *own = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &h);
        assert(own && (!i || own->content == 99u));
        assert(own_title() == slot_text(i == 1u ? 2u : 0u));
        prepare_page(own, 99u);
        check_back(own, p);
        assert(invoke_select(own, 1u));
        check_back(fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &h), p);
        g_fs.menu2.slots[4].enabled = 0u;
        assert(!invoke_select(own, 0u));
        g_fs.menu2.slots[4].enabled = 1u;
        assert(invoke_select(own, 0u));
        check_back(fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h), own);
        check_back(fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &h), p);
        atomic_store(&g_fs.menu2.dirty, 0u);
        assert(invoke_select(p, first + 1u) && !g_fs.menu2.dirty);
        FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
        if (ids[i] == 0x60eu) {
            uint64_t cookie = 1u;
            assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 71u, &cookie, 0, 0) == FX_OK);
            assert(!g_fs.menu2.list_parent);
        }
        check_back(list, p);
    }
    /* The legacy video Tone right-arrow link bypasses menu2 dispatch. */
    init_mock_native_page(0x117u, 13u);
    FxNativeEvent right[] = {{0x2b3u, 0u, 0u, Z63_PAGE_OWN}, {2u, 0u, 0u, 0u}};
    g_stock_native_events[find_mock_native(0x117u)][5] = (uintptr_t)right;
    FxNativePage *tone = fx_port_stock_page(2u, 0x117u);
    g_current = tone;
    check_back(fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &h), fx_port_stock_page(2u, 0x266u));
    g_current = tone;
    tone->selected = 5u;
    check_back(fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_OWN, &h), tone);
    fx_z63_menu_svc_free(&g_fs);
}

static void test_only_declared_category_rows(void) {
    setup_common();
    FxNativeMenuProfile profile = fx_port_make_menu_profile(&g_port, 0, 0, FX_PORT_SETUP_ID);
    FxNativeEntry root[7];
    uint32_t count = 0u;
    assert(fx_z63_override_core_menu(&g_port, &profile, 0, root, 7u, &count));
    assert(count == 7u && root[6].row == Z63_ROW_STATUS && !root[6].submenu);
    uint32_t (*update)(void *) = (uint32_t (*)(void *))root[6].action;
    g_current = &g_core.page;
    assert(root[6].next == profile.stay && !update(0));
    g_fs.menu2.catalog_count = 1u;
    int active = 0, handled = 0;
    fx_z63_row_value(&g_port, g_current, Z63_ROW_STATUS, &active, &handled);
    assert(handled && active && update(0) && update(0) && g_fs.update_status == Z63_UPDATE_REQUEST);
    fx_z63_row_value(&g_port, g_current, Z63_ROW_STATUS, &active, &handled);
    assert(!active);
    g_current = &g_fs.cat_menus[3].page;
    g_fs.update_status = Z63_UPDATE_IDLE;
    fx_z63_row_value(&g_port, g_current, Z63_ROW_STATUS, &active, &handled);
    assert(handled && !active && !update(0) && !g_fs.update_status);
    g_fs.menu2.catalog_count = 0u;
    g_current = 0;
    reg_mock_slot(0u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE, 20, FX_Z63_MENU2_CONTROL_SUBPAGE, "vidrate.page");
    reg_mock_slot(1u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE, 10, FX_Z63_MENU2_CONTROL_CHOICE, "videocol.log");
    reg_mock_slot(2u, FX_Z63_MENU_PLACE_OWN_PAGE, 0, FX_Z63_MENU2_CONTROL_LIST, "videocol.file");
    reg_mock_slot(3u, FX_Z63_MENU_PLACE_NATIVE_SETUP, 0, FX_Z63_MENU2_CONTROL_SUBPAGE, "theme.page");
    reg_mock_slot(4u, FX_Z63_MENU_PLACE_CAT_VIDEO, 0, FX_Z63_MENU2_CONTROL_TOGGLE, "video.gate");
    reg_mock_slot(5u, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST, 0, FX_Z63_MENU2_CONTROL_CHOICE, "videocol.va");
    int h = 0, enabled = 1;
    FxNativePage *video = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_VIDEO, &h);
    prepare_page(video, 1u);
    assert(find_text_row(video, slot_text(4)) == 0 && invoke_select(video, 0u));
    assert(g_fs.menu2.slots[4].event_count == 1u);
    /* Only a plugin's explicit category registration belongs here. */
    assert(!g_row_visible[1] && find_text_row(video, slot_text(1)) < 0);
    assert(find_text_row(video, slot_text(0)) < 0);
    FxNativePage *sys = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_SYSTEM, &h);
    prepare_page(sys, 2u);
    assert(find_text_row(sys, slot_text(3)) < 0);
    FxNativePage *assist = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_ASSIST, &h);
    prepare_page(assist, 3u);
    assert(find_text_row(assist, slot_text(5)) < 0);
    fx_z63_row_value(&g_port, assist, Z63_ROW_M2_BASE, &enabled, &h);
    assert(h && !enabled && !invoke_select(assist, 0u));
    assert(!g_fs.menu2.slots[5].event_count);
}

static void test_all_native_pages_projection(void) {
    setup_common();
    static const uint32_t k_ids[11] = {
        43u, 44u, 45u, 0x10au, 0x116u, 0x117u, 0x193u, 0x92u, 0x266u, 0x16au, 0x2efu
    };
    for (int i = 0; i < 11; ++i) init_mock_native_page(k_ids[i], 2u);

    /* Empty -> every native page falls straight through (*handled == 0). */
    for (int i = 0; i < 11; ++i) {
        int h = 0;
        assert(fx_z63_lookup_page(&g_port, 2u, k_ids[i], &h) == 0 && h == 0);
    }

    /* Populate every native place with real plugin-style slots. */
    reg_mock_slot(0u, FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,    10, FX_Z63_MENU2_CONTROL_CHOICE,  "hlrange.ev");
    reg_mock_slot(1u, FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,     10, FX_Z63_MENU2_CONTROL_TOGGLE,  "phototls.239");
    reg_mock_slot(2u, FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,     10, FX_Z63_MENU2_CONTROL_SUBPAGE, "photo_look.page");
    reg_mock_slot(3u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW,     10, FX_Z63_MENU2_CONTROL_SUBPAGE, "nraw.tier");
    reg_mock_slot(4u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA,    20, FX_Z63_MENU2_CONTROL_SUBPAGE, "vorient.page");
    reg_mock_slot(5u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,     10, FX_Z63_MENU2_CONTROL_SUBPAGE, "vidrate.page");
    reg_mock_slot(6u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,     10, FX_Z63_MENU2_CONTROL_CHOICE,  "videocol.log");
    reg_mock_slot(7u, FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST, 20, FX_Z63_MENU2_CONTROL_CHOICE,  "desq.mode");
    reg_mock_slot(8u, FX_Z63_MENU_PLACE_RETIRED_12,            10, FX_Z63_MENU2_CONTROL_SUBPAGE, "blacklvl.stills");
    reg_mock_slot(9u, FX_Z63_MENU_PLACE_NATIVE_AF_ROW,         10, FX_Z63_MENU2_CONTROL_SUBPAGE, "facereg.page");
    reg_mock_slot(10u, FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,     10, FX_Z63_MENU2_CONTROL_SUBPAGE, "shutter.page");

    /* Category registration queries still exclude native controls. */
    FxZ63Menu2Slot *tmp[8];
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_PHOTO,  tmp, 8u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_VIDEO,  tmp, 8u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_FOCUS,  tmp, 8u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_SYSTEM, tmp, 8u) == 0u);
    assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_ASSIST, tmp, 8u) == 0u);

    /* Combined Video Root 0x10A has NRAW (slot 3, order 10) + EXTRA (slot 4, order 20). */
    int h = 0;
    FxNativePage *vr = fx_z63_lookup_page(&g_port, 2u, 0x10au, &h);
    assert(h == 1 && vr);
    const FxNativeDescriptor *vd = (const FxNativeDescriptor *)vr->descriptor;
    assert(vd->count == 4u);
    assert(((const FxNativeRow *)vd->rows)[2].word[6] == Z63_ROW_M2_BASE + 3u);
    assert(((const FxNativeRow *)vd->rows)[3].word[6] == Z63_ROW_M2_BASE + 4u);

    /* Combined Monitor 0x193 has ROW (slot 8, order 10) then ASSIST (slot 7, order 20). */
    h = 0;
    FxNativePage *mp = fx_z63_lookup_page(&g_port, 2u, 0x193u, &h);
    assert(h == 1 && mp);
    const FxNativeDescriptor *md = (const FxNativeDescriptor *)mp->descriptor;
    assert(md->count == 4u);
    assert(((const FxNativeRow *)md->rows)[2].word[6] == Z63_ROW_M2_BASE + 8u);
    assert(((const FxNativeRow *)md->rows)[3].word[6] == Z63_ROW_M2_BASE + 7u);

    /* Clicking choice row on Monitor 0x193 advances value & pushes event. */
    g_current = mp;
    mp->selected = 3u;
    mp->tail = 0u;
    const FxNativeEvent *mev = (const FxNativeEvent *)((const uintptr_t *)md->events)[3u];
    assert(mev && (mev[0].event & 65535u) == 1u && mev[0].callback != 0u);
    ((uint32_t (*)(void *))mev[0].callback)(0);
    assert(g_fs.menu2.slots[7].value == 1u && g_fs.menu2.slots[7].event_count == 1u);

    /* Photo AF 0x92, i-menu AF 0x266, and Video AF 0x16A all project slot 9 consistently. */
    static const uint32_t k_af_pages[3] = {0x92u, 0x266u, 0x16au};
    FxNativePage *af_ptrs[3] = {0};
    for (int i = 0; i < 3; ++i) {
        h = 0;
        af_ptrs[i] = fx_z63_lookup_page(&g_port, 2u, k_af_pages[i], &h);
        assert(h == 1 && af_ptrs[i]);
        const FxNativeDescriptor *ad = (const FxNativeDescriptor *)af_ptrs[i]->descriptor;
        assert(ad->count == 3u);
        assert(((const FxNativeRow *)ad->rows)[2].word[6] == Z63_ROW_M2_BASE + 9u);
        assert(((const FxNativeRow *)ad->rows)[2].word[1] == Z63_TEXT_M2_BASE + 9u * Z63_TEXT_M2_STRIDE + 1u);
    }
    assert(af_ptrs[0] != af_ptrs[1] && af_ptrs[1] != af_ptrs[2]);

    /* Sound 0x2ef projects slot 10 and reports enabled=1. */
    h = 0;
    FxNativePage *snd = fx_z63_lookup_page(&g_port, 2u, 0x2efu, &h);
    assert(h == 1 && snd);
    const FxNativeDescriptor *sndd = (const FxNativeDescriptor *)snd->descriptor;
    assert(sndd->count == 3u && ((const FxNativeRow *)sndd->rows)[2].word[6] == Z63_ROW_M2_BASE + 10u);
    int en = 0, rvh = 0;
    (void)fx_z63_row_value(&g_port, snd, Z63_ROW_M2_BASE + 10u, &en, &rvh);
    assert(rvh == 1 && en == 1);
}

static FxNativePage g_override;
static uint32_t g_override_calls;
static FxNativePage *native_override(void *owner, uint32_t id) {
    assert(owner == &g_port && id == 0x10au);
    ++g_override_calls;
    return &g_override;
}

static void test_native_override_and_live_page(void) {
    setup_common();
    const uint32_t id = 0x10au;
    init_mock_native_page(id, 45u);
    int i = find_mock_native(id), h = 0;
    g_override = g_stock_native[i];
    FxNativeRow rows[46];
    uintptr_t events[46];
    memcpy(rows, g_stock_native_rows[i], 45u * sizeof(*rows));
    memcpy(events, g_stock_native_events[i], 45u * sizeof(*events));
    rows[45] = rows[0];
    rows[45].word[6] = 0x7f80u;
    events[45] = (uintptr_t)&g_nav[1];
    FxNativeDescriptor desc = {.rows = (uintptr_t)rows, .events = (uintptr_t)events, .count = 46u};
    g_override.descriptor = (uintptr_t)&desc;
    assert(fx_z63_menu_register_page_override(id, native_override) == 0);
    assert(!g_hooks.lookup_page(&g_port, 1u, id, &h) && !h && !g_override_calls);
    assert(g_hooks.lookup_page(&g_port, 2u, id, &h) == &g_override && h);
    reg_mock_slot(127u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA, -1, FX_Z63_MENU2_CONTROL_TOGGLE, "extra");
    h = 0;
    FxNativePage *p = g_hooks.lookup_page(&g_port, 2u, 0xaa000000u | id, &h);
    assert(h && p && p != &g_override && p->identity == g_override.identity);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    assert(d->count == 47u && desc.count == 46u);
    assert(!memcmp((const void *)d->rows, rows, sizeof(rows)));
    assert(!memcmp((const void *)d->events, events, sizeof(events)));
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[46];
    uint32_t (*click)(void *) = (uint32_t (*)(void *))ev[0].callback;
    g_current = p;
    p->content = 101u;
    p->surface = 102u;
    p->selected = 3u;
    p->tail = 43u;
    p->scroll = 12u;
    p->count = 47u;
    assert(g_hooks.lookup_page(&g_port, 2u, id, &h) == p);
    assert(p->content == 101u && p->surface == 102u && p->scroll == 12u && p->count == 47u);
    assert(fx_native_page_row_index(p) == 46u);
    uint32_t calls = g_override_calls;
    click(0);
    assert(g_fs.menu2.slots[127].event_count == 1u);
    atomic_store(&g_fs.menu2.dirty, 1u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_override_calls == calls && p->content == 101u && fx_native_page_row_index(p) == 46u);
    /* Retiring and reusing a handle cannot redirect an already displayed click. */
    reg_mock_slot(127u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA, -1, FX_Z63_MENU2_CONTROL_TOGGLE, "replacement");
    click(0);
    assert(g_fs.menu2.slots[127].event_count == 0u);
    atomic_store(&g_fs.menu2.dirty, 1u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_vis_called[127] && !g_row_visible[127]);
    g_current = 0;
    p->content = p->surface = 0;
    g_fs.menu2.slots[127].visible = 0;
    assert(g_hooks.lookup_page(&g_port, 2u, id, &h) == &g_override);
    assert(fx_z63_menu_register_page_override(id, 0) == 0);
}

static void test_native_capacity_and_gates(void) {
    setup_common();
    const uint32_t id = 0x193u;
    init_mock_native_page(id, 97u);
    int i = find_mock_native(id), h = 0;
    for (uint32_t k = 0u; k < 12u; ++k)
        reg_mock_slot(k, k % 2u ? FX_Z63_MENU_PLACE_RETIRED_12 : FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST,
                      6 - (int32_t)k, FX_Z63_MENU2_CONTROL_SUBPAGE, "monitor");
    g_fs.menu2.slots[11].enabled = 0u;
    atomic_store(&g_fs.gate.master_on, 0u);
    assert(!g_hooks.lookup_page(&g_port, 2u, id, &h) && !h);
    atomic_store(&g_fs.gate.master_on, 1u);
    g_stock_native[i].identity ^= 1u;
    assert(!g_hooks.lookup_page(&g_port, 2u, id, &h) && !h);
    g_stock_native[i].identity ^= 1u;
    FxNativePage *p = g_hooks.lookup_page(&g_port, 2u, id, &h);
    assert(p && h);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    assert(d->count == 109u && g_stock_native_desc[i].count == 97u);
    assert(!memcmp((const void *)d->rows, g_stock_native_rows[i], sizeof(g_stock_native_rows[i])));
    assert(!memcmp((const void *)d->events, g_stock_native_events[i], sizeof(g_stock_native_events[i])));
    for (uint32_t k = 0u; k < 12u; ++k) {
        assert(((const FxNativeRow *)d->rows)[97u + k].word[0] == slot_text(11u - k));
        const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[97u + k];
        assert(ev[0].next == (k ? Z63_PAGE_OWN : FX_PORT_MENU_STAY_SELECTOR));
    }
    for (uint32_t k = 0; k < Z63_NATIVE_PAGE_COUNT; ++k) free(g_fs.projection.overflow[k]);
}

static uint64_t stock_open(FxNativePage *page) {
    assert(page == g_current && g_gui_locked && !g_vis_called[3]);
    return 73u;
}

static void test_native_instance_and_open(void) {
    setup_common();
    const uint32_t id = 43u;
    int h = 0;
    init_mock_native_page(id, 2u);
    uintptr_t cb[5] = {(uintptr_t)stock_open, 11u, 22u, 33u, 44u};
    g_stock_native[find_mock_native(id)].callbacks = (uintptr_t)cb;
    reg_mock_slot(3u, FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE, 0, FX_Z63_MENU2_CONTROL_LIST, "range");
    reg_mock_slot(4u, FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE, 1, FX_Z63_MENU2_CONTROL_STATUS, "state");
    g_nav[0].event = 2u; /* No select event yet. */
    assert(!g_hooks.lookup_page(&g_port, 2u, id, &h) && !h);
    g_nav[0].event = 1u;
    atomic_store(&g_fs.menu2.lock, 1u);
    assert(!g_hooks.lookup_page(&g_port, 2u, id, &h) && !h);
    assert(atomic_exchange(&g_fs.menu2.lock, 0u) == 1u);
    FxNativePage *p = g_hooks.lookup_page(&g_port, 2u, id, &h);
    assert(h && p);
    const uintptr_t *pc = (const uintptr_t *)p->callbacks;
    assert(pc != cb && !memcmp(pc + 1, cb + 1, 3u * sizeof(*pc)) && pc[4] != cb[4]);
    g_current = p;
    test_gui_lock(0);
    assert(((uint64_t (*)(FxNativePage *))pc[0])(p) == 73u);
    test_gui_unlock(0);
    assert(g_widget_enabled[3] && g_arrow_visible[3] && g_row_visible[3]);
    assert(!g_widget_enabled[4] && !g_arrow_visible[4] && g_row_visible[4]);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[2];
    assert(ev[0].next == Z63_PAGE_LIST);
    p->selected = 2u;
    atomic_store(&g_fs.menu2.dirty, 1u); /* Navigation must preserve an unrelated update. */
    test_gui_lock(0);
    assert(invoke_select(p, 2u));
    test_gui_unlock(0);
    assert(g_fs.menu2.list_slot_idx == 3u && g_fs.menu2.list_parent == id);
    assert(atomic_load(&g_fs.menu2.dirty));
    g_fs.menu2.slots[3].visible = 0u;
    fx_z63_refresh_pending_menu(&g_port);
    assert(!g_row_visible[3] && !g_arrow_visible[3]);
    assert(((const FxNativeEvent *)((const uintptr_t *)d->events)[2])[0].next == FX_PORT_MENU_STAY_SELECTOR);

    FxZ63FeatureState *other = calloc(1, sizeof(*other));
    assert(other);
    FxPortState port = {.feature_state = other};
    atomic_store(&other->gate.master_on, 1u);
    other->menu2.slots[5] = g_fs.menu2.slots[4];
    FxNativePage *second = g_hooks.lookup_page(&port, 2u, id, &h);
    assert(second && second != p && second->descriptor != p->descriptor);
    assert(find_text_row(second, slot_text(5)) == 2 && find_text_row(p, slot_text(4)) == 3);
    assert(d->count == 4u && p->selected == 2u);
    free(other);
}

static FxResult menu_call_as(FxPlatformOwner *owner, uint64_t token, uint32_t cmd,
                             const void *req, uint32_t bytes, FxServiceReply *a) {
    uint64_t cookie = 1u;
    FxServiceRequest q = {0};
    q.arg[2] = (FX_Z63_MENU2_VERSION << 8) | cmd;
    q.bytes = bytes;
    if (bytes) memcpy(q.data, req, bytes);
    return fx_z63_menu_resource(0, FX_RESOURCE_CALL, 0, owner, token, &cookie, &q, a);
}

static FxResult menu_call(uint32_t cmd, const void *req, uint32_t bytes, FxServiceReply *a) {
    return menu_call_as(0, 71u, cmd, req, bytes, a);
}

static void test_lut_catalog_rebind(void) {
    setup_common();
    FxPlatformOwner owner = {.owner=7u,.generation=3u};
    FxServiceReply reply = {0};
    FxZ63Menu2Row row = {.size=sizeof(row),.version=FX_Z63_MENU2_VERSION,
        .place=FX_Z63_MENU_PLACE_OWN_PAGE,.control=FX_Z63_MENU2_CONTROL_LIST,
        .visible=1u,.enabled=1u,.id="videocol.file",.title_zh=u"LUT"};
    atomic_store(&g_fs.gate.master_on,1u);
    g_fs.menu2.own_page_owner=owner.owner;
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_REGISTER,&row,sizeof row,&reply)==FX_OK);
    FxZ63MenuHandle req = {(uint32_t)reply.value[0],0u};
    FxZ63Menu2ListChunk part = {.handle=req.handle,.total=2u,.count=2u,.labels={u"A",u"B"}};
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_OK);
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_REGISTER,&row,sizeof row,&reply)==FX_OK);
    assert(reply.value[0]==req.handle && g_fs.boot_log.registered[6]==1u);
    assert(menu_call_as(&owner,72u,FX_Z63_MENU2_REGISTER,&row,sizeof row,&reply)==FX_STATE);
    int h=0;
    FxNativePage *own=fx_z63_lookup_page(&g_port,2u,Z63_PAGE_OWN,&h);
    prepare_page(own,33u);
    assert(invoke_select(own,0u));
    FxNativePage *list=fx_z63_lookup_page(&g_port,2u,Z63_PAGE_LIST,&h);
    prepare_lut(list);
    assert(invoke_select(list,1u));
    part.labels[1][0]='D';
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_OK);
    assert(!invoke_select(list,1u));
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_EVENT,&req,sizeof req,&reply)==FX_EMPTY);
    fx_z63_refresh_pending_menu(&g_port);
    assert(invoke_select(list,1u));
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_CLEAR,&req,sizeof req,&reply)==FX_OK);
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_EVENT,&req,sizeof req,&reply)==FX_EMPTY);
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_UNREGISTER,&req,sizeof req,&reply)==FX_OK);
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_REGISTER,&row,sizeof row,&reply)==FX_OK);
    assert(reply.value[0]==req.handle);
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_OK);
    fx_z63_refresh_pending_menu(&g_port);
    assert(list->count==2u && invoke_select(list,1u));
    assert(menu_call_as(&owner,71u,FX_Z63_MENU2_EVENT,&req,sizeof req,&reply)==FX_OK);
    check_back(list,own);
    fx_z63_menu_svc_free(&g_fs);
}

static void test_retouch_demand(void) {
    setup_common();
    init_mock_native_page(0x33bu, 11u);
    g_destination = 0u;
    g_current = 0;
    g_fs.pixel_slot = g_fs.menu2.catalog_count = 1u;
    g_fs.menu2.boot_bits[0] = 23u;
    g_fs.menu2.slots[0].in_use = 1u;
    g_fs.gate.enabled_mask = UINT64_C(1) << 23;
    g_fs.gate.next_mask = 0u;
    int h = 0;
    assert(!fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h) && !h);
    g_fs.gate.next_mask = g_fs.gate.enabled_mask;
    FxNativePage *p = fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h);
    assert(h && p && fx_z63_pixel_pending() == 1);
    assert(!invoke_select(p, 11u) && fx_z63_pixel_pending() == 2);
    uint32_t ticket = g_fs.pixel_ticket;
    assert(!invoke_select(p, 11u) && g_fs.pixel_ticket == ticket);
    g_current = 0;
    fx_z63_refresh_pending_menu(&g_port);
    assert(fx_z63_pixel_pending() == 1 && !g_destination);
    assert(!invoke_select(p, 11u));
    g_fs.pixel_ticket = PX_STARTED;
    for (unsigned i = 0; i < 101; ++i) fx_z63_refresh_pending_menu(&g_port);
    assert(fx_z63_pixel_pending() == 4 && !g_destination && !invoke_select(p, 11u));
    g_fs.pixel_timeout = 0u;
    g_fs.pixel_ticket = PX_IDLE;
    assert(!invoke_select(p, 11u));
    g_fs.pixel_ticket = PX_FAILED;
    fx_z63_refresh_pending_menu(&g_port);
    assert(fx_z63_pixel_pending() == 3 && !g_destination);
    assert(!invoke_select(p, 11u) && fx_z63_pixel_pending() == 2);
    g_fs.pixel_ticket = PX_STARTED;
    FxZ63Menu2Slot *sl = &g_fs.menu2.slots[1];
    sl->in_use = sl->visible = sl->enabled = 1u;
    sl->place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x33bu);
    sl->control = FX_Z63_MENU2_CONTROL_LIST;
    memcpy(sl->id, "pxshift.retouch", sizeof("pxshift.retouch"));
    sl->list_total = 10u;
    fx_z63_refresh_pending_menu(&g_port);
    assert(!g_destination);
    sl->owner = 1u;
    sl->enabled = 0u;
    fx_z63_refresh_pending_menu(&g_port);
    assert(!g_destination);
    sl->enabled = 1u;
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_destination == ((Z63_PAGE_LIST << 16) | 2u) && !sl->event_count);
    assert(g_fs.menu2.list_slot_idx == 1u && g_fs.menu2.list_origin == p->identity);
    g_destination = 0u;
    fx_z63_refresh_pending_menu(&g_port);
    assert(!g_destination);
    g_current = 0;
    p = fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h);
    assert(p && ((FxNativeDescriptor *)p->descriptor)->count == 12u && invoke_select(p, 11u));
    /* Loading can finish before the list appears. Back still cancels navigation. */
    sl->visible = 0u;
    g_fs.pixel_ticket = PX_IDLE;
    assert(!invoke_select(p, 11u));
    g_fs.pixel_ticket = PX_STARTED;
    g_current = 0;
    fx_z63_refresh_pending_menu(&g_port);
    sl->visible = 1u;
    g_current = p;
    fx_z63_refresh_pending_menu(&g_port);
    assert(!g_destination && !sl->event_count);
    fx_z63_menu_svc_free(&g_fs);
}

static FxResult start_pixel(FxPortState *s, uint32_t i, uint32_t ticket, FxDemandCheck valid) {
    assert(i == 0u && s->deferred_slots == 1u && valid(s, i, ticket));
    s->deferred_slots = 0u;
    return FX_OK;
}

static void test_pixel_reentry(void) {
    setup_common();
    /* A successful menu attach keeps the claim until teardown. */
    g_port.menu_claiming = 1u;
    g_port.menu_attached = 1u;
    init_mock_native_page(0x33bu, 11u);
    uint8_t catalog[FX_BOOTPKG_MENU_ROW_BYTES] = {0};
    strcpy((char *)catalog, "pixshift");
    strcpy((char *)catalog + 16, "org.m6ga.pixel_shift");
    strcpy((char *)catalog + 48, "pixel_shift");
    catalog[80] = FX_Z63_MENU_PLACE_CAT_PHOTO;
    catalog[FX_BOOTPKG_TRIGGER_OFFSET] = FX_BOOTPKG_PIXEL_IDLE;
    g_fs.gate.enabled_mask = UINT64_C(1) << 23;
    uint64_t launch;
    assert(fx_z63_install_switches(&g_port, catalog, 1u, &launch) == FX_OK && !launch);
    FxPlatformOwner owner = {.owner = 1u, .phase = FX_OWNER_RUNNING};
    _Atomic(FxPlatformOwner *) owners[] = {&owner};
    g_port.owners = owners;
    g_port.capacity = 1u;
    FxZ63Menu2State *m = &g_fs.menu2;
    FxZ63Menu2Row gate = {.size = sizeof(gate), .version = FX_Z63_MENU2_VERSION, .id = "pxshift.gate",
        .place = FX_Z63_MENU_PLACE_CAT_PHOTO, .control = FX_Z63_MENU2_CONTROL_TOGGLE,
        .visible = 1u, .enabled = 1u, .value = 1u};
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .id = "pxshift.retouch",
        .place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x33bu), .control = FX_Z63_MENU2_CONTROL_LIST};
    FxServiceReply reply = {0};
    int h = 0;
    FxNativePage *p = fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h);
    assert(p && h);
    assert(!fx_z63_pixel_idle(0) && !fx_z63_pixel_idle(&g_port));
    assert(g_port.reclaim_slots == 1u);
    void *labels = 0;
    p->content = 1u; /* Nikon retains the projected parent across visits. */
    for (uint32_t round = 1u; round <= 100u; ++round) {
        assert(fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h) == p);
        assert(((FxNativeDescriptor *)p->descriptor)->count == 12u);
        assert(find_text_row(p, slot_text(0) + Z63_PIXEL_TITLE) == 11);
        assert(fx_z63_pixel_pending() == 1 && !invoke_select(p, 11u));
        assert((g_fs.pixel_ticket & 3u) == PX_REQUEST);
        assert(!fx_z63_pixel_idle(&g_port));
        owner.generation = round;
        uint64_t token = 71u + round, cookie = 1u;
        fx_z63_demand_tick(&g_port, start_pixel);
        assert((g_fs.pixel_ticket & 3u) == PX_STARTED && !g_port.deferred_slots);
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_REGISTER, &gate, sizeof(gate), &reply) == FX_OK);
        assert(!m->slots[0].visible && reply.value[0] == 2u);
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_REGISTER, &row, sizeof(row), &reply) == FX_OK);
        assert(reply.value[0] == 3u);
        FxZ63MenuHandle req = {(uint32_t)reply.value[0], 0u};
        FxZ63Menu2ListChunk chunk = {.handle = req.handle, .count = 10u, .total = 10u,
            .selected = FX_Z63_MENU2_LIST_NO_SELECTION};
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        if (round == 1u) labels = m->slots[2].list_labels;
        assert(labels && m->slots[2].list_labels == labels);
        FxZ63Menu2Update show = {.handle = req.handle, .visible = 1u, .enabled = 1u, .value = Z63_PIXEL_IDLE_ACK};
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_UPDATE, &show, sizeof(show), &reply) == FX_OK);
        g_current = &g_core.page;
        assert(!fx_z63_pixel_idle(&g_port)); /* pending open */
        g_current = p;
        fx_z63_refresh_pending_menu(&g_port);
        assert(g_destination == ((Z63_PAGE_LIST << 16) | 2u));
        g_destination = 0u;
        FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
        assert(list && m->list_slot_idx == 2u && m->list_origin == p->identity);
        assert(!fx_z63_pixel_idle(&g_port)); /* projected Retouch */
        g_current = fx_port_stock_page(2u, 0x33bu);
        assert(!fx_z63_pixel_idle(&g_port));
        g_current = list;
        assert(!fx_z63_pixel_idle(&g_port));
        list->surface = 7u;
        list->content = 9u;
        g_current = 0;
        assert(!fx_z63_pixel_idle(&g_port));
        g_current = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_PHOTO, &h);
        assert(g_current && !fx_z63_pixel_idle(&g_port));
        g_current = &g_core.page;
        assert(m->list_parent && fx_z63_pixel_idle(&g_port)); /* Back retains both widgets */
        g_port.menu_attached = 0u;
        assert(!fx_z63_pixel_idle(&g_port));
        g_port.menu_attached = 1u;
        g_core.page.previous = (uintptr_t)list;
        assert(!fx_z63_pixel_idle(&g_port));
        g_core.page.previous = 0u;
        g_fs.projection.pending_open = (uintptr_t)p;
        assert(!fx_z63_pixel_idle(&g_port));
        g_fs.projection.pending_open = 0u;
        g_fs.pixel_timeout = 1u;
        assert(!fx_z63_pixel_idle(&g_port));
        g_fs.pixel_timeout = 0u;
        owner.binding_lock = 1u;
        assert(!fx_z63_pixel_idle(&g_port));
        owner.binding_lock = 0u;
        ++owner.generation;
        assert(!fx_z63_pixel_idle(&g_port));
        --owner.generation;
        fx_z63_menu2_push_event(&m->slots[1], 1u, 1u);
        assert(!fx_z63_pixel_idle(&g_port));
        FxZ63MenuHandle toggle = {2u, 0u};
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_EVENT, &toggle, sizeof(toggle), &reply) == FX_OK);
        assert(invoke_select(list, 2u));
        g_current = &g_core.page;
        assert(!fx_z63_pixel_idle(&g_port));
        /* A stale SHOW must not outlive the queued press. */
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_UPDATE, &show, sizeof(show), &reply) == FX_OK);
        assert(!fx_z63_pixel_idle(&g_port));
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_EVENT, &req, sizeof(req), &reply) == FX_OK);
        assert(!fx_z63_pixel_idle(&g_port));
        show.value = 0u; /* cancellable work, pending confirmation or old plugin */
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_UPDATE, &show, sizeof(show), &reply) == FX_OK);
        assert(!fx_z63_pixel_idle(&g_port));
        show.value = Z63_PIXEL_IDLE_ACK;
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_UPDATE, &show, sizeof(show), &reply) == FX_OK);
        assert(fx_z63_pixel_idle(&g_port));
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(!fx_z63_pixel_idle(&g_port));
        assert(menu_call_as(&owner, token, FX_Z63_MENU2_UPDATE, &show, sizeof(show), &reply) == FX_OK);
        assert(menu_call_as(&owner, token - 1u, FX_Z63_MENU2_UNREGISTER, &req, sizeof(req), &reply) == FX_STALE);
        m->lock = 1u;
        assert(!fx_z63_pixel_idle(&g_port));
        assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &owner, token, &cookie, 0, 0) == FX_BUSY);
        assert(m->lock && cookie && m->slots[2].in_use);
        m->lock = 0u;
        g_fs.pixel_stopping = 1u;
        assert(g_port.menu_claiming && g_port.menu_attached);
        assert(fx_z63_pixel_idle(&g_port) && !invoke_select(p, 11u));
        g_current = &g_core.page;
        if (round % 2u) {
            assert(menu_call_as(&owner, token, FX_Z63_MENU2_UNREGISTER, &req, sizeof(req), &reply) == FX_OK);
            assert(!m->slots[2].in_use && !g_fs.list_built);
            assert(m->list_origin == p->identity); /* Back target survives owner unload */
            uint32_t hdr; memcpy(&hdr, g_fs.list_menu.header + 68u, sizeof(hdr)); assert(hdr == Z63_TEXT_EMPTY);
            FxNativePage *rel = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
            assert(rel == list && list->surface == 7u && list->content == 9u && list->descriptor);
            memcpy(&hdr, g_fs.list_menu.header + 68u, sizeof(hdr)); assert(hdr >= Z63_TEXT_M2_BASE);
            check_back(rel, p); /* STAY + back_to_group returns to Retouch, not 0 */
            g_destination = 0u; g_current = &g_core.page;
        }
        assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, &owner, token, &cookie, 0, 0) == FX_OK);
        assert(!cookie && m->slots[0].visible && !m->slots[1].in_use && !m->slots[2].in_use);
        assert(!fx_z63_pixel_idle(&g_port));
        FxZ63Menu2Slot *photo[2];
        assert(fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_PHOTO, photo, 2u) == 1u);
        assert(photo[0] == &m->slots[0] && !photo[0]->list_labels);
        assert(g_fs.projection.dynamic[0]->pixel_labels == labels);
        assert(!m->slots[2].list_labels && !m->list_slot_idx && !m->list_parent && m->list_origin == p->identity);
        assert(invoke_select(list, 0u) && !m->slots[0].event_count && !m->slots[2].event_count);
        g_current = &g_core.page;
        /* Simulate the loader rearming only after successful STOP. */
        g_port.deferred_slots = 1u;
        g_fs.pixel_ticket = (g_fs.pixel_ticket & ~3u) + 4u;
        g_fs.pixel_stopping = 0u;
        fx_z63_refresh_pending_menu(&g_port);
        assert(!g_destination && !g_fs.projection.dynamic[1]);
    }
    fx_z63_menu_svc_free(&g_fs);
    assert(!g_fs.projection.dynamic[0]);
}

/* The paging fixture has no video override. Fault fallback is exercised
 * separately in the Menu3 projection fixture. */
int fx_z63_video_native_faulted(void) { return 0; }
static uint32_t rate_pick, rate_commits, rate_reject;
int fx_z63_video_menu_rate(uint32_t owner, uint32_t generation, uint32_t item) {
    assert(owner == 7u && generation == 3u && item < 5u);
    rate_pick = item;
    ++rate_commits;
    return rate_reject ? 0 : 2;
}

/* The video quality choice belongs next to N-RAW even with other video extensions.
 * A selection must keep its own event table when it moves inside the stock rows. */
static void test_h265_quality(void) {
    setup_common();
    FxPlatformOwner owner = {.owner = 7u, .generation = 3u};
    rate_pick = rate_commits = rate_reject = 0u;
    init_mock_native_page(0x10au, 45u);
    int ix = find_mock_native(0x10au), h = 0;
    FxNativeRow *stock = g_stock_native_rows[ix];
    uintptr_t *events = g_stock_native_events[ix];
    stock[9].word[6] = 0x31b5u;
    FxServiceReply reply = {0};
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_PLACE_INFO, 0, 0u, &reply) == FX_OK);
    assert(FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265 == 21u && (reply.value[0] & (1u << 21)));
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .id = "vidrate.h265",
        .place = FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265, .control = FX_Z63_MENU2_CONTROL_CHOICE,
        .visible = 1u, .enabled = 1u, .title_zh = u"视频品质（H265）", .help_zh = u"H.265"};
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_REGISTER, &row, sizeof(row), &reply) == FX_ARGUMENT);
    row.control = FX_Z63_MENU2_CONTROL_LIST;
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_REGISTER, &row, sizeof(row), &reply) == FX_OK);
    uint32_t slot = (uint32_t)reply.value[0] - 1u;
    FxZ63Menu2ListChunk chunk = {.handle = slot + 1u, .total = 5u, .count = 5u, .selected = 0u,
        .labels = {u"100%", u"60%", u"45%", u"30%", u"20%"}};
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
    reg_mock_slot(95u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA, -5, FX_Z63_MENU2_CONTROL_TOGGLE, "video.extra");
    FxNativePage *root = fx_z63_lookup_page(&g_port, 2u, 0x10au, &h);
    assert(h && root && root != &g_stock_native[ix]);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)root->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    const uintptr_t *ev = (const uintptr_t *)d->events;
    assert(d->count == 47u && rows[9].word[6] == 0x31b5u && rows[10].word[6] == Z63_ROW_M2_BASE + slot);
    assert(rows[46].word[6] == Z63_ROW_M2_BASE + 95u && rows[10].word[1] == slot_text(slot) + 1u);
    assert((rows[10].word[4] & 0x41u) == 0x41u && ((const FxNativeEvent *)ev[10])[0].next == Z63_PAGE_LIST);
    for (uint32_t i = 0; i < 45u; ++i) {
        uint32_t j = i + (i > 9u);
        assert(!memcmp(rows + j, stock + i, sizeof(*rows)) && ev[j] == events[i]);
    }
    FxNativeTextProfile typography = {
        .row_lookup = (uintptr_t)quality_find, .value_lookup = (uintptr_t)quality_child,
        .value_child = 0x4dc0u, .set_alignment = (uintptr_t)quality_align,
        .row_bytes = 0x70u, .value_bytes = 0x118u,
    };
    uint64_t content[28] = {0}, state[2] = {0};
    FxNativeLayoutProfile layout = {.reset_check = (uintptr_t)test_reset_check};
    root->content = (uintptr_t)content;
    g_hal.ui.text = &typography;
    g_hal.ui.layout = &layout;
    g_nraw_value[3] = 3u;
    g_current = root;
    g_rate_aligned = 0u;
    /* The same open and a queued plugin update can land in one GUI tick. */
    atomic_store(&g_fs.projection.pending_open, (uintptr_t)root);
    atomic_store(&g_fs.menu2.dirty, 1u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_rate_aligned == 1u && !g_gui_locked && !g_fs.projection.pending_open);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_rate_aligned == 1u);
    /* A transient busy registry is not a request to hide the live option. */
    assert(g_row_visible[slot] && g_arrow_visible[slot]);
    atomic_store(&g_fs.menu2.lock, 1u);
    fx_z63_refresh_projection(&g_port, root);
    assert(g_row_visible[slot] && g_arrow_visible[slot] && g_fs.menu2.dirty);
    atomic_store(&g_fs.menu2.lock, 0u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_rate_aligned == 2u && !g_fs.menu2.dirty);
    /* A newer open supersedes the stale child before the lock is acquired. */
    atomic_store(&g_fs.projection.pending_open, (uintptr_t)&g_fs.list_menu.page);
    g_open_during_lock = root;
    atomic_store(&g_fs.menu2.dirty, 1u);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_rate_aligned == 3u && !g_fs.projection.pending_open);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_rate_aligned == 3u && !g_gui_locked);
    g_rate_aligned = 0u;
    FxZ63MenuHandle req = {chunk.handle, 0u};
    for (uint32_t n = 0; n < 5u; ++n) {
        g_current = root;
        g_nraw_value[6] = n & 1u;
        fx_z63_refresh_projection(&g_port, root);
        assert(g_rate_aligned == n + 1u && g_rate_value[6] == g_nraw_value[6]);
        assert(g_rate_value[2] == slot_text(slot) + Z63_H265_VALUE && !g_gui_locked);
        atomic_store(&g_fs.menu2.dirty, 0u);
        assert(invoke_select(root, 10u));
        assert(!g_fs.menu2.dirty); /* Do not refresh the outgoing parent. */
        FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
        assert(h && list && g_fs.menu2.list_origin == root->identity);
        const FxNativeDescriptor *ld = (const FxNativeDescriptor *)list->descriptor;
        assert(ld->count == 5u);
        assert(fx_native_page_row_index(list) == n);
        g_current = list;
        list->unknown[2] = (uintptr_t)state;
        g_checked_calls = g_checked_on = 0u;
        assert(!fx_z63_prepare_menu_page(&g_port, list));
        assert(g_checked_calls == 5u && g_checked_on == 1u && g_checked_row == Z63_ROW_LIST_BASE + n);
        /* A redraw after navigation must not pull the cursor back to the checked item. */
        list->selected = (uint16_t)((n + 2u) % 5u);
        assert(!fx_z63_prepare_menu_page(&g_port, list));
        assert(fx_native_page_row_index(list) == (n + 2u) % 5u);
        check_back(list, root);
        assert(g_fs.menu2.slots[slot].event_count == 0u);
        uint32_t pick = (n + 1u) % 5u;
        assert(((const FxNativeEvent *)((const uintptr_t *)ld->events)[pick])[0].next == 0x10au);
        uint32_t redraws = g_refreshed;
        rate_reject = 1u;
        (void)invoke_select(list, pick);
        assert(rate_commits == n * 2u + 1u && rate_pick == pick);
        assert(g_fs.menu2.slots[slot].list_selected == n && !g_fs.menu2.slots[slot].event_count);
        rate_reject = 0u;
        assert(invoke_select(list, pick));
        assert(rate_commits == n * 2u + 2u && rate_pick == pick);
        assert(g_refreshed == redraws); /* Native navigation returns to the parent. */
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_EVENT, &req, sizeof(req), &reply) == FX_OK);
        FxZ63Menu2Event event;
        memcpy(&event, reply.data, sizeof(event));
        assert(event.handle == chunk.handle && event.value == pick && event.event == 1u);
        assert(g_fs.menu2.slots[slot].list_selected == pick);
        chunk.selected = n; /* late restore in a worker that started before the click */
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(g_fs.menu2.slots[slot].list_selected == pick && !g_fs.menu2.dirty);
        chunk.selected = pick;
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(!g_fs.menu2.dirty); /* Identical plugin acknowledgement. */
        chunk.labels[0][FX_Z63_MENU2_LIST_LABEL_UTF16 - 2u] ^= 1u;
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(!g_fs.menu2.dirty); /* Padding after the terminator cannot change a label. */
        chunk.labels[0][FX_Z63_MENU2_LIST_LABEL_UTF16 - 2u] ^= 1u;
        chunk.labels[0][0] ^= 1u;
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(atomic_exchange(&g_fs.menu2.dirty, 0u)); /* A real change still redraws. */
        chunk.labels[0][0] ^= 1u;
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(atomic_exchange(&g_fs.menu2.dirty, 0u));
    }
    /* A fresh list (e.g. a restarted module) can restore preferences. */
    FxZ63Menu2ListChunk reset = {.handle = chunk.handle};
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &reset, sizeof reset, &reply) == FX_OK);
    assert(!g_fs.menu2.slots[slot].list_confirmed);
    chunk.selected = 2u; /* A 45% preference arriving from the WLM, without a click. */
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
    for (unsigned pass = 0; pass != 2; ++pass) {
        assert(invoke_select(root, (uint32_t)find_text_row(root, slot_text(slot))));
        FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
        assert(h && list && fx_native_page_row_index(list) == 2u);
        list->selected = 0u;
        check_back(list, root);
        assert(!g_fs.menu2.slots[slot].event_count);
    }
    chunk.selected = FX_Z63_MENU2_LIST_NO_SELECTION;
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
    assert(invoke_select(root, (uint32_t)find_text_row(root, slot_text(slot))));
    FxNativePage *unselected = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
    assert(h && unselected && !fx_native_page_row_index(unselected));
    /* Same list widget, but LUT selection is acknowledged asynchronously. */
    for (unsigned look = 0; look < 2; ++look) {
        FxZ63Menu2Slot *sl = &g_fs.menu2.slots[slot];
        FxZ63Menu2Slot saved = *sl;
        sl->place = FX_Z63_MENU_PLACE_OWN_PAGE;
        memcpy(sl->id, look ? "videocol.look" : "videocol.file", sizeof("videocol.file"));
        chunk.selected = 1u;
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        assert(invoke_select(unselected, 3u));
        assert(sl->list_selected == 1u && sl->value == 1u);
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_EVENT, &req, sizeof(req), &reply) == FX_OK);
        FxZ63Menu2Event click;
        memcpy(&click, reply.data, sizeof(click));
        assert(click.value == 3u);
        chunk.selected = 3u;
        assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
        uint64_t next = 0x712u;
        assert(sl->list_selected == 3u && sl->value == 3u &&
               z63_h265_list_entry(&g_fs.menu2, 0u, &next) == 3u && next == 0x712u);
        assert(z63_h265_list_entry(&g_fs.menu2, 2u, &next) == 2u);
        /* A 32-row list must never expose partially uploaded labels. */
        FxZ63Menu2ListChunk part = {.handle=chunk.handle, .total=32u, .count=12u, .selected=31u};
        uint16_t first = sl->list_labels[0][0];
        atomic_store(&g_fs.menu2.dirty, 0u);
        for (unsigned pass=0u; pass<2u; ++pass) {
            part.offset=0u; part.count=12u;
            part.labels[0][0]=(uint16_t)('A'+pass);
            assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_OK);
            assert(sl->list_total==5u && sl->list_selected==3u && sl->list_labels[0][0]==first);
            assert(!atomic_load(&g_fs.menu2.dirty));
            if (!pass) {
                part.offset=24u; part.count=8u;
                assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_ARGUMENT);
            }
        }
        part.offset=12u;
        assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_OK);
        assert(sl->list_total==5u && !atomic_load(&g_fs.menu2.dirty));
        part.offset=24u; part.count=8u; part.labels[7][0]='Z';
        assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&part,sizeof part,&reply)==FX_OK);
        assert(sl->list_total==32u && sl->list_selected==31u && sl->value==31u);
        assert(sl->list_labels[0][0]=='B' && sl->list_labels[31][0]=='Z' && atomic_load(&g_fs.menu2.dirty));
        assert(menu_call_as(&owner,71u,FX_Z63_MENU2_LIST_SET,&chunk,sizeof chunk,&reply)==FX_OK);
        fx_port_release(sl->lut_upload);
        *sl = saved;
    }
    g_current = root;
    g_fs.menu2.slots[slot].visible = 0u;
    g_rate_value[2] = 0u;
    fx_z63_refresh_projection(&g_port, root);
    assert(!g_rate_value[2] && g_rate_aligned == 5u);
    g_fs.menu2.slots[slot].visible = 1u;
    g_current = 0;
    fx_z63_refresh_projection(&g_port, root);
    assert(g_rate_aligned == 5u && !g_gui_locked);
    root->content = 0u;
    g_hal.ui.layout = 0;
    g_hal.ui.text = 0;
    stock[9].word[6] = 0x1111u;
    root = fx_z63_lookup_page(&g_port, 2u, 0x10au, &h);
    assert(root && find_text_row(root, slot_text(slot)) < 0 && find_text_row(root, slot_text(95u)) == 45);
    stock[9].word[6] = 0x31b5u;
    root = fx_z63_lookup_page(&g_port, 2u, 0x10au, &h);
    assert(root && find_text_row(root, slot_text(slot)) == 10);
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_UNREGISTER, &req, sizeof(req), &reply) == FX_OK);
    assert(!invoke_select(root, 10u));
    g_current = 0;
    root = fx_z63_lookup_page(&g_port, 2u, 0x10au, &h);
    assert(root && find_text_row(root, slot_text(slot)) < 0 && find_text_row(root, slot_text(95u)) == 45);
    fx_z63_menu_svc_free(&g_fs);
}

static void test_retouch_list_refresh(void) {
    setup_common();
    init_mock_native_page(0x33bu, 11u);
    FxNativePage *stock = fx_port_stock_page(2u, 0x33bu);
    const FxNativeDescriptor *base = (const FxNativeDescriptor *)stock->descriptor;
    FxServiceReply reply = {0};
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .id = "retouch.list",
                         .place = FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x33bu), .control = FX_Z63_MENU2_CONTROL_LIST};
    assert(menu_call(FX_Z63_MENU2_REGISTER, &row, sizeof(row), &reply) == FX_OK);
    FxZ63Menu2ListChunk chunk = {.handle = (uint32_t)reply.value[0], .total = 10u, .count = 10u};
    assert(menu_call(FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
    int h = 0;
    assert(!fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h) && !h);
    FxZ63Menu2Update update = {.handle = chunk.handle, .visible = 1u, .enabled = 1u};
    assert(menu_call(FX_Z63_MENU2_UPDATE, &update, sizeof(update), &reply) == FX_OK);
    FxNativePage *p = fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h);
    assert(h && p && p != stock && p->identity == stock->identity);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    assert(d->count == 12u && !memcmp((void *)d->rows, (void *)base->rows, 11u * sizeof(FxNativeRow)));
    assert(!memcmp((void *)d->events, (void *)base->events, 11u * sizeof(uintptr_t)));
    assert(invoke_select(p, 11u));
    FxNativePage *list = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_LIST, &h);
    assert(list && list == &g_fs.list_menu.page);
    check_back(list, p);
    assert(invoke_select(list, 8u));
    FxZ63MenuHandle req = {chunk.handle, 0u};
    assert(menu_call(FX_Z63_MENU2_EVENT, &req, sizeof(req), &reply) == FX_OK);
    FxZ63Menu2Event event;
    memcpy(&event, reply.data, sizeof(event));
    assert(reply.bytes == sizeof(event) && event.handle == chunk.handle && event.event == 1u &&
           event.value == 8u && !event.reserved);
    uint32_t before = g_refreshed;
    chunk.labels[8][0] = '*';
    assert(menu_call(FX_Z63_MENU2_LIST_SET, &chunk, sizeof(chunk), &reply) == FX_OK);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_refreshed == before + 1u && g_last_refresh_page == list && list->selected == 8u);
    assert(menu_call(FX_Z63_MENU2_UNREGISTER, &req, sizeof(req), &reply) == FX_OK);
    assert(invoke_select(list, 8u) && !g_fs.menu2.slots[chunk.handle - 1u].event_count);
    h = 0;
    assert(!fx_z63_lookup_page(&g_port, 2u, 0x33bu, &h) && !h);
    fx_z63_menu_svc_free(&g_fs);
}

static void test_dynamic_native_page(void) {
    setup_common();
    init_mock_native_page(CUSTOM_ID, 2u);
    int i = find_mock_native(CUSTOM_ID), h = 0;
    uintptr_t cb[5] = {(uintptr_t)stock_open, 1u, 2u, 3u, 4u};
    g_stock_native[i].callbacks = (uintptr_t)cb;
    g_stock_native[i].identity = (CUSTOM_ID << 16) | 15u;
    assert(!fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h) && !h);
    FxServiceReply a = {0};
    assert(menu_call(FX_Z63_MENU2_PLACE_INFO, 0, 0u, &a) == FX_OK);
    assert(a.value[0] & (1u << FX_Z63_MENU_PLACE_NATIVE_SETUP));
    assert(a.value[1] == FX_Z63_MENU_PLACE_NATIVE_PAGE_FLAG);
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .id = "dyn.choice",
                         .visible = 1u, .enabled = 1u, .control = FX_Z63_MENU2_CONTROL_CHOICE, .option_count = 3u};
    const uint32_t bad[] = {FX_Z63_MENU_PLACE_NATIVE_PAGE(0u, CUSTOM_ID), FX_Z63_MENU_PLACE_NATIVE_PAGE(16u, CUSTOM_ID),
                            FX_Z63_MENU_PLACE_NATIVE_PAGE(1u, 0u), 0x810103a5u};
    for (unsigned j = 0; j < sizeof(bad) / sizeof(*bad); ++j) {
        row.place = bad[j];
        assert(menu_call(FX_Z63_MENU2_REGISTER, &row, sizeof(row), &a) == FX_ARGUMENT);
    }
    row.place = FX_Z63_MENU_PLACE_NATIVE_PAGE(15u, CUSTOM_ID);
    assert(row.place == 0x800f03a5u && FX_Z63_MENU_PLACE_IS_NATIVE_PAGE(row.place));
    assert(FX_Z63_MENU_PLACE_PAGE_GROUP(row.place) == 15u && FX_Z63_MENU_PLACE_PAGE_ID(row.place) == CUSTOM_ID);
    assert(menu_call(FX_Z63_MENU2_REGISTER, &row, sizeof(row), &a) == FX_OK && a.value[0] == 1u);
    assert(!fx_z63_lookup_page(&g_port, 2u, CUSTOM_ID, &h) && !h);
    assert(!fx_z63_lookup_page(&g_port, 271u, CUSTOM_ID, &h) && !h);
    assert(!g_fs.projection.dynamic[0]);
    FxZ63Menu2Slot *tmp[1];
    assert(!fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_OTHER, tmp, 1u));
    assert(!fx_z63_menu2_place_slots(&g_fs, FX_Z63_MENU_PLACE_CAT_SYSTEM, tmp, 1u));
    atomic_store(&g_fs.gate.master_on, 0u);
    assert(!fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h) && !h && !g_fs.projection.dynamic[0]);
    atomic_store(&g_fs.gate.master_on, 1u);
    FxNativePage *p = fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h);
    assert(p && h && p->identity == g_stock_native[i].identity);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    assert(d->count == 3u && find_text_row(p, slot_text(0)) == 2);
    assert(!memcmp((const void *)d->rows, g_stock_native_rows[i], 2u * sizeof(FxNativeRow)));
    assert(!memcmp((const void *)d->events, g_stock_native_events[i], 2u * sizeof(uintptr_t)));
    g_current = p;
    const uintptr_t *pc = (const uintptr_t *)p->callbacks;
    assert(pc != cb && !memcmp(pc + 1, cb + 1, 3u * sizeof(*pc)) && pc[4] != cb[4]);
    test_gui_lock(0);
    assert(((uint64_t (*)(FxNativePage *))pc[0])(p) == 73u);
    test_gui_unlock(0);
    assert(g_widget_enabled[0] && g_row_visible[0]);
    p->selected = 2u;
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[2];
    uint32_t (*click)(void *) = (uint32_t (*)(void *))ev[0].callback;
    assert(click(0) && g_fs.menu2.slots[0].event_count == 1u && g_fs.menu2.slots[0].value == 1u);
    FxZ63Menu2Update upd = {.handle = 1u, .enabled = 1u};
    assert(menu_call(FX_Z63_MENU2_UPDATE, &upd, sizeof(upd), &a) == FX_OK);
    fx_z63_refresh_pending_menu(&g_port);
    assert(!g_row_visible[0] && !g_widget_enabled[0] && !click(0));
    h = 0;
    assert(!fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h) && !h);
    upd.visible = 1u;
    assert(menu_call(FX_Z63_MENU2_UPDATE, &upd, sizeof(upd), &a) == FX_OK);
    fx_z63_refresh_pending_menu(&g_port);
    assert(g_row_visible[0] && g_widget_enabled[0]);
    FxZ63MenuHandle handle = {1u, 0u};
    assert(menu_call(FX_Z63_MENU2_UNREGISTER, &handle, sizeof(handle), &a) == FX_OK);
    assert(!fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h) && !h);
    assert(menu_call(FX_Z63_MENU2_REGISTER, &row, sizeof(row), &a) == FX_OK && a.value[0] == 1u);
    assert(fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h) == p && h && p->selected == 2u);
    int enabled = 1, handled = 0;
    fx_z63_row_value(&g_port, p, Z63_ROW_M2_BASE, &enabled, &handled);
    assert(handled && !enabled && !click(0) && !g_fs.menu2.slots[0].event_count);
    g_current = 0;
    assert(fx_z63_lookup_page(&g_port, 15u, CUSTOM_ID, &h) == p);
    g_current = p;
    assert(click(0) && g_fs.menu2.slots[0].event_count == 1u);
    uint64_t cookie = 1u;
    assert(fx_z63_menu_resource(0, FX_RESOURCE_DETACH, 0, 0, 71u, &cookie, 0, 0) == FX_OK);
    assert(!click(0));
    g_current = 0;
    fx_z63_menu_svc_free(&g_fs);
    assert(!g_fs.projection.dynamic[0]);
}

static void test_native_replaces_category_slot(void) {
    setup_common();
    put_slot(0u, FX_Z63_MENU_PLACE_CAT_PHOTO, 1u, FX_Z63_MENU2_CONTROL_TOGGLE, 0, 1u);
    int h = 0;
    FxNativePage *photo = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_PHOTO, &h);
    prepare_page(photo, 1u);
    FxZ63MenuHandle handle = {1u, 0u};
    FxServiceReply a = {0};
    g_fs.menu2.slots[0].token = 71u;
    assert(menu_call(FX_Z63_MENU2_UNREGISTER, &handle, sizeof(handle), &a) == FX_OK);
    FxZ63Menu2Row row = {.size = sizeof(row), .version = FX_Z63_MENU2_VERSION, .id = "dyn.one",
                         .place = FX_Z63_MENU_PLACE_NATIVE_PAGE(1u, 43u), .visible = 1u, .enabled = 1u,
                         .control = FX_Z63_MENU2_CONTROL_TOGGLE};
    assert(menu_call(FX_Z63_MENU2_REGISTER, &row, sizeof(row), &a) == FX_OK && a.value[0] == 1u);
    assert(!invoke_select(photo, 0u) && !g_fs.menu2.slots[0].event_count);
    init_mock_native_page(43u, 2u);
    h = 0;
    assert(!fx_z63_lookup_page(&g_port, 1u, 43u, &h) && !h);
    g_stock_native[find_mock_native(43u)].identity = (43u << 16) | 1u;
    FxNativePage *p = fx_z63_lookup_page(&g_port, 1u, 43u, &h);
    assert(p && h && find_text_row(p, slot_text(0)) == 2);
    h = 0;
    assert(!fx_z63_lookup_page(&g_port, 2u, 43u, &h) && !h);
    fx_z63_menu_svc_free(&g_fs);
}

static void test_luotianyi_subpage_registration(void) {
    setup_common();
    FxPlatformOwner owner = {.owner = 14u, .generation = 1u};
    FxServiceReply reply = {0};
    FxZ63Menu2Row page = {
        .size = sizeof(page), .version = FX_Z63_MENU2_VERSION,
        .id = "luotianyi.menu", .place = FX_Z63_MENU_PLACE_CAT_VIDEO,
        .control = FX_Z63_MENU2_CONTROL_SUBPAGE, .order = 100,
        .title_zh = u"Project LuoTianyi", .title_en = u"Project LuoTianyi",
        .help_zh = u"底噪滤波与电平表开关", .help_en = u"Filter and meter switches",
        .visible = 1u, .enabled = 1u,
    };
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_REGISTER, &page, sizeof(page), &reply) == FX_OK);
    const uint32_t parent = (uint32_t)reply.value[0];
    FxZ63Menu2Row row = {
        .size = sizeof(row), .version = FX_Z63_MENU2_VERSION,
        .id = "luotianyi.r0", .place = FX_Z63_MENU_PLACE_OWN_PAGE,
        .control = FX_Z63_MENU2_CONTROL_CHOICE, .order = 10,
        .title_zh = u"海边城底噪滤波", .title_en = u"Noise filter",
        .help_zh = u"开启或关闭底噪滤波", .help_en = u"Toggle noise filter",
        .options = {u"关闭", u"关闭"}, .option_count = 2u,
        .visible = 1u, .enabled = 1u,
    };
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_REGISTER, &row, sizeof(row), &reply) == FX_OK);
    const uint32_t child = (uint32_t)reply.value[0];
    assert(g_fs.menu2.slots[parent - 1u].owner == 14u &&
           g_fs.menu2.slots[child - 1u].owner == 14u);
    strcpy(row.id, "luotianyi.r1");
    row.control = FX_Z63_MENU2_CONTROL_STATUS;
    row.order = 20;
    row.option_count = 1u;
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_REGISTER, &row, sizeof(row), &reply) == FX_OK);
    page.option_count = 1u;
    assert(menu_call_as(&owner, 71u, FX_Z63_MENU2_REGISTER, &page, sizeof(page), &reply) == FX_ARGUMENT);
    fx_z63_menu_svc_free(&g_fs);
}

static void test_dynamic_limits_and_static_mix(void) {
    setup_common();
    int h = 0;
    for (uint32_t i = 0; i <= Z63_DYNAMIC_PAGE_MAX; ++i) {
        init_mock_native_page(CUSTOM_ID + i, 2u);
        reg_mock_slot(i, FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, CUSTOM_ID + i), 0, FX_Z63_MENU2_CONTROL_LIST, "page");
    }
    for (uint32_t i = 1u; i <= 8u; ++i)
        reg_mock_slot(10u + i, FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, CUSTOM_ID), -(int32_t)i,
                      FX_Z63_MENU2_CONTROL_SUBPAGE, "sub");
    init_mock_native_page(CUSTOM_ID, 64u);
    assert(!fx_z63_lookup_page(&g_port, 2u, CUSTOM_ID, &h) && !h && !g_fs.projection.dynamic[0]);
    init_mock_native_page(CUSTOM_ID, 63u);
    FxNativePage *p = fx_z63_lookup_page(&g_port, 2u, CUSTOM_ID, &h);
    assert(p && h && find_text_row(p, slot_text(18)) == 63);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)p->descriptor;
    assert(d->count == 64u);
    init_mock_native_page(CUSTOM_ID, 2u);
    assert(fx_z63_lookup_page(&g_port, 2u, CUSTOM_ID, &h) == p);
    assert(d->count == 10u && find_text_row(p, slot_text(0)) == -1);
    assert(((const FxNativeEvent *)((const uintptr_t *)d->events)[2])[0].next == Z63_PAGE_OWN);
    for (uint32_t i = 1; i < Z63_DYNAMIC_PAGE_MAX; ++i)
        assert(fx_z63_lookup_page(&g_port, 2u, CUSTOM_ID + i, &h));
    h = 0;
    const uint32_t last = CUSTOM_ID + Z63_DYNAMIC_PAGE_MAX;
    assert(!fx_z63_lookup_page(&g_port, 2u, last, &h) && !h);
    g_current = p;
    g_fs.menu2.slots[0].visible = 0u;
    for (uint32_t i = 11u; i <= 18u; ++i) g_fs.menu2.slots[i].visible = 0u;
    assert(!fx_z63_lookup_page(&g_port, 2u, last, &h) && !h);
    g_current = 0;
    assert(fx_z63_lookup_page(&g_port, 2u, last, &h) == p && h && p->identity == ((last << 16) | 2u));
    assert(((const FxNativeEvent *)((const uintptr_t *)d->events)[2])[0].next == Z63_PAGE_LIST);

    /* A full dynamic pool cannot displace a static page or its original places. */
    init_mock_native_page(0x10au, 2u);
    reg_mock_slot(20u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA, 3, FX_Z63_MENU2_CONTROL_TOGGLE, "extra");
    reg_mock_slot(21u, FX_Z63_MENU_PLACE_NATIVE_PAGE(2u, 0x10au), 0, FX_Z63_MENU2_CONTROL_CHOICE, "generic");
    reg_mock_slot(22u, FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW, -4, FX_Z63_MENU2_CONTROL_TOGGLE, "raw");
    FxNativePage *video = fx_z63_lookup_page(&g_port, 2u, 0x10au, &h);
    assert(video && find_text_row(video, slot_text(22)) == 2 && find_text_row(video, slot_text(21)) == 3);
    assert(find_text_row(video, slot_text(20)) == 4);
    fx_z63_menu_svc_free(&g_fs);
}

typedef struct {
    uint8_t row_buf[0x70];
    uint8_t holder[0x120];
    uint8_t icon[0xe8];
    uint32_t row_id;
    int active_holder, active_icon, disabled_holder, dirty_holder, dirty_icon;
} MockSliderWidget;

static MockSliderWidget g_sliders[FX_NATIVE_ROWS];
static uint32_t g_slider_count;
static uint32_t g_slider_draw_sentinel = 0x11223344u;
static FxNativePage *g_slider_page;

static void *slider_lookup_row(uint32_t id, void *content) {
    (void)content;
    for (uint32_t i = 0u; i < g_slider_count; ++i)
        if (g_sliders[i].row_id == id) return g_sliders[i].row_buf;
    return 0;
}
static void *slider_lookup_child(void *row, uint32_t child) {
    if (child != 0x4dc0u) return 0;
    for (uint32_t i = 0u; i < g_slider_count; ++i)
        if (g_sliders[i].row_buf == row) return g_sliders[i].holder;
    return 0;
}
static void slider_set_active(void *obj, uint32_t active) {
    for (uint32_t i = 0u; i < g_slider_count; ++i) {
        if (g_sliders[i].holder == obj) g_sliders[i].active_holder = (int)active;
        if (g_sliders[i].icon == obj) g_sliders[i].active_icon = (int)active;
    }
}
static void slider_set_disabled(void *obj, uint32_t dis) {
    for (uint32_t i = 0u; i < g_slider_count; ++i)
        if (g_sliders[i].holder == obj) g_sliders[i].disabled_holder = (int)dis;
}
static void slider_mark_dirty(void *obj, uint32_t dirty) {
    assert(dirty == 1u);
    for (uint32_t i = 0u; i < g_slider_count; ++i) {
        if (g_sliders[i].holder == obj) ++g_sliders[i].dirty_holder;
        if (g_sliders[i].icon == obj) ++g_sliders[i].dirty_icon;
    }
}
static void *slider_current_page(void) { return g_slider_page; }
static uint32_t slider_icon_word(const MockSliderWidget *w, uint32_t off) {
    uint32_t v = 0u;
    memcpy(&v, w->icon + off, 4u);
    return v;
}
static void init_slider_widget(uint32_t idx, uint32_t row_id) {
    MockSliderWidget *w = &g_sliders[idx];
    memset(w, 0, sizeof(*w));
    w->row_id = row_id;
    w->active_holder = w->active_icon = w->disabled_holder = -1;
    uintptr_t draw = (uintptr_t)&g_slider_draw_sentinel;
    memcpy(w->row_buf + 0x48u, &draw, sizeof(draw));
    void *icon = w->icon;
    memcpy(w->holder + 0x118u, &icon, sizeof(icon));
    uint32_t kind = 0x4debu;
    memcpy(w->icon, &kind, 4u);
}

static void test_sliders_and_merged_system_menu(void) {
    setup_common();
    /* Old Z63_PAGE_CAT_DEBUG lookup redirects to Z63_PAGE_CAT_SYSTEM. */
    int h = 0;
    FxNativePage *sys = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_DEBUG, &h);
    assert(h == 1 && sys == &g_fs.cat_menus[3].page);
    /* Register one CAT_SYSTEM toggle, one CAT_DEBUG toggle, one SUBPAGE, and one STATUS. */
    put_slot(0u, FX_Z63_MENU_PLACE_CAT_SYSTEM, 1u, FX_Z63_MENU2_CONTROL_TOGGLE, 10, 1u);
    g_fs.menu2.slots[0].value = 1u;
    put_slot(1u, FX_Z63_MENU_PLACE_CAT_DEBUG, 2u, FX_Z63_MENU2_CONTROL_TOGGLE, 5, 1u);
    g_fs.menu2.slots[1].value = 0u;
    put_slot(2u, FX_Z63_MENU_PLACE_CAT_SYSTEM, 3u, FX_Z63_MENU2_CONTROL_SUBPAGE, 20, 1u);
    put_slot(3u, FX_Z63_MENU_PLACE_CAT_DEBUG, 4u, FX_Z63_MENU2_CONTROL_STATUS, 30, 1u);

    const FxNativeDescriptor *d = (const FxNativeDescriptor *)sys->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    g_slider_count = d->count;
    for (uint32_t i = 0u; i < d->count; ++i) init_slider_widget(i, rows[i].word[6]);

    FxNativeVisibilityProfile vis = {
        .current_page = (uintptr_t)slider_current_page,
        .row_lookup = (uintptr_t)slider_lookup_row,
        .set_active = (uintptr_t)slider_set_active,
        .row_draw = (uintptr_t)&g_slider_draw_sentinel,
        .child_lookup = (uintptr_t)slider_lookup_child,
        .row_bytes = 0x70u, .value_child = 0x4dc0u
    };
    FxNativeTextProfile txt = {.set_disabled = (uintptr_t)slider_set_disabled};
    FxNativeTitleProfile ttl = {.mark_dirty = (uintptr_t)slider_mark_dirty};
    FxNativeVisibilityProfile saved_vis = g_vis;
    g_vis = vis;
    g_hal.ui.text = &txt;
    g_hal.ui.title = &ttl;
    g_hal.ui.current_page = slider_current_page;
    g_slider_page = sys;
    g_current = sys;
    static uint8_t content_mem[0x100];
    sys->content = (uintptr_t)content_mem;
    g_ptp_active = 1;
    atomic_store(&g_ptp.enabled, 1u);
    atomic_store(&g_fs.gate.dev_mode, 0u);
    atomic_store(&g_startup.desired, FX_STARTUP_AUTO);
    atomic_store(&g_startup.phase, FX_STARTUP_RUNNING);
    fx_z63_prepare_menu_page(&g_port, sys);
    g_vis = saved_vis;
    g_hal.ui.text = 0;
    g_hal.ui.title = 0;
    g_hal.ui.current_page = test_current_page;

    /* Fixed slider rows: USB=ON, DEV=OFF, ENABLE=ON, SAFE_FMT=ON. */
    for (uint32_t i = 0u; i < SYSTEM_BUILTINS; ++i) {
        uint32_t rid = rows[i].word[6];
        MockSliderWidget *w = &g_sliders[i];
        if (rid == 0x7ff7u) {
            assert(w->active_holder == 1 && w->active_icon == 1 && w->disabled_holder == 0);
            assert(slider_icon_word(w, 0x08u) == 0x125cu && slider_icon_word(w, 0xd0u) == 0x125cu &&
                   slider_icon_word(w, 0xd4u) == 0x125du && slider_icon_word(w, 0xe0u) == 0u);
            assert(w->dirty_holder == 1 && w->dirty_icon == 1);
        } else if (rid == Z63_ROW_DEV_MODE) {
            assert(w->active_holder == 1 && w->active_icon == 1 && w->disabled_holder == 0);
            assert(slider_icon_word(w, 0x08u) == 0x125eu && slider_icon_word(w, 0xd0u) == 0x125eu &&
                   slider_icon_word(w, 0xd4u) == 0x125fu && slider_icon_word(w, 0xe0u) == 0u);
        } else if (rid == 0x7ff5u) {
            assert(w->active_holder == 1 && w->active_icon == 1 && w->disabled_holder == 0);
            assert(slider_icon_word(w, 0x08u) == 0x125cu);
        }
#ifdef FX_CARD_PORT_INPUTS
        else if (rid == 0x7ff8u) {
            assert(w->active_holder == 1 && w->active_icon == 1 && w->disabled_holder == 0);
            assert(slider_icon_word(w, 0x08u) == 0x125cu);
        }
#endif
    }
    /* Dynamic order: slot 1 (CAT_DEBUG, order 5, OFF), slot 0 (CAT_SYSTEM, order 10, ON),
     * slot 2 (SUBPAGE -> hidden slider), slot 3 (STATUS -> hidden slider), rest hidden. */
    assert(slot_from_text(rows[SYSTEM_BUILTINS + 0u].word[0]) == 1);
    assert(g_sliders[SYSTEM_BUILTINS + 0u].active_holder == 1 && slider_icon_word(&g_sliders[SYSTEM_BUILTINS + 0u], 0x08u) == 0x125eu);
    assert(slot_from_text(rows[SYSTEM_BUILTINS + 1u].word[0]) == 0);
    assert(g_sliders[SYSTEM_BUILTINS + 1u].active_holder == 1 && slider_icon_word(&g_sliders[SYSTEM_BUILTINS + 1u], 0x08u) == 0x125cu);
    assert(slot_from_text(rows[SYSTEM_BUILTINS + 2u].word[0]) == 2);
    assert(g_sliders[SYSTEM_BUILTINS + 2u].active_holder == 0 && g_sliders[SYSTEM_BUILTINS + 2u].active_icon == 0);
    assert(slot_from_text(rows[SYSTEM_BUILTINS + 3u].word[0]) == 3);
    assert(g_sliders[SYSTEM_BUILTINS + 3u].active_holder == 0 && g_sliders[SYSTEM_BUILTINS + 3u].active_icon == 0);
    assert(g_sliders[SYSTEM_BUILTINS + 4u].active_holder == 0 && g_sliders[SYSTEM_BUILTINS + 4u].active_icon == 0);

    /* Clicking CAT_DEBUG toggle row inside System page dispatches normally. */
    assert(invoke_select(sys, SYSTEM_BUILTINS + 0u) == 1u);
    assert(g_fs.menu2.slots[1].value == 1u && g_fs.menu2.slots[1].event_count == 1u);

    /* Slider rows must return value=0 so fx_native_text_prepare never overwrites 0x4dc0. */
    int en = 0, rh = 0;
    assert(fx_z63_row_value(&g_port, sys, 0x7ff5u, &en, &rh) == 0u && rh == 1 && en == 1);
    rh = 0; en = 0;
    assert(fx_z63_row_value(&g_port, sys, Z63_ROW_DEV_MODE, &en, &rh) == 0u && rh == 1 && en == 1);
    rh = 0; en = 0;
    assert(fx_z63_row_value(&g_port, sys, 0x7ff7u, &en, &rh) == 0u && rh == 1 && en == 1);
#ifdef FX_CARD_PORT_INPUTS
    rh = 0; en = 0;
    assert(fx_z63_row_value(&g_port, sys, 0x7ff8u, &en, &rh) == 0u && rh == 1 && en == 1);
#endif
    g_ptp_active = 0;
}

static uint32_t find_help_event_cond(const FxNativeEvent *ev, uint32_t term, uintptr_t *cond_out) {
    for (uint32_t i = 0u; i < FX_NATIVE_EVENTS; ++i) {
        uint32_t code = (uint32_t)(ev[i].event & 65535u);
        if (code == term) break;
        if (code == 0x02ddu) {
            assert(ev[i].next == 7u && ev[i].callback == (uintptr_t)fx_port_noop && ev[i].condition != 0u);
            assert(i + 1u < FX_NATIVE_EVENTS && (ev[i + 1u].event & 65535u) == term);
            if (cond_out) *cond_out = ev[i].condition;
            return 1u;
        }
    }
    return 0u;
}

static void assert_row_help_state(FxNativePage *page, uint32_t row_idx, uint32_t expected_help) {
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *row = &((const FxNativeRow *)d->rows)[row_idx];
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[row_idx];
    uintptr_t cond = 0u;
    assert(find_help_event_cond(ev, g_hal.menu.nav_terminal, &cond) == 1u);
    assert(row->word[1] == expected_help);
    if (expected_help == 0xffffu) assert(row->word[2] == 0xffffu);
    else assert(row->word[2] == row->word[0]);
    g_current = page;
    page->selected = (uint16_t)row_idx;
    page->tail = 0u;
    uint32_t ok = ((uint32_t (*)(void))cond)();
    assert(ok == (expected_help != 0xffffu ? 1u : 0u));
}

static void test_menu_help_binding(void) {
    setup_common();
    FxNativeMenu base_core = g_core;
    base_core.descriptor.header = (uintptr_t)base_core.header;
    base_core.descriptor.rows = (uintptr_t)base_core.rows;
    base_core.descriptor.events = (uintptr_t)base_core.events;
    base_core.page.descriptor = (uintptr_t)&base_core.descriptor;
    base_core.page.callbacks = (uintptr_t)base_core.callbacks;
    FxNativeMenuProfile prof = fx_port_make_menu_profile(&g_port, &base_core.page, &g_donor_row, FX_PORT_SETUP_ID);
    FxNativeEntry core_entries[8];
    uint32_t core_count = 0u;
    uintptr_t cbs[5] = {(uintptr_t)fx_port_page_opened, (uintptr_t)fx_native_ui_page_close,
                        (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop, (uintptr_t)fx_port_noop};
    assert(fx_z63_override_core_menu(&g_port, &prof, cbs, core_entries, 8u, &core_count) == 1);
    memset(&g_core, 0, sizeof(g_core));
    assert(fx_native_menu_build(&g_core, &prof, FX_PORT_FENESTRA_ID, FX_PORT_TEXT_BASE,
                                core_entries, core_count, cbs) == FX_OK);
    g_port.setup.count = 1u;
    g_port.setup.rows = (uintptr_t)g_port.rows;
    g_port.setup.events = (uintptr_t)g_port.events;
    g_port.rows[0].word[0] = FX_PORT_TEXT_BASE;
    g_port.rows[0].word[4] = 0x80u;
    g_port.rows[0].word[6] = 0x7ff0u;
    memcpy(g_port.entry_events[0], g_nav, sizeof(g_nav));
    g_port.events[0] = (uintptr_t)g_port.entry_events[0];
    fx_z63_bind_core_menu_help(&g_port);
    /* Verify Setup entry row 0x7ff0u. */
    assert(!(g_port.rows[0].word[4] & 0x80u));
    FxNativePage setup_mock = {.descriptor = (uintptr_t)&g_port.setup};
    assert_row_help_state(&setup_mock, 0u, Z63_TEXT_HELP_BASE + 7u);
    /* Verify core_menu including Z63_ROW_CAT_OTHER. */
    int found_other = 0;
    for (uint32_t i = 0u; i < g_core.descriptor.count; ++i) {
        uint32_t rid = g_core.rows[i].word[6];
        if (rid == Z63_ROW_CAT_OTHER) {
            assert_row_help_state(&g_core.page, i, Z63_TEXT_HELP_BASE + 5u);
            found_other = 1;
        } else {
            assert(g_core.rows[i].word[1] != 0xffffu && g_core.rows[i].word[2] == g_core.rows[i].word[0]);
            uintptr_t cond = 0u;
            assert(find_help_event_cond(g_core.handlers[i], g_hal.menu.nav_terminal, &cond) == 1u);
        }
    }
    assert(found_other == 1);
    /* Verify PHOTO category with 36 slots: slot 0 has help, slot 1 empty, paging rows have 0xffff. */
    for (uint32_t i = 0u; i < 36u; ++i) {
        put_slot(i, FX_Z63_MENU_PLACE_CAT_PHOTO, 1u, FX_Z63_MENU2_CONTROL_TOGGLE, (int32_t)i, 1u);
        if (i == 0u) { g_fs.menu2.slots[i].help[0][0] = u'说'; g_fs.menu2.slots[i].help[0][1] = 0u; }
    }
    int handled = 0;
    FxNativePage *photo = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_PHOTO, &handled);
    assert(handled == 1 && photo);
    g_current = photo;
    assert(fx_z63_prepare_menu_page(&g_port, photo) == 1);
    assert_row_help_state(photo, 0u, Z63_TEXT_M2_BASE + 1u);
    assert_row_help_state(photo, 1u, 0xffffu);
    assert_row_help_state(photo, FX_NATIVE_ROWS - 1u, 0xffffu);
    /* Page 1: row 0 is Prev (0xffff). */
    g_fs.menu_page[0] = 1u;
    assert(fx_z63_prepare_menu_page(&g_port, photo) == 1);
    assert_row_help_state(photo, 0u, 0xffffu);
    /* Verify SYSTEM category rows including RESTORE, 0x7ffau, 0x7ffbu. */
    handled = 0;
    FxNativePage *sys = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_CAT_SYSTEM, &handled);
    assert(handled == 1 && sys);
    const FxNativeDescriptor *sd = (const FxNativeDescriptor *)sys->descriptor;
    const FxNativeRow *srows = (const FxNativeRow *)sd->rows;
    int seen_restore = 0, seen_usb = 0, seen_dev = 0, seen_status = 0;
#ifdef FX_CARD_PORT_INPUTS
    int seen_7ffa = 0, seen_7ffb = 0;
#endif
    for (uint32_t i = 0u; i < SYSTEM_BUILTINS; ++i) {
        uint32_t rid = srows[i].word[6];
        if (rid == Z63_ROW_RESTORE) { assert_row_help_state(sys, i, Z63_TEXT_HELP_BASE + 9u); seen_restore = 1; }
        else if (rid == 0x7ff7u) { assert_row_help_state(sys, i, Z63_TEXT_HELP_BUILTIN_BASE + 4u); seen_usb = 1; }
        else if (rid == Z63_ROW_DEV_MODE) { assert_row_help_state(sys, i, Z63_TEXT_HELP_BUILTIN_BASE + 3u); seen_dev = 1; }
        else if (rid == Z63_ROW_STATUS) { assert_row_help_state(sys, i, Z63_TEXT_HELP_BUILTIN_BASE + 0u); seen_status = 1; }
#ifdef FX_CARD_PORT_INPUTS
        else if (rid == 0x7ffau) { assert_row_help_state(sys, i, Z63_TEXT_HELP_BASE + 8u); seen_7ffa = 1; }
        else if (rid == 0x7ffbu) { assert_row_help_state(sys, i, Z63_TEXT_HELP_BUILTIN_BASE + 6u); seen_7ffb = 1; }
#endif
    }
    assert(seen_restore && seen_usb && seen_dev && seen_status);
#ifdef FX_CARD_PORT_INPUTS
    assert(seen_7ffa && seen_7ffb);
#endif
    /* Verify ABOUT page. */
    handled = 0;
    FxNativePage *about = fx_z63_lookup_page(&g_port, 2u, Z63_PAGE_ABOUT, &handled);
    assert(handled == 1 && about);
    for (uint32_t i = 0u; i < Z63_ABOUT_ROWS; ++i)
        assert_row_help_state(about, i, Z63_TEXT_ABOUT_ROWS + i * 2u + 1u);
}

static unsigned raw_clears;
FxResult fx_z63_raw_pc_clear(void) { ++raw_clears; return FX_OK; }

static void test_raw_switch(void) {
    setup_common();
    const uint64_t mask = UINT64_C(1) << Z63_GATE_RAW_PRECAPTURE_INDEX;
    g_fs.gate.catalog_mask = g_fs.gate.enabled_mask = g_fs.gate.next_mask = mask;
    g_fs.menu2.catalog_count = 1;
    g_fs.menu2.boot_bits[0] = Z63_GATE_RAW_PRECAPTURE_INDEX;
    g_fs.menu2.slots[0].value = 1;
    raw_clears = 0;
    assert(fx_z63_toggle_locked(&g_fs, 0) == 1u);
    assert(!fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_RAW_PRECAPTURE));
    assert(!g_fs.gate.next_mask && raw_clears == 1 && g_fs.switch_pending == 1);
    assert(fx_z63_toggle_locked(&g_fs, 0) == 1u);
    assert(fx_z63_gate_get_feature(&g_fs, Z63_FEATURE_RAW_PRECAPTURE));
    assert(g_fs.gate.next_mask == mask && raw_clears == 1);
}

#include "photo_sdr_menu_fixture.h"

int main(void) {
    test_photo_sdr_menu();
    test_raw_switch();
    test_movie_rate_group();
    test_static_switches();
    test_128_rows_with_builtins();
    test_sliders_and_merged_system_menu();
    test_menu_help_binding();
    test_registry_busy_keeps_page();
    test_dirty_hidden_and_row_values();
    test_rebind_subpage_and_list();
    test_setup_native_projection();
    test_native_back_routes();
    test_lut_native_scroll();
    test_lut_catalog_rebind();
    test_native_busy_owner_switch();
    test_protection_and_dynamic_gates();
    test_nr_native_choice();
    test_only_declared_category_rows();
    test_all_native_pages_projection();
    test_native_override_and_live_page();
    test_native_capacity_and_gates();
    test_native_instance_and_open();
    test_retouch_demand();
    test_pixel_reentry();
    test_h265_quality();
    test_retouch_list_refresh();
    test_dynamic_native_page();
    test_native_replaces_category_slot();
    test_dynamic_limits_and_static_mix();
    test_luotianyi_subpage_registration();
    printf("Z63 MENU PAGING HOST PASS\n");
    return 0;
}
