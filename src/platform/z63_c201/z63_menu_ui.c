/* Z6III C2.01 menu tree and retained native page projections. */
#include "z63_features.h"
#include "native_menus/menu2_projection.h"
#include "native_menus/menu3_projection.h"
#include "native_menus/menu_slider.h"
#include "native_menus/photo_native_pages_addrs.h"
#include "fenestra_memory.h"
#include "fenestra_native_ui_callbacks.h"

#pragma weak fx_z63_m3_proj_collect
#pragma weak fx_z63_m3_proj_fill_own_row
#pragma weak fx_z63_m3_proj_enabled
#pragma weak fx_z63_m3_proj_action
#pragma weak fx_z63_m3_proj_take_dirty
#pragma weak fx_z63_m3_proj_list_meta
#pragma weak fx_z63_m3_proj_list_pick
#pragma weak fx_z63_m3_proj_bind_slot

#define OWN_INDEX 7u

static const struct { uint32_t page_id, title_id, place; } k_cats[] = {
        {Z63_PAGE_CAT_PHOTO,  Z63_TEXT_CAT_PHOTO,  FX_Z63_MENU_PLACE_CAT_PHOTO},
        {Z63_PAGE_CAT_VIDEO,  Z63_TEXT_CAT_VIDEO,  FX_Z63_MENU_PLACE_CAT_VIDEO},
        {Z63_PAGE_CAT_FOCUS,  Z63_TEXT_CAT_FOCUS,  FX_Z63_MENU_PLACE_CAT_FOCUS},
        {Z63_PAGE_CAT_SYSTEM, Z63_TEXT_CAT_SYSTEM, FX_Z63_MENU_PLACE_CAT_SYSTEM},
        {Z63_PAGE_CAT_ASSIST, Z63_TEXT_CAT_ASSIST, FX_Z63_MENU_PLACE_CAT_ASSIST},
        {Z63_PAGE_CAT_DEBUG,  Z63_TEXT_CAT_DEBUG,  FX_Z63_MENU_PLACE_CAT_DEBUG},
        {Z63_PAGE_CAT_OTHER,  Z63_TEXT_CAT_OTHER,  FX_Z63_MENU_PLACE_CAT_OTHER},
        {Z63_PAGE_OWN, Z63_TEXT_EMPTY, FX_Z63_MENU_PLACE_OWN_PAGE},
};

static int menu_index(FxZ63FeatureState *fs, const FxNativePage *page) {
    for (int i = 0; i < 7; ++i)
        if (page == &fs->cat_menus[i].page) return i;
    return page == &fs->own_menu.page ? (int)OWN_INDEX : -1;
}

static uint32_t slot_index(uint32_t text) {
    return (text - Z63_TEXT_M2_BASE) / Z63_TEXT_M2_STRIDE;
}

static uint32_t dev_mode_toggle_action(void *p) {
    (void)p; FxPortState *s = fx_port_state(); FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    (void)fx_z63_gate_set_dev_mode(s, !atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire));
    if (fs->cat_built[3]) fx_port_refresh_page(s, &fs->cat_menus[3].page);
    return 1u;
}
static uint32_t restore_factory_action(void *p) {
    (void)p; FxPortState *s = fx_port_state(); FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    (void)fx_z63_gate_restore_factory(s);
    if (fs->cat_built[3]) fx_port_refresh_page(s, &fs->cat_menus[3].page);
    return 1u;
}
static uint32_t usb_toggle_action(void *p) {
    FxPortState *s = fx_port_state(); FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire)) return 1u;
    uint32_t r = fx_port_usb_toggle(p);
    if (fs->cat_built[3]) fx_port_refresh_page(s, &fs->cat_menus[3].page);
    return r;
}
static uint32_t cat_manage_action(void *p) {
    (void)p; FxPortState *s = fx_port_state(); FxZ63FeatureState *fs = fx_z63_fs(s);
    return (fs && fs->cat_built[3]) ? fx_port_manage_modules_from(s, &fs->cat_menus[3].page) : 0u;
}

static uint32_t cat_system_refresh(uint32_t (*fn)(void *), void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    uint32_t r = fn(p);
    if (fs && fs->cat_built[3]) fx_port_refresh_page(s, &fs->cat_menus[3].page);
    return r;
}

static uint32_t cat_enable_action(void *p) { return cat_system_refresh(fx_port_enable_toggle, p); }
static uint32_t cat_reset_action(void *p) { return cat_system_refresh(fx_port_reset_settings, p); }
#ifdef FX_CARD_PORT_INPUTS
static uint32_t cat_safe_fmt_action(void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    (void)p;
    if (fx_z63_gate_toggle_safe_format(s) != Z63_GATE_OK) return 0u;
    if (fs->cat_built[3]) fx_port_refresh_page(s, &fs->cat_menus[3].page);
    return 1u;
}
static uint32_t cat_clear_nvm_action(void *p) { return cat_system_refresh(fx_port_clear_nvm_action, p); }
#endif

uint32_t fx_z63_dispatch_m2_locked(FxZ63FeatureState *fs, const FxNativePage *cur, uint32_t slot) {
    if (slot >= Z63_MENU2_SLOTS) return 0u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
    if (!atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) ||
        !sl->in_use || !sl->visible || !sl->enabled || sl->control == FX_Z63_MENU2_CONTROL_STATUS)
        return 0u;
    if (sl->control == FX_Z63_MENU2_CONTROL_TOGGLE) {
        return fx_z63_toggle_locked(fs, slot);
    } else if (sl->control == FX_Z63_MENU2_CONTROL_CHOICE && sl->option_count > 1u) {
        sl->value = (sl->value + 1u) % sl->option_count;
        fx_z63_menu2_push_event_locked(sl, 1u, sl->value);
    } else if (sl->control == FX_Z63_MENU2_CONTROL_ACTION || sl->control == FX_Z63_MENU2_CONTROL_RADIO) {
        fx_z63_menu2_push_event_locked(sl, 1u, sl->value);
    } else if (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) {
        if (cur != &fs->own_menu.page) fs->menu2.own_origin = cur->identity;
        fs->menu2.own_page_owner = sl->owner;
        fs->menu2.own_title_id = Z63_TEXT_M2_BASE + slot * Z63_TEXT_M2_STRIDE;
        fs->menu_page[OWN_INDEX] = 0u;
    } else if (sl->control == FX_Z63_MENU2_CONTROL_LIST) {
        fs->menu2.list_m3_handle = 0u;
        fs->menu2.list_slot_idx = slot;
        fs->menu2.list_page = sl->list_selected < sl->list_total
                                  ? (uint8_t)(sl->list_selected / Z63_LIST_PAGE_ITEMS) : 0u;
        fs->menu2.list_parent = cur->identity >> 16;
        fs->menu2.list_origin = cur->identity;
        fs->list_built = 0u;
    }
    return 1u;
}

static uint32_t m2_row_action(void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur) return 0u;
    uint32_t idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || !d->rows || idx >= d->count) return 0u;
    uint32_t text = ((const FxNativeRow *)d->rows)[idx].word[0];
    (void)p;
    int c = menu_index(fs, cur);
    if (c < 0) return 0u;
    if (text == Z63_TEXT_LIST_PREV || text == Z63_TEXT_LIST_NEXT) {
        if (text == Z63_TEXT_LIST_NEXT) ++fs->menu_page[c];
        else if (fs->menu_page[c]) --fs->menu_page[c];
        fx_port_refresh_page(s, (FxNativePage *)cur);
        return 1u;
    }
    if (text >= Z63_TEXT_M3_BASE && text < Z63_TEXT_M3_BASE + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE) {
        uint32_t ok = fx_z63_m3_proj_action ? (uint32_t)fx_z63_m3_proj_action(Z63_ROW_M3_BASE + (text - Z63_TEXT_M3_BASE) / Z63_TEXT_M3_STRIDE) : 0u;
        if (ok) fx_port_refresh_page(s, (FxNativePage *)cur); return ok;
    }
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return 0u;
    uint32_t slot = slot_index(text);
    int place_match = slot < Z63_MENU2_SLOTS &&
                      (fs->menu2.slots[slot].place == k_cats[c].place ||
                       (c == 3 && fs->menu2.slots[slot].place == FX_Z63_MENU_PLACE_CAT_DEBUG));
    uint32_t result = place_match &&
                      (c != OWN_INDEX || fs->menu2.slots[slot].owner == fs->menu2.own_page_owner) &&
                      fx_z63_dispatch_m2_locked(fs, cur, slot);
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    if (result && atomic_load(&fs->gate.dirty)) fx_z63_wake_gate_writer(s);
    if (result) fx_port_refresh_page(s, (FxNativePage *)cur);
    return result;
}

static uint32_t list_total_cur(FxZ63FeatureState *fs) {
    uint32_t total = 0u, sel = 0u;
    if (fs->menu2.list_m3_handle && fx_z63_m3_proj_list_meta)
        return fx_z63_m3_proj_list_meta(fs->menu2.list_m3_handle, &total, &sel) ? total : 0u;
    return fs->menu2.slots[fs->menu2.list_slot_idx].list_total;
}

static uint32_t list_step(int delta) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs) return 1u;
    uint32_t pages = (list_total_cur(fs) + Z63_LIST_PAGE_ITEMS - 1u) / Z63_LIST_PAGE_ITEMS;
    if (!pages) return 1u;
    if (delta < 0 && fs->menu2.list_page > 0u) --fs->menu2.list_page;
    else if (delta > 0 && fs->menu2.list_page + 1u < pages) ++fs->menu2.list_page;
    fs->list_built = 0u;
    return 1u;
}

static uint32_t list_prev_action(void *p) { (void)p; return list_step(-1); }
static uint32_t list_next_action(void *p) { (void)p; return list_step(1); }

static uint32_t list_item_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur) return 1u;
    uint32_t row_idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || row_idx >= d->count) return 1u;
    uint32_t row_id = ((const FxNativeRow *)d->rows)[row_idx].word[6];
    if (row_id < Z63_ROW_LIST_BASE || row_id >= Z63_ROW_LIST_BASE + FX_Z63_MENU2_LIST_MAX)
        return 1u;
    uint32_t item = row_id - Z63_ROW_LIST_BASE;
    if (fs->menu2.list_m3_handle) {
        if (fs->menu2.list_parent && atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
            fx_z63_m3_proj_list_pick && fx_z63_m3_proj_list_pick(fs->menu2.list_m3_handle, item))
            fx_port_refresh_page(s, (FxNativePage *)cur);
        return 1u;
    }
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return 0u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    int active = fs->menu2.list_parent && atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
                 sl->in_use && sl->visible && sl->enabled && item < sl->list_total;
    if (active) {
        sl->list_selected = item;
        sl->value = item;
        fx_z63_menu2_push_event_locked(sl, 1u, item);
    }
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    if (active) fx_port_refresh_page(s, (FxNativePage *)cur);
    return 1u;
}

static FxNativeMenuProfile z63_profile(FxPortState *s, const FxNativePage *parent, uint64_t back) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fx_port_make_menu_profile(s, parent, &fs->donor_row, back);
}

/* Paint the native check/selection mark on the active LIST row. Without this the list page
 * built from a submenu donor never marks chunk.selected, so picks show no selection frame. */
static void list_sync_checks(FxPortState *s, FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    const FxNativeLayoutProfile *lp = fx_port_hal()->ui.layout;
    if (!fs || !page || !page->descriptor || !lp || !lp->reset_check) return;
    uint32_t sel = fs->menu2.slots[fs->menu2.list_slot_idx].list_selected;
    if (fs->menu2.list_m3_handle && fx_z63_m3_proj_list_meta) {
        uint32_t total = 0u;
        if (!fx_z63_m3_proj_list_meta(fs->menu2.list_m3_handle, &total, &sel)) return;
    }
    const FxNativeRow *r = (const FxNativeRow *)((const FxNativeDescriptor *)page->descriptor)->rows;
    uint32_t count = ((const FxNativeDescriptor *)page->descriptor)->count;
    void (*set_check)(FxNativePage *, uint32_t, uint32_t) =
        (void (*)(FxNativePage *, uint32_t, uint32_t))lp->reset_check;
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t rid = r[i].word[6];
        if (rid < Z63_ROW_LIST_BASE || rid >= Z63_ROW_LIST_BASE + FX_Z63_MENU2_LIST_MAX) continue;
        set_check(page, rid, (rid - Z63_ROW_LIST_BASE) == sel ? 1u : 0u);
    }
}

static void fill_callbacks(uintptr_t cb[5]) {
    const FxPortHal *hal = fx_port_hal();
    uintptr_t close_cb = hal->menu.page_close_cb ? hal->menu.page_close_cb : (uintptr_t)fx_port_noop;
    cb[0] = (uintptr_t)fx_port_page_opened;
    cb[1] = (uintptr_t)fx_native_ui_page_close;
    cb[2] = close_cb;
    cb[3] = (uintptr_t)fx_port_noop;
    cb[4] = (uintptr_t)fx_port_noop;
}

int fx_z63_override_core_menu(FxPortState *s, const FxNativeMenuProfile *profile,
                              const uintptr_t callbacks[5], FxNativeEntry *out,
                              uint32_t capacity, uint32_t *count_out) {
    (void)callbacks;
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || capacity < 7u) return 0;
    fs->donor_row = *profile->row;
    /* Stock Setup row[47] is the only row with bit 0x80 set, which shifts text upward. */
    fs->donor_row.word[4] &= ~UINT32_C(0x80);
    uint32_t n = 0u;
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_PHOTO, Z63_ROW_CAT_PHOTO, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_PHOTO};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_VIDEO, Z63_ROW_CAT_VIDEO, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_VIDEO};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_ASSIST, Z63_ROW_CAT_ASSIST, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_ASSIST};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_FOCUS, Z63_ROW_CAT_FOCUS, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_FOCUS};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_OTHER, Z63_ROW_CAT_OTHER, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_OTHER};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_SYSTEM, Z63_ROW_CAT_SYSTEM, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_SYSTEM};
    out[n++] = (FxNativeEntry){Z63_TEXT_PLUGIN_COUNT, Z63_ROW_STATUS, 0u, 0u, (uintptr_t)plugin_update_action, profile->stay};
    *count_out = n;
    return 1;
}

static uint32_t z63_help_event_cond(void) {
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    const FxNativeDescriptor *d = cur ? (const FxNativeDescriptor *)cur->descriptor : 0;
    uint32_t idx = cur ? fx_native_page_row_index(cur) : 0u;
    if (!d || !d->rows || idx >= d->count) return 0u;
    uint32_t help = ((const FxNativeRow *)d->rows)[idx].word[1];
    if (!help || help == Z63_HELP_NONE) return 0u;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(void))(uintptr_t)Z63_C201_HELP_COND_FN)();
#else
    return 1u;
#endif
}

static uint32_t row_help_text_id(FxZ63FeatureState *fs, uint32_t row_id) {
    return fx_z63_row_help_text_id(fs, row_id);
}

static void bind_menu_help(FxZ63FeatureState *fs, FxNativeMenu *menu) {
    fx_z63_bind_menu_help(fs, menu, (uintptr_t)z63_help_event_cond);
}

void fx_z63_bind_core_menu_help(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    FxNativeMenu *core = fx_port_core_menu(s);
    if (core && core->descriptor.count) {
        bind_menu_help(fs, core);
        for (uint32_t i = 0u; i < core->descriptor.count && i < FX_NATIVE_ROWS; ++i)
            core->rows[i].word[4] &= ~UINT32_C(0x80);
    }
    if (s->setup.count && s->rows[0].word[0] == FX_PORT_TEXT_BASE) {
        s->rows[0].word[4] &= ~UINT32_C(0x80);
        fx_z63_set_row_help(&s->rows[0], Z63_TEXT_HELP_BASE + 7u);
        if (s->events[0] == (uintptr_t)s->entry_events[0])
            fx_z63_append_help_event(s->entry_events[0], fx_port_hal()->menu.nav_terminal, (uintptr_t)z63_help_event_cond);
    }
}

static FxNativePage *build_category_page(FxPortState *s, FxZ63FeatureState *fs, uint32_t cat_idx) {
    if (cat_idx > OWN_INDEX) return 0;
    FxNativeMenu *menu = cat_idx == OWN_INDEX ? &fs->own_menu : &fs->cat_menus[cat_idx];
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, FX_PORT_FENESTRA_ID);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t n = 0u;
    if (cat_idx == 3u)
        n = fx_z63_fill_system_entries(entries, profile.stay, usb_toggle_action,
            dev_mode_toggle_action, cat_enable_action, cat_manage_action,
            restore_factory_action, cat_reset_action,
#ifdef FX_CARD_PORT_INPUTS
            cat_safe_fmt_action, cat_clear_nvm_action
#else
            0, 0
#endif
        );
    uint32_t fixed = n;
    /* Stock creates row widgets only once. Keep physical IDs and the page address stable. */
    for (; n < FX_NATIVE_ROWS; ++n)
        entries[n] = (FxNativeEntry){Z63_TEXT_EMPTY, Z63_ROW_M2_BASE + n, 1u, 0u, (uintptr_t)m2_row_action, profile.stay};
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(menu, 0, sizeof(*menu));
    if (fx_native_menu_build(menu, &profile, k_cats[cat_idx].page_id, k_cats[cat_idx].title_id,
                             entries, n, cb) != FX_OK) return 0;
    fx_z63_apply_cat_sliders(menu, cat_idx, fixed);
    bind_menu_help(fs, menu);
    if (cat_idx == OWN_INDEX) fs->own_built = 1u; else fs->cat_built[cat_idx] = 1u;
    return &menu->page;
}

void fx_z63_refresh_pending_menu(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    fx_z63_flush_pending_open(s);
    uint32_t m3_dirty = fx_z63_m3_proj_take_dirty ? fx_z63_m3_proj_take_dirty() : 0u;
    if (!atomic_exchange_explicit(&fs->menu2.dirty, 0u, memory_order_acq_rel) && !m3_dirty) return;
    FxNativePage *page = fx_port_hal()->ui.current_page();
    if (page == &fs->list_menu.page || menu_index(fs, page) >= 0) fx_port_refresh_page(s, page);
    else fx_z63_refresh_projection(s, page);
}

/* Nikon retains this page across plugins. SUBPAGE labels have no value suffix. */
static void bind_own_title(FxZ63FeatureState *fs) {
    uint32_t title = fs->menu2.own_title_id;
    if (!title) title = Z63_TEXT_EMPTY;
    memcpy(fs->own_menu.header + 68u, &title, sizeof(title));
}

int fx_z63_prepare_menu_page(FxPortState *s, FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (fs && page == &fs->list_menu.page) {
        list_sync_checks(s, page);
        return 0;
    }
    int c = fs ? menu_index(fs, page) : -1;
    if (c < 0) return 0;
    if (c == OWN_INDEX) bind_own_title(fs);
    if (c == 3) fx_z63_prepare_sys_sliders(s, fs, page);
    FxNativeMenu *menu = c == OWN_INDEX ? &fs->own_menu : &fs->cat_menus[c];
    uint32_t first = 0u;
    while (first < FX_NATIVE_ROWS && menu->rows[first].word[6] != Z63_ROW_M2_BASE + first) ++first;
    uint32_t cap = FX_NATIVE_ROWS - first;
    if (cap < 3u) return 0;
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t count = fx_z63_collect_cat_slots(fs, c, k_cats[c].place, slots, Z63_MENU2_SLOTS);
    FxZ63Menu3RenderRow m3_own[8];
    uint32_t m3_count = (c == OWN_INDEX && fs->menu2.own_parent_row && fx_z63_m3_proj_collect)
        ? fx_z63_m3_proj_collect(fs->menu2.own_origin & 0xffffu, fs->menu2.own_origin >> 16, fs->menu2.own_parent_row, m3_own, 8u) : 0u;
    uint32_t total = count + m3_count, step = total > cap ? cap - 2u : cap, last = total ? (total - 1u) / step : 0u;
    if (fs->menu_page[c] > last) fs->menu_page[c] = (uint8_t)last;
    uint32_t start = fs->menu_page[c] * step, end = start + step;
    if (end > total) end = total;
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    const FxNativeVisibilityProfile *vis = fx_port_hal()->ui.visibility;
    for (uint32_t i = first; i < FX_NATIVE_ROWS; ++i) {
        uint32_t pos = i - first, text = Z63_TEXT_EMPTY, help = Z63_HELP_NONE;
        uint64_t next = FX_PORT_MENU_STAY_SELECTOR;
        uint32_t j = start + pos - (start != 0u);
        int visible = 1;
        FxZ63Menu2Slot *cur_sl = 0;
        if (start && !pos) text = Z63_TEXT_LIST_PREV;
        else if (j < end && j < count) {
            cur_sl = slots[j];
            uint32_t idx = (uint32_t)(cur_sl - fs->menu2.slots);
            text = Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE;
            help = row_help_text_id(fs, Z63_ROW_M2_BASE + idx);
            if (cur_sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) next = Z63_PAGE_OWN;
            if (cur_sl->control == FX_Z63_MENU2_CONTROL_LIST) next = Z63_PAGE_LIST;
        } else if (j < end && j - count < m3_count && fx_z63_m3_proj_fill_own_row) text = fx_z63_m3_proj_fill_own_row(m3_own, j - count, m3_count, &help, &visible);
        else if (j == end && end < total) text = Z63_TEXT_LIST_NEXT;
        else visible = !i && !total;
        menu->rows[i].word[0] = text;
        fx_z63_set_row_help(&menu->rows[i], help);
        for (uint32_t k = 0u; k < FX_NATIVE_EVENTS; ++k) {
            FxNativeEvent *ev = &menu->handlers[i][k];
            if (ev->callback != (uintptr_t)m2_row_action && ev->condition != (uintptr_t)m2_row_action) continue;
            int child = next != FX_PORT_MENU_STAY_SELECTOR;
            ev->condition = child ? (uintptr_t)m2_row_action : 0u;
            ev->callback = child ? (uintptr_t)fx_port_noop : (uintptr_t)m2_row_action;
            ev->next = next;
        }
        (void)fx_native_row_visibility(vis, page, Z63_ROW_M2_BASE + i, visible);
        (void)fx_native_row_arrow(vis, page, Z63_ROW_M2_BASE + i, next != FX_PORT_MENU_STAY_SELECTOR);
        fx_z63_prepare_m2_slider(fx_port_hal(), page, Z63_ROW_M2_BASE + i, cur_sl, visible, master_on);
    }
    fx_z63_refresh_help_icon(fx_port_hal(), page);
    return 1;
}

/* Ordinary selectors navigate within the current group. Both children live in group 2. */
static uint32_t back_to_group(void *p) {
    (void)p;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs) return 0u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    uint32_t origin = cur == &fs->own_menu.page ? fs->menu2.own_origin :
                      cur == &fs->list_menu.page ? fs->menu2.list_origin : 0u;
    if (!origin) return 0u;
    return (uint32_t)FX_PORT_FN(FX_PORT_MENU_NAVIGATE_GROUP, uint64_t (*)(uint32_t, uint32_t))(
        origin & 65535u, origin >> 16);
}

static FxNativePage *bind_child_back(FxPortState *s, FxNativeMenu *menu, uint32_t origin) {
    if (!origin) return &menu->page;
    const FxNativeEvent *nav = fx_port_nav_table(s);
    const FxPortMenuBundle *m = &fx_port_hal()->menu;
    int same_group = (origin & 65535u) == (menu->page.identity & 65535u);
    /* Rebind the retained handlers in place, including conditional Back variants. */
    for (uint32_t k = 0; k < FX_NATIVE_EVENTS; ++k) {
        uint32_t event = nav[k].event & 65535u;
        if (event == m->nav_terminal) break;
        if (event != m->nav_back_event && nav[k].next != FX_PORT_MENU_BACK_SELECTOR) continue;
        for (uint32_t i = 0; i < menu->descriptor.count; ++i) {
            FxNativeEvent *ev = &menu->handlers[i][k];
            ev->callback = same_group ? nav[k].callback : (uintptr_t)back_to_group;
            ev->next = same_group ? origin >> 16 : FX_PORT_MENU_STAY_SELECTOR;
        }
    }
    return &menu->page;
}

static FxNativePage *build_list_page(FxPortState *s, FxZ63FeatureState *fs) {
    uint32_t total = list_total_cur(fs);
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, FX_PORT_FENESTRA_ID);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t n = 0u, start = fs->menu2.list_page * Z63_LIST_PAGE_ITEMS;
    if (start > 0u)
        entries[n++] = (FxNativeEntry){Z63_TEXT_LIST_PREV, Z63_ROW_LIST_PREV, 0u, 0u, (uintptr_t)list_prev_action, Z63_PAGE_LIST};
    for (uint32_t i = start; i < total && i < start + Z63_LIST_PAGE_ITEMS && n < FX_NATIVE_ROWS - 1u; ++i)
        entries[n++] = (FxNativeEntry){Z63_TEXT_LIST_BASE + i, Z63_ROW_LIST_BASE + i, 0u, 0u, (uintptr_t)list_item_action, profile.stay};
    if (start + Z63_LIST_PAGE_ITEMS < total)
        entries[n++] = (FxNativeEntry){Z63_TEXT_LIST_NEXT, Z63_ROW_LIST_NEXT, 0u, 0u, (uintptr_t)list_next_action, Z63_PAGE_LIST};
    if (!n)
        entries[n++] = (FxNativeEntry){Z63_TEXT_EMPTY, Z63_ROW_LIST_BACK, 0u, 0u, (uintptr_t)fx_port_noop, profile.stay};
    uint32_t title_id = Z63_TEXT_M2_BASE + fs->menu2.list_slot_idx * Z63_TEXT_M2_STRIDE;
    if (fs->menu2.list_m3_handle && fx_z63_m3_proj_bind_slot) {
        uint32_t rs = fx_z63_m3_proj_bind_slot(fs->menu2.list_m3_handle, fs->menu2.list_origin & 0xffffu, fs->menu2.list_origin >> 16);
        title_id = rs < Z63_M3_RENDER_SLOTS ? (Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE) : Z63_TEXT_EMPTY;
    }
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(&fs->list_menu, 0, sizeof(fs->list_menu));
    if (fx_native_menu_build(&fs->list_menu, &profile, Z63_PAGE_LIST, title_id, entries, n, cb) != FX_OK)
        return 0;
    fs->list_built = 1u;
    uint32_t sel = 0u;
    if (fs->menu2.list_m3_handle) {
        uint32_t m3_total = 0u;
        if (!fx_z63_m3_proj_list_meta ||
            !fx_z63_m3_proj_list_meta(fs->menu2.list_m3_handle, &m3_total, &sel)) sel = FX_Z63_MENU2_LIST_NO_SELECTION;
    } else {
        sel = fs->menu2.slots[fs->menu2.list_slot_idx].list_selected;
    }
    for (uint32_t i = 0u; i < n; ++i) {
        uint32_t rid = ((const FxNativeRow *)fs->list_menu.descriptor.rows)[i].word[6];
        if (rid >= Z63_ROW_LIST_BASE && rid - Z63_ROW_LIST_BASE == sel) {
            fs->list_menu.page.selected = (uint16_t)i;
            break;
        }
    }
    return bind_child_back(s, &fs->list_menu, fs->menu2.list_origin);
}

static FxNativePage *build_about_page(FxPortState *s, FxZ63FeatureState *fs) {
    if (fs->about_built) return &fs->about_menu.page;
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, Z63_PAGE_CAT_SYSTEM);
    FxNativeEntry entries[Z63_ABOUT_ROWS];
    for (uint32_t i = 0u; i < Z63_ABOUT_ROWS; ++i)
        entries[i] = (FxNativeEntry){Z63_TEXT_ABOUT_ROWS + i * 2u, Z63_ROW_ABOUT_BASE + i,
                                     0u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_ABOUT};
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(&fs->about_menu, 0, sizeof(fs->about_menu));
    /* Intentionally NOT registered in FxTextRegions so Chinese renders in ZH_CN font. */
    if (fx_native_menu_build(&fs->about_menu, &profile, Z63_PAGE_ABOUT, Z63_TEXT_ABOUT_ENTRY,
                             entries, Z63_ABOUT_ROWS, cb) != FX_OK)
        return 0;
    for (uint32_t i = 0u; i < Z63_ABOUT_ROWS; ++i) {
        fx_z63_set_row_help(&fs->about_menu.rows[i], Z63_TEXT_ABOUT_ROWS + i * 2u + 1u);
        fx_z63_append_help_event(fs->about_menu.handlers[i], fx_port_hal()->menu.nav_terminal, (uintptr_t)z63_help_event_cond);
    }
    fs->about_built = 1u;
    return &fs->about_menu.page;
}

/* The old Tone right-arrow bypasses menu2. A page lookup alone is not a click. */
FxNativePage *fx_z63_lookup_page(FxPortState *s, uint32_t group, uint32_t id, int *handled) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0;
    id &= 65535u;
    if (group != 2u || id < FX_PORT_FENESTRA_ID || id >= FX_NATIVE_EXTENSION_PAGE_LIMIT || id == Z63_PNP_PAGE_SDR_ID) {
        FxNativePage *page = fx_z63_project_menu_page(s, group, id);
        if (page || (group == 2u && id == Z63_PNP_PAGE_SDR_ID)) *handled = 1;
        return page;
    }
    if (id == Z63_PAGE_CAT_DEBUG) id = Z63_PAGE_CAT_SYSTEM;
    for (uint32_t c = 0u; c < OWN_INDEX; ++c) {
        if (id != k_cats[c].page_id) continue;
        *handled = 1;
        return fs->cat_built[c] ? &fs->cat_menus[c].page : build_category_page(s, fs, c);
    }
    if (id == Z63_PAGE_OWN) {
        *handled = 1;
        if (fx_z63_bind_tone_lut_own_page(fs, fx_port_hal()->ui.current_page())) fs->menu_page[OWN_INDEX] = 0u;
        if (!fs->own_built && !build_category_page(s, fs, OWN_INDEX)) return 0;
        bind_own_title(fs);
        return bind_child_back(s, &fs->own_menu, fs->menu2.own_origin);
    }
    if (id == Z63_PAGE_LIST) {
        *handled = 1;
        return fs->list_built ? &fs->list_menu.page : build_list_page(s, fs);
    }
    if (id == Z63_PAGE_ABOUT) {
        *handled = 1;
        return build_about_page(s, fs);
    }
    return 0;
}

uint32_t fx_z63_row_value(FxPortState *s, const FxNativePage *page, uint32_t row_id,
                          int *enabled, int *handled) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0u;
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    if (fx_z63_sys_row_value(s, fs, page, row_id, enabled)) { *handled = 1; return 0u; }
    if (fx_z63_projection_enabled(fs, page, row_id, enabled)) {
        *handled = 1;
        return 0u;
    }
    if (row_id >= Z63_ROW_M2_BASE && row_id < Z63_ROW_M2_BASE + FX_NATIVE_ROWS && menu_index(fs, page) >= 0) {
        uint32_t text = ((const FxNativeRow *)((const FxNativeDescriptor *)page->descriptor)->rows)[row_id - Z63_ROW_M2_BASE].word[0];
        if (text >= Z63_TEXT_M3_BASE && text < Z63_TEXT_M3_BASE + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE) {
            *enabled = 0; *handled = 1;
            if (fx_z63_m3_proj_enabled) (void)fx_z63_m3_proj_enabled(Z63_ROW_M3_BASE + (text - Z63_TEXT_M3_BASE) / Z63_TEXT_M3_STRIDE, enabled);
            return 0u;
        }
        uint32_t idx = slot_index(text);
        *enabled = text == Z63_TEXT_LIST_PREV || text == Z63_TEXT_LIST_NEXT;
        if (idx < Z63_MENU2_SLOTS) {
            const FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
            *enabled = master_on && sl->in_use && sl->visible && sl->enabled && sl->control != FX_Z63_MENU2_CONTROL_STATUS;
        }
        *handled = 1; return 0u;
    }
    return 0u;
}
