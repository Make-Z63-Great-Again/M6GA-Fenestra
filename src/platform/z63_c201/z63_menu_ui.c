/* Z6III C2.01 Chinese menu tree, category/own/list/about pages, and gating.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "native_menus/native_page_override.h"
#include "fenestra_memory.h"
#include "fenestra_native_ui_callbacks.h"

static uint32_t m2_slot_index(FxZ63FeatureState *fs, const FxZ63Menu2Slot *sl) {
    return (uint32_t)(sl - fs->menu2.slots);
}

static uint32_t dev_mode_toggle_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    int next = !atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire);
    (void)fx_z63_gate_set_dev_mode(s, next);
    if (fs->cat_built[5]) fx_port_refresh_page(s, &fs->cat_menus[5].page);
    return 1u;
}

static uint32_t restore_factory_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    (void)fx_z63_gate_restore_factory(s);
    if (fs->cat_built[5]) fx_port_refresh_page(s, &fs->cat_menus[5].page);
    return 1u;
}

static uint32_t gated_usb_toggle(void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    if (!atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire))
        return 1u;
    uint32_t r = fx_port_usb_toggle(p);
    if (fs->cat_built[5]) fx_port_refresh_page(s, &fs->cat_menus[5].page);
    return r;
}

static uint32_t cat_debug_refresh(uint32_t (*fn)(void *), void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    uint32_t r = fn(p);
    if (fs && fs->cat_built[5]) fx_port_refresh_page(s, &fs->cat_menus[5].page);
    return r;
}

static uint32_t cat_enable_action(void *p) { return cat_debug_refresh(fx_port_enable_toggle, p); }
static uint32_t cat_reset_action(void *p) { return cat_debug_refresh(fx_port_reset_settings, p); }
#ifdef FX_CARD_PORT_INPUTS
static uint32_t cat_safe_fmt_action(void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    uint32_t r = fx_port_safe_format_toggle(p);
    if (fs && fs->cat_built[3]) fx_port_refresh_page(s, &fs->cat_menus[3].page);
    return r;
}
static uint32_t cat_clear_nvm_action(void *p) { return cat_debug_refresh(fx_port_clear_nvm_action, p); }
#endif

static uint32_t m2_row_action(void *p) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur) return 1u;
    uint32_t idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || idx >= d->count) return 1u;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    uint32_t row_id = rows[idx].word[6];
    (void)p;
    if (row_id < Z63_ROW_M2_BASE || row_id >= Z63_ROW_M2_BASE + Z63_MENU2_SLOTS)
        return 1u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[row_id - Z63_ROW_M2_BASE];
    if (!sl->in_use || !sl->enabled) return 1u;
    if (sl->control == FX_Z63_MENU2_CONTROL_TOGGLE) {
        sl->value = sl->value ? 0u : 1u;
        fx_z63_menu2_push_event(sl, 1u, sl->value);
    } else if (sl->control == FX_Z63_MENU2_CONTROL_CHOICE && sl->option_count > 1u) {
        sl->value = (sl->value + 1u) % sl->option_count;
        fx_z63_menu2_push_event(sl, 1u, sl->value);
    } else if (sl->control == FX_Z63_MENU2_CONTROL_ACTION || sl->control == FX_Z63_MENU2_CONTROL_RADIO) {
        fx_z63_menu2_push_event(sl, 1u, sl->value);
    } else if (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) {
        fs->menu2.own_page_owner = sl->owner;
        fs->own_built = 0u;
    } else if (sl->control == FX_Z63_MENU2_CONTROL_LIST) {
        fs->menu2.list_slot_idx = row_id - Z63_ROW_M2_BASE;
        fs->menu2.list_page = 0u;
        fs->menu2.list_parent = cur->identity >> 16;
        fs->list_built = 0u;
    }
    fx_port_refresh_page(s, (FxNativePage *)cur);
    return 1u;
}

static uint32_t list_step(int delta) {
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    uint32_t pages = (sl->list_total + Z63_LIST_PAGE_ITEMS - 1u) / Z63_LIST_PAGE_ITEMS;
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
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    if (sl->in_use && item < sl->list_total) {
        sl->list_selected = item;
        sl->value = item;
        fx_z63_menu2_push_event(sl, 1u, item);
        fx_port_refresh_page(s, (FxNativePage *)cur);
    }
    return 1u;
}

static FxNativeMenuProfile z63_profile(FxPortState *s, const FxNativePage *parent, uint64_t back) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    return fx_port_make_menu_profile(s, parent, &fs->donor_row, back);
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
    if (!fs || capacity < 6u) return 0;
    fs->donor_row = *profile->row;
    uint32_t n = 0u;
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_PHOTO, Z63_ROW_CAT_PHOTO, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_PHOTO};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_VIDEO, Z63_ROW_CAT_VIDEO, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_VIDEO};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_ASSIST, Z63_ROW_CAT_ASSIST, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_ASSIST};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_FOCUS, Z63_ROW_CAT_FOCUS, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_FOCUS};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_OTHER, Z63_ROW_CAT_OTHER, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_OTHER};
    out[n++] = (FxNativeEntry){Z63_TEXT_CAT_SYSTEM, Z63_ROW_CAT_SYSTEM, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_SYSTEM};
    *count_out = n;
    return 1;
}

static uint32_t row_help_text_id(FxZ63FeatureState *fs, uint32_t row_id) {
    if (row_id >= Z63_ROW_M2_BASE && row_id < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS) {
        uint32_t idx = row_id - Z63_ROW_M2_BASE;
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
        if (sl->in_use && (sl->help[0][0] || sl->help[1][0]))
            return Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE + 1u;
        return 0u;
    }
    switch (row_id) {
    case Z63_ROW_CAT_PHOTO:  return Z63_TEXT_HELP_BASE + 0u;
    case Z63_ROW_CAT_VIDEO:  return Z63_TEXT_HELP_BASE + 1u;
    case Z63_ROW_CAT_ASSIST: return Z63_TEXT_HELP_BASE + 2u;
    case Z63_ROW_CAT_FOCUS:  return Z63_TEXT_HELP_BASE + 3u;
    case Z63_ROW_CAT_SYSTEM: return Z63_TEXT_HELP_BASE + 4u;
    case Z63_ROW_CAT_DEBUG:  return Z63_TEXT_HELP_BASE + 5u;
    case Z63_ROW_ABOUT:      return Z63_TEXT_HELP_BASE + 6u;
    case Z63_ROW_STATUS:     return Z63_TEXT_HELP_BUILTIN_BASE + 0u;
    case 0x7ff4u:            return Z63_TEXT_HELP_BUILTIN_BASE + 1u;
    case 0x7ff5u:            return Z63_TEXT_HELP_BUILTIN_BASE + 2u;
    case Z63_ROW_DEV_MODE:   return Z63_TEXT_HELP_BUILTIN_BASE + 3u;
    case 0x7ff7u:            return Z63_TEXT_HELP_BUILTIN_BASE + 4u;
    case 0x7ff8u:            return Z63_TEXT_HELP_BUILTIN_BASE + 5u;
    case Z63_ROW_RESTORE:    return Z63_TEXT_HELP_BUILTIN_BASE + 6u;
    case 0x7ff9u:            return Z63_TEXT_HELP_BUILTIN_BASE + 7u;
    default:                 return 0u;
    }
}

static void bind_menu_help(FxZ63FeatureState *fs, FxNativeMenu *menu) {
    if (!fs || !menu) return;
    for (uint32_t i = 0u; i < menu->descriptor.count && i < FX_NATIVE_ROWS; ++i)
        menu->rows[i].word[1] = row_help_text_id(fs, menu->rows[i].word[6]);
}

void fx_z63_bind_core_menu_help(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    FxNativeMenu *core = fx_port_core_menu(s);
    if (core && core->descriptor.count)
        bind_menu_help(fs, core);
}

static uint32_t append_m2_entries(FxZ63FeatureState *fs, const FxNativeMenuProfile *profile,
                                  FxZ63Menu2Slot **slots, uint32_t slot_n,
                                  FxNativeEntry *entries, uint32_t cap) {
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < slot_n && n < cap; ++i) {
        FxZ63Menu2Slot *sl = slots[i];
        uint32_t idx = m2_slot_index(fs, sl);
        uint32_t is_sub = (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE ||
                           sl->control == FX_Z63_MENU2_CONTROL_LIST);
        uint64_t next = (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) ? Z63_PAGE_OWN :
                        (sl->control == FX_Z63_MENU2_CONTROL_LIST) ? Z63_PAGE_LIST : profile->stay;
        entries[n++] = (FxNativeEntry){Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE,
                                       Z63_ROW_M2_BASE + idx, is_sub, 0u,
                                       (uintptr_t)m2_row_action, next};
    }
    return n;
}

static FxNativePage *build_category_page(FxPortState *s, FxZ63FeatureState *fs, uint32_t cat_idx) {
    static const struct { uint32_t page_id, title_id, place; } k_cats[7] = {
        {Z63_PAGE_CAT_PHOTO,  Z63_TEXT_CAT_PHOTO,  FX_Z63_MENU_PLACE_CAT_PHOTO},
        {Z63_PAGE_CAT_VIDEO,  Z63_TEXT_CAT_VIDEO,  FX_Z63_MENU_PLACE_CAT_VIDEO},
        {Z63_PAGE_CAT_FOCUS,  Z63_TEXT_CAT_FOCUS,  FX_Z63_MENU_PLACE_CAT_FOCUS},
        {Z63_PAGE_CAT_SYSTEM, Z63_TEXT_CAT_SYSTEM, FX_Z63_MENU_PLACE_CAT_SYSTEM},
        {Z63_PAGE_CAT_ASSIST, Z63_TEXT_CAT_ASSIST, FX_Z63_MENU_PLACE_CAT_ASSIST},
        {Z63_PAGE_CAT_DEBUG,  Z63_TEXT_CAT_DEBUG,  FX_Z63_MENU_PLACE_CAT_DEBUG},
        {Z63_PAGE_CAT_OTHER,  Z63_TEXT_CAT_OTHER,  FX_Z63_MENU_PLACE_CAT_OTHER},
    };
    if (cat_idx >= 7u) return 0;
    FxNativeMenu *menu = &fs->cat_menus[cat_idx];
    uint32_t page_id = k_cats[cat_idx].page_id;
    uint32_t title_id = k_cats[cat_idx].title_id;
    uint64_t back_page = (cat_idx == 5u) ? Z63_PAGE_CAT_SYSTEM : FX_PORT_FENESTRA_ID;
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, back_page);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t n = 0u;
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t sn = fx_z63_menu2_place_slots(fs, k_cats[cat_idx].place, slots, Z63_MENU2_SLOTS);
    n += append_m2_entries(fs, &profile, slots, sn, entries, FX_NATIVE_ROWS - 12u);
    if (cat_idx == 3u) {
#ifdef FX_CARD_PORT_INPUTS
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 23u, 0x7ff8u, 0u, 1u, (uintptr_t)cat_safe_fmt_action, profile.stay};
#endif
        entries[n++] = (FxNativeEntry){Z63_TEXT_CAT_DEBUG, Z63_ROW_CAT_DEBUG, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_DEBUG};
        entries[n++] = (FxNativeEntry){Z63_TEXT_ABOUT_ENTRY, Z63_ROW_ABOUT, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_ABOUT};
    } else if (cat_idx == 5u) {
        entries[n++] = (FxNativeEntry){Z63_TEXT_STATUS, Z63_ROW_STATUS, 0u, 0u, (uintptr_t)fx_port_noop, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 11u, 0x7ff4u, 1u, 0u, (uintptr_t)fx_port_manage_modules, FX_NATIVE_MANAGER_PAGE_BASE};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 12u, 0x7ff5u, 0u, 1u, (uintptr_t)cat_enable_action, profile.stay};
        entries[n++] = (FxNativeEntry){Z63_TEXT_DEV_MODE, Z63_ROW_DEV_MODE, 0u, 0u, (uintptr_t)dev_mode_toggle_action, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 20u, 0x7ff7u, 0u, 1u, (uintptr_t)gated_usb_toggle, profile.stay};
#ifdef FX_CARD_PORT_INPUTS
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 2u, 0x7ffau, 0u, 1u, (uintptr_t)fx_port_noop, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 7u, 0x7ffbu, 0u, 0u, (uintptr_t)cat_clear_nvm_action, profile.stay};
#endif
        entries[n++] = (FxNativeEntry){Z63_TEXT_RESTORE, Z63_ROW_RESTORE, 0u, 0u, (uintptr_t)restore_factory_action, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 16u, 0x7ff9u, 0u, 0u, (uintptr_t)cat_reset_action, profile.stay};
    } else if (!n) {
        entries[n++] = (FxNativeEntry){Z63_TEXT_EMPTY, Z63_ROW_EMPTY, 0u, 0u, (uintptr_t)fx_port_noop, profile.stay};
    }
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(menu, 0, sizeof(*menu));
    if (fx_native_menu_build(menu, &profile, page_id, title_id, entries, n, cb) != FX_OK)
        return 0;
    bind_menu_help(fs, menu);
    fs->cat_built[cat_idx] = 1u;
    return &menu->page;
}

static FxNativePage *build_own_page(FxPortState *s, FxZ63FeatureState *fs) {
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, FX_PORT_FENESTRA_ID);
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t sn = fx_z63_menu2_own_slots(fs, fs->menu2.own_page_owner, slots, Z63_MENU2_SLOTS);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t n = append_m2_entries(fs, &profile, slots, sn, entries, FX_NATIVE_ROWS);
    if (!n) entries[n++] = (FxNativeEntry){Z63_TEXT_EMPTY, Z63_ROW_EMPTY, 0u, 0u, (uintptr_t)fx_port_noop, profile.stay};
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(&fs->own_menu, 0, sizeof(fs->own_menu));
    if (fx_native_menu_build(&fs->own_menu, &profile, Z63_PAGE_OWN, FX_PORT_TEXT_BASE, entries, n, cb) != FX_OK)
        return 0;
    bind_menu_help(fs, &fs->own_menu);
    fs->own_built = 1u;
    return &fs->own_menu.page;
}

static FxNativePage *build_list_page(FxPortState *s, FxZ63FeatureState *fs) {
    FxZ63Menu2Slot *sl = &fs->menu2.slots[fs->menu2.list_slot_idx];
    uint32_t back = fs->menu2.list_parent ? fs->menu2.list_parent : FX_PORT_FENESTRA_ID;
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, back);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t n = 0u, start = fs->menu2.list_page * Z63_LIST_PAGE_ITEMS;
    if (start > 0u)
        entries[n++] = (FxNativeEntry){Z63_TEXT_LIST_PREV, Z63_ROW_LIST_PREV, 0u, 0u, (uintptr_t)list_prev_action, Z63_PAGE_LIST};
    for (uint32_t i = start; i < sl->list_total && i < start + Z63_LIST_PAGE_ITEMS && n < FX_NATIVE_ROWS - 1u; ++i)
        entries[n++] = (FxNativeEntry){Z63_TEXT_LIST_BASE + i, Z63_ROW_LIST_BASE + i, 0u, 0u, (uintptr_t)list_item_action, profile.stay};
    if (start + Z63_LIST_PAGE_ITEMS < sl->list_total)
        entries[n++] = (FxNativeEntry){Z63_TEXT_LIST_NEXT, Z63_ROW_LIST_NEXT, 0u, 0u, (uintptr_t)list_next_action, Z63_PAGE_LIST};
    if (!n)
        entries[n++] = (FxNativeEntry){Z63_TEXT_EMPTY, Z63_ROW_LIST_BACK, 0u, 0u, (uintptr_t)fx_port_noop, profile.stay};
    uint32_t title_id = Z63_TEXT_M2_BASE + fs->menu2.list_slot_idx * Z63_TEXT_M2_STRIDE;
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(&fs->list_menu, 0, sizeof(fs->list_menu));
    if (fx_native_menu_build(&fs->list_menu, &profile, Z63_PAGE_LIST, title_id, entries, n, cb) != FX_OK)
        return 0;
    fs->list_built = 1u;
    return &fs->list_menu.page;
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
    for (uint32_t i = 0u; i < Z63_ABOUT_ROWS; ++i)
        fs->about_menu.rows[i].word[1] = Z63_TEXT_ABOUT_ROWS + i * 2u + 1u;
    fs->about_built = 1u;
    return &fs->about_menu.page;
}

FxNativePage *fx_z63_lookup_page(FxPortState *s, uint32_t group, uint32_t id, int *handled) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || group != 2u) return 0;
    id &= 65535u;
    if (atomic_exchange_explicit(&fs->menu2.dirty, 0u, memory_order_acq_rel)) {
        memset(fs->cat_built, 0, sizeof(fs->cat_built));
        fs->own_built = 0u;
        fx_z63_bind_core_menu_help(s);
    }
    if (id >= Z63_PAGE_CAT_PHOTO && id <= Z63_PAGE_CAT_SYSTEM) {
        *handled = 1;
        uint32_t c = id - Z63_PAGE_CAT_PHOTO;
        return fs->cat_built[c] ? &fs->cat_menus[c].page : build_category_page(s, fs, c);
    }
    if (id == Z63_PAGE_CAT_ASSIST || id == Z63_PAGE_CAT_DEBUG || id == Z63_PAGE_CAT_OTHER) {
        *handled = 1;
        uint32_t c = (id == Z63_PAGE_CAT_ASSIST) ? 4u : (id == Z63_PAGE_CAT_DEBUG ? 5u : 6u);
        return fs->cat_built[c] ? &fs->cat_menus[c].page : build_category_page(s, fs, c);
    }
    if (id == Z63_PAGE_OWN) {
        *handled = 1;
        return fs->own_built ? &fs->own_menu.page : build_own_page(s, fs);
    }
    if (id == Z63_PAGE_LIST) {
        *handled = 1;
        return fs->list_built ? &fs->list_menu.page : build_list_page(s, fs);
    }
    if (id == Z63_PAGE_ABOUT) {
        *handled = 1;
        return build_about_page(s, fs);
    }
    FxNativePage *ov = fx_z63_menu_lookup_page_override(s, group, id);
    if (ov) {
        *handled = 1;
        return ov;
    }
    return 0;
}

uint32_t fx_z63_row_value(FxPortState *s, const FxNativePage *page, uint32_t row_id,
                          int *enabled, int *handled) {
    (void)page;
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0u;
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    int dev_on = atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire) != 0u;
    if (row_id == Z63_ROW_STATUS) { *enabled = 0; *handled = 1; return 0u; }
    if (row_id == Z63_ROW_DEV_MODE) { *enabled = master_on; *handled = 1; return 0u; }
    if (row_id == 0x7ff7u) {
        *enabled = master_on && dev_on && fx_port_menu_ptp_active();
        *handled = 1;
        return FX_PORT_TEXT_BASE + (atomic_load(&fx_port_core_ptp(s)->enabled) ? 14u : 15u);
    }
    if (row_id >= Z63_ROW_M2_BASE && row_id < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[row_id - Z63_ROW_M2_BASE];
        *enabled = master_on && sl->in_use && sl->enabled &&
                   sl->control != FX_Z63_MENU2_CONTROL_STATUS;
        *handled = 1;
        return 0u;
    }
    return 0u;
}
