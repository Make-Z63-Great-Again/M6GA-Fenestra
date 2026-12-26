#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "src/platform/z63_c201/z63_features.h"

#ifdef FX_CARD_PORT_INPUTS
#define SYSTEM_BUILTINS 3u
#else
#define SYSTEM_BUILTINS 2u
#endif

static FxPortState g_port;
static FxZ63FeatureState g_fs;
static FxNativeMenu g_core;
static FxPtp g_ptp;
static FxNativePage *g_current;
static FxNativeVisibilityProfile g_vis;
static FxPortHal g_hal;
static FxPortFeatureHooks g_hooks;
static FxNativeRow g_donor_row;
static FxNativeEvent g_nav[2];
static uint32_t g_refreshed;
static FxNativePage *g_last_refresh_page;
static uint8_t g_vis_called[FX_NATIVE_ROWS];
static uint8_t g_row_visible[FX_NATIVE_ROWS];
static uint8_t g_arrow_visible[FX_NATIVE_ROWS];
static uintptr_t g_expected_content;
static int g_check_content;

static void *test_current_page(void) { return g_current; }

const FxPortHal *fx_port_hal(void) { return &g_hal; }
FxPortState *fx_port_state(void) { return &g_port; }
void *fx_port_allocate(uint32_t n) { return calloc(1u, n); }
void fx_port_release(void *p) { free(p); }
FxNativeMenu *fx_port_core_menu(FxPortState *s) { (void)s; return &g_core; }
FxPtp *fx_port_core_ptp(FxPortState *s) { (void)s; return &g_ptp; }
int fx_port_menu_ptp_active(void) { return 0; }
uint32_t fx_port_noop(void *p) { (void)p; return 1u; }
uint32_t fx_port_page_opened(void *p) { (void)p; return 1u; }
uint32_t fx_native_ui_page_close(void *p) { (void)p; return 1u; }
uint32_t fx_port_manage_modules_from(FxPortState *s, const FxNativePage *parent) {
    (void)s; (void)parent; return 1u;
}
uint32_t fx_port_enable_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_reset_settings(void *p) { (void)p; return 1u; }
uint32_t fx_port_usb_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_safe_format_toggle(void *p) { (void)p; return 1u; }
uint32_t fx_port_clear_nvm_action(void *p) { (void)p; return 1u; }
int fx_z63_gate_set_dev_mode(FxPortState *s, int on) { (void)s; (void)on; return Z63_GATE_OK; }
int fx_z63_gate_restore_factory(FxPortState *s) { (void)s; return Z63_GATE_OK; }
uint32_t fx_z63_gate_lookup_code(FxZ63FeatureState *fs, const char *id) {
    (void)fs;
    (void)id;
    return 0u;
}
static FxNativePage g_stock_setup;

FxNativePage *fx_port_stock_page(uint32_t group, uint32_t id) {
    if (group == 2u && id == FX_PORT_SETUP_ID) return &g_stock_setup;
    return 0;
}

FxNativePage *fx_z63_menu_lookup_page_override(void *owner, uint32_t group, uint32_t id) {
    (void)owner;
    (void)group;
    (void)id;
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
    assert(row >= Z63_ROW_M2_BASE && row < Z63_ROW_M2_BASE + FX_NATIVE_ROWS);
    uint32_t idx = row - Z63_ROW_M2_BASE;
    g_vis_called[idx] = 1u;
    g_row_visible[idx] = visible ? 1u : 0u;
    return FX_OK;
}

FxResult fx_native_row_arrow(const FxNativeVisibilityProfile *profile,
                             FxNativePage *page, uint32_t row, int submenu) {
    assert(profile == &g_vis);
    assert(page == g_current);
    check_page_content(page);
    assert(row >= Z63_ROW_M2_BASE && row < Z63_ROW_M2_BASE + FX_NATIVE_ROWS);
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
    profile.back_event = 0xffffu;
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
        assert(fx_z63_prepare_menu_page(s, page) == 1);
        check_page_content(page);
    }
}

static void setup_common(void) {
    memset(&g_port, 0, sizeof(g_port));
    memset(&g_fs, 0, sizeof(g_fs));
    memset(&g_core, 0, sizeof(g_core));
    memset(&g_ptp, 0, sizeof(g_ptp));
    g_port.feature_state = &g_fs;
    fx_z63_menu_svc_init(&g_fs);
    atomic_store(&g_fs.gate.master_on, 1u);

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
    g_nav[1].event = 2u;

    memset(&g_vis, 0, sizeof(g_vis));
    g_vis.row_bytes = 0x70u;

    memset(&g_hooks, 0, sizeof(g_hooks));
    g_hooks.lookup_page = fx_z63_lookup_page;
    g_hooks.prepare_menu_page = fx_z63_prepare_menu_page;
    g_hooks.row_value = fx_z63_row_value;
    g_hooks.override_core_menu = fx_z63_override_core_menu;

    memset(&g_hal, 0, sizeof(g_hal));
    g_hal.menu.page_close_cb = (uintptr_t)fx_port_noop;
    g_hal.ui.current_page = test_current_page;
    g_hal.ui.visibility = &g_vis;
    g_hal.features = &g_hooks;

    g_current = 0;
    g_refreshed = 0u;
    g_last_refresh_page = 0;
    g_expected_content = 0u;
    g_check_content = 0;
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
    FxNativeMenu *menu = (FxNativeMenu *)page;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    assert(row < d->count);
    assert(page->identity);
    page->selected = (uint16_t)row;
    page->tail = 0u;
    g_current = page;
    const FxNativeEvent *handler = &menu->handlers[row][0];
    assert((handler->event & 65535u) == 1u);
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
    assert(saved[0].word[6] == 0x7ff8u);
    assert(saved[1].word[6] == Z63_ROW_CAT_DEBUG);
    assert(saved[2].word[6] == Z63_ROW_ABOUT);
#else
    assert(saved[0].word[6] == Z63_ROW_CAT_DEBUG);
    assert(saved[1].word[6] == Z63_ROW_ABOUT);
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
    const FxNativeDescriptor *ld = (const FxNativeDescriptor *)list->descriptor;
    const FxNativeRow *lrows = (const FxNativeRow *)ld->rows;
    assert(ld->count == 11u);
    assert(lrows[0].word[0] == Z63_TEXT_LIST_BASE);
    assert(lrows[9].word[0] == Z63_TEXT_LIST_BASE + 9u);
    assert(lrows[10].word[0] == Z63_TEXT_LIST_NEXT);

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

    /* Register one NATIVE_SETUP toggle with help text. */
    FxZ63Menu2Slot *sl = &g_fs.menu2.slots[0];
    memset(sl, 0, sizeof(*sl));
    sl->in_use = 1u;
    sl->visible = 1u;
    sl->enabled = 1u;
    sl->place = FX_Z63_MENU_PLACE_NATIVE_SETUP;
    sl->control = FX_Z63_MENU2_CONTROL_TOGGLE;
    sl->order = 120;
    sl->help[0][0] = 'H';
    strcpy(sl->id, "cfgmenu.gate");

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
    assert(srows[0].word[0] == 100u && srows[2].word[0] == 102u);
    assert(srows[3].word[0] == Z63_TEXT_M2_BASE);
    assert(srows[3].word[1] == Z63_TEXT_M2_BASE + 1u);
    assert(srows[3].word[6] == Z63_ROW_M2_BASE);

    /* Enabled state matches master_on && slot enabled. */
    int en = 0, rv_handled = 0;
    (void)fx_z63_row_value(&g_port, sp, Z63_ROW_M2_BASE, &en, &rv_handled);
    assert(rv_handled == 1 && en == 1);

    /* Clicking toggles value and pushes one menu2 event. */
    g_current = sp;
    sp->selected = 3u;
    sp->tail = 0u;
    const FxNativeEvent *ev3 = (const FxNativeEvent *)((const uintptr_t *)sd->events)[3u];
    assert(ev3 && (ev3[0].event & 65535u) == 1u && ev3[0].callback != 0u);
    ((uint32_t (*)(void *))ev3[0].callback)(0);
    assert(sl->value == 1u);
    assert(sl->event_count == 1u);
    assert(sl->events[0].event == 1u && sl->events[0].value == 1u);
}

int main(void) {
    test_128_rows_with_builtins();
    test_dirty_hidden_and_row_values();
    test_rebind_subpage_and_list();
    test_setup_native_projection();
    printf("Z63 MENU PAGING HOST PASS\n");
    return 0;
}
