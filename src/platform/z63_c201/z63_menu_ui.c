/* Z6III C2.01 Chinese menu tree, category/own/list/about pages, and gating.
 * Zero .data/.bss: all mutable state lives in FxZ63FeatureState. */
#include "z63_features.h"
#include "native_menus/native_page_override.h"
#include "native_menus/photo_native_pages_addrs.h"
#include "native_menus/video_native_pages_addrs.h"
#include "native_menus/monitor_native_pages_addrs.h"
#include "native_menus/ai_native_pages_addrs.h"
#include "fenestra_memory.h"
#include "fenestra_native_ui_callbacks.h"

#define OWN_INDEX 7u
#define Z63_SETUP_EXTRA_MAX 8u
#define Z63_SETUP_ROW_CAP (FX_PORT_SETUP_STOCK_ROW_COUNT + 2u + Z63_SETUP_EXTRA_MAX)
#define Z63_SOUND_PAGE_ID 0x2efu
#define Z63_NATIVE_EXTRA_MAX 8u
#define Z63_NATIVE_PAGE_COUNT 11u
#define Z63_NATIVE_ROW_POOL 320u

typedef struct {
    uint32_t page_id;
    uint32_t place0;
    uint32_t place1;
    uint16_t pool_off;
    uint16_t pool_cap;
} Z63NativePageMap;

static const Z63NativePageMap k_native_pages[Z63_NATIVE_PAGE_COUNT] = {
    {Z63_PNP_PAGE_IMAGE_ID,         FX_Z63_MENU_PLACE_NATIVE_PHOTO_IMAGE,    0u,                              0u,  12u},
    {Z63_PNP_PAGE_AREA_ID,          FX_Z63_MENU_PLACE_NATIVE_PHOTO_AREA,     0u,                             12u,  16u},
    {Z63_PNP_PAGE_TONE_ID,          FX_Z63_MENU_PLACE_NATIVE_PHOTO_TONE,     0u,                             28u,  12u},
    {Z63_VN_PAGE_ROOT,              FX_Z63_MENU_PLACE_NATIVE_VIDEO_NRAW,     FX_Z63_MENU_PLACE_NATIVE_VIDEO_EXTRA, 40u, 56u},
    {Z63_VN_PAGE_FILE,              FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,     0u,                             96u,  20u},
    {Z63_VN_PAGE_TONE,              FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE,     0u,                            116u,  20u},
    {Z63_MNP_MONITOR_PAGE_ID,       FX_Z63_MENU_PLACE_NATIVE_MONITOR_ASSIST, FX_Z63_MENU_PLACE_RETIRED_12,  136u, 108u},
    {Z63_AI_NATIVE_PAGE_PHOTO_AF,   FX_Z63_MENU_PLACE_NATIVE_AF_ROW,         0u,                            244u,  16u},
    {Z63_AI_NATIVE_PAGE_IMENU_AF,   FX_Z63_MENU_PLACE_NATIVE_AF_ROW,         0u,                            260u,  16u},
    {Z63_AI_NATIVE_PAGE_VIDEO_16A,  FX_Z63_MENU_PLACE_NATIVE_AF_ROW,         0u,                            276u,  16u},
    {Z63_SOUND_PAGE_ID,             FX_Z63_MENU_PLACE_NATIVE_SOUND_ROW,      0u,                            292u,  28u},
};

static struct {
    FxNativePage page;
    FxNativeDescriptor descriptor;
    FxNativeRow rows[Z63_SETUP_ROW_CAP];
    uintptr_t events[Z63_SETUP_ROW_CAP];
    FxNativeEvent handlers[Z63_SETUP_EXTRA_MAX][FX_NATIVE_EVENTS];
    uint8_t built;
} g_setup_proj;

static struct {
    FxNativePage pages[Z63_NATIVE_PAGE_COUNT];
    FxNativeDescriptor descriptors[Z63_NATIVE_PAGE_COUNT];
    FxNativeRow rows[Z63_NATIVE_ROW_POOL];
    uintptr_t events[Z63_NATIVE_ROW_POOL];
    FxNativeEvent handlers[Z63_NATIVE_PAGE_COUNT][Z63_NATIVE_EXTRA_MAX][FX_NATIVE_EVENTS];
    uint8_t built[Z63_NATIVE_PAGE_COUNT];
} g_native_proj;

static int native_page_index(const FxNativePage *page) {
    for (int i = 0; i < (int)Z63_NATIVE_PAGE_COUNT; ++i)
        if (g_native_proj.built[i] && page == &g_native_proj.pages[i]) return i;
    return -1;
}

static int native_map_index(uint32_t page_id) {
    for (int i = 0; i < (int)Z63_NATIVE_PAGE_COUNT; ++i)
        if (k_native_pages[i].page_id == page_id) return i;
    return -1;
}

static int menu_index(FxZ63FeatureState *fs, const FxNativePage *page) {
    for (int i = 0; i < 7; ++i)
        if (page == &fs->cat_menus[i].page) return i;
    return page == &fs->own_menu.page ? (int)OWN_INDEX : -1;
}

static uint32_t slot_index(uint32_t text) {
    return (text - Z63_TEXT_M2_BASE) / Z63_TEXT_M2_STRIDE;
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

static uint32_t cat_manage_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !fs->cat_built[5]) return 0u;
    return fx_port_manage_modules_from(s, &fs->cat_menus[5].page);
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

static uint32_t dispatch_m2_slot(FxPortState *s, FxZ63FeatureState *fs,
                                 const FxNativePage *cur, uint32_t slot) {
    if (slot >= Z63_MENU2_SLOTS) return 1u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
    if (!atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) ||
        !sl->in_use || !sl->visible || !sl->enabled) return 1u;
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
        fs->menu_page[OWN_INDEX] = 0u;
    } else if (sl->control == FX_Z63_MENU2_CONTROL_LIST) {
        fs->menu2.list_slot_idx = slot;
        fs->menu2.list_page = 0u;
        fs->menu2.list_parent = cur->identity >> 16;
        fs->list_built = 0u;
    }
    fx_port_refresh_page(s, (FxNativePage *)cur);
    return 1u;
}

static uint32_t setup_m2_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur || (cur != &g_setup_proj.page && native_page_index(cur) < 0)) return 1u;
    uint32_t idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || idx >= d->count) return 1u;
    uint32_t text = ((const FxNativeRow *)d->rows)[idx].word[0];
    return dispatch_m2_slot(s, fs, cur, slot_index(text));
}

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
    uint32_t text = rows[idx].word[0];
    (void)p;
    int c = menu_index(fs, cur);
    if (c < 0) return 1u;
    if (text == Z63_TEXT_LIST_PREV || text == Z63_TEXT_LIST_NEXT) {
        if (text == Z63_TEXT_LIST_NEXT) ++fs->menu_page[c];
        else if (fs->menu_page[c]) --fs->menu_page[c];
        fx_port_refresh_page(s, (FxNativePage *)cur);
        return 1u;
    }
    return dispatch_m2_slot(s, fs, cur, slot_index(text));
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
    if (atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) &&
        sl->in_use && sl->visible && sl->enabled && item < sl->list_total) {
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

static const struct { uint32_t page_id, title_id, place; } k_cats[] = {
        {Z63_PAGE_CAT_PHOTO,  Z63_TEXT_CAT_PHOTO,  FX_Z63_MENU_PLACE_CAT_PHOTO},
        {Z63_PAGE_CAT_VIDEO,  Z63_TEXT_CAT_VIDEO,  FX_Z63_MENU_PLACE_CAT_VIDEO},
        {Z63_PAGE_CAT_FOCUS,  Z63_TEXT_CAT_FOCUS,  FX_Z63_MENU_PLACE_CAT_FOCUS},
        {Z63_PAGE_CAT_SYSTEM, Z63_TEXT_CAT_SYSTEM, FX_Z63_MENU_PLACE_CAT_SYSTEM},
        {Z63_PAGE_CAT_ASSIST, Z63_TEXT_CAT_ASSIST, FX_Z63_MENU_PLACE_CAT_ASSIST},
        {Z63_PAGE_CAT_DEBUG,  Z63_TEXT_CAT_DEBUG,  FX_Z63_MENU_PLACE_CAT_DEBUG},
        {Z63_PAGE_CAT_OTHER,  Z63_TEXT_CAT_OTHER,  FX_Z63_MENU_PLACE_CAT_OTHER},
        {Z63_PAGE_OWN, FX_PORT_TEXT_BASE, FX_Z63_MENU_PLACE_OWN_PAGE},
};

static FxNativePage *build_category_page(FxPortState *s, FxZ63FeatureState *fs, uint32_t cat_idx) {
    if (cat_idx > OWN_INDEX) return 0;
    FxNativeMenu *menu = cat_idx == OWN_INDEX ? &fs->own_menu : &fs->cat_menus[cat_idx];
    uint32_t page_id = k_cats[cat_idx].page_id;
    uint32_t title_id = k_cats[cat_idx].title_id;
    FxNativeMenuProfile profile = z63_profile(s, &fx_port_core_menu(s)->page, FX_PORT_FENESTRA_ID);
    FxNativeEntry entries[FX_NATIVE_ROWS];
    uint32_t n = 0u;
    if (cat_idx == 3u) {
#ifdef FX_CARD_PORT_INPUTS
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 23u, 0x7ff8u, 0u, 1u, (uintptr_t)cat_safe_fmt_action, profile.stay};
#endif
        entries[n++] = (FxNativeEntry){Z63_TEXT_CAT_DEBUG, Z63_ROW_CAT_DEBUG, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_CAT_DEBUG};
        entries[n++] = (FxNativeEntry){Z63_TEXT_ABOUT_ENTRY, Z63_ROW_ABOUT, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_ABOUT};
    } else if (cat_idx == 5u) {
        entries[n++] = (FxNativeEntry){Z63_TEXT_STATUS, Z63_ROW_STATUS, 0u, 0u, (uintptr_t)fx_port_noop, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 11u, 0x7ff4u, 1u, 0u, (uintptr_t)cat_manage_action, FX_NATIVE_MANAGER_PAGE_BASE};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 12u, 0x7ff5u, 0u, 1u, (uintptr_t)cat_enable_action, profile.stay};
        entries[n++] = (FxNativeEntry){Z63_TEXT_DEV_MODE, Z63_ROW_DEV_MODE, 0u, 0u, (uintptr_t)dev_mode_toggle_action, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 20u, 0x7ff7u, 0u, 1u, (uintptr_t)gated_usb_toggle, profile.stay};
#ifdef FX_CARD_PORT_INPUTS
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 2u, 0x7ffau, 0u, 1u, (uintptr_t)fx_port_noop, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 7u, 0x7ffbu, 0u, 0u, (uintptr_t)cat_clear_nvm_action, profile.stay};
#endif
        entries[n++] = (FxNativeEntry){Z63_TEXT_RESTORE, Z63_ROW_RESTORE, 0u, 0u, (uintptr_t)restore_factory_action, profile.stay};
        entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 16u, 0x7ff9u, 0u, 0u, (uintptr_t)cat_reset_action, profile.stay};
    }
    /* Stock creates row widgets only once. Keep physical IDs and the page address stable. */
    for (; n < FX_NATIVE_ROWS; ++n)
        entries[n] = (FxNativeEntry){Z63_TEXT_EMPTY, Z63_ROW_M2_BASE + n, 1u, 0u,
                                     (uintptr_t)m2_row_action, profile.stay};
    uintptr_t cb[5];
    fill_callbacks(cb);
    memset(menu, 0, sizeof(*menu));
    if (fx_native_menu_build(menu, &profile, page_id, title_id, entries, n, cb) != FX_OK)
        return 0;
    bind_menu_help(fs, menu);
    if (cat_idx == OWN_INDEX) fs->own_built = 1u;
    else fs->cat_built[cat_idx] = 1u;
    return &menu->page;
}

static FxNativePage *build_setup_native_page(FxPortState *s, FxZ63FeatureState *fs) {
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t setup_n = fx_z63_menu2_place_slots(fs, FX_Z63_MENU_PLACE_NATIVE_SETUP, slots, Z63_MENU2_SLOTS);
    if (!setup_n) {
        g_setup_proj.built = 0u;
        return 0;
    }
    FxNativePage *stock = fx_port_stock_page(2u, FX_PORT_SETUP_ID);
    uint32_t base_n = s->setup.count;
    if (!stock || !base_n || base_n > FX_PORT_SETUP_STOCK_ROW_COUNT + 2u) return 0;
    FxNativeMenuProfile profile = z63_profile(s, stock, FX_PORT_SETUP_ID);
    g_setup_proj.page = *stock;
    g_setup_proj.descriptor = s->setup;
    memcpy(g_setup_proj.rows, s->rows, base_n * sizeof(FxNativeRow));
    memcpy(g_setup_proj.events, s->events, base_n * sizeof(uintptr_t));
    uint32_t add = setup_n < Z63_SETUP_EXTRA_MAX ? setup_n : Z63_SETUP_EXTRA_MAX;
    for (uint32_t i = 0u; i < add; ++i) {
        FxZ63Menu2Slot *sl = slots[i];
        uint32_t idx = (uint32_t)(sl - fs->menu2.slots);
        uint32_t pos = base_n + i;
        uint64_t next = (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) ? Z63_PAGE_OWN :
                        (sl->control == FX_Z63_MENU2_CONTROL_LIST) ? Z63_PAGE_LIST : profile.stay;
        FxNativeRow r = fs->donor_row;
        r.word[0] = Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE;
        r.word[1] = row_help_text_id(fs, Z63_ROW_M2_BASE + idx);
        r.word[2] = 65535u;
        r.word[6] = Z63_ROW_M2_BASE + idx;
        g_setup_proj.rows[pos] = r;
        if (fx_native_menu_link(g_setup_proj.handlers[i], profile.navigation, profile.terminal,
                                profile.select_events, (uintptr_t)setup_m2_action, next) != FX_OK)
            return 0;
        g_setup_proj.events[pos] = (uintptr_t)g_setup_proj.handlers[i];
    }
    g_setup_proj.descriptor.rows = (uintptr_t)g_setup_proj.rows;
    g_setup_proj.descriptor.events = (uintptr_t)g_setup_proj.events;
    g_setup_proj.descriptor.count = (uint16_t)(base_n + add);
    g_setup_proj.page.descriptor = (uintptr_t)&g_setup_proj.descriptor;
    g_setup_proj.built = 1u;
    return &g_setup_proj.page;
}

static uint32_t collect_native_slots(FxZ63FeatureState *fs, const Z63NativePageMap *map,
                                     FxZ63Menu2Slot **out, uint32_t cap) {
    uint32_t n = fx_z63_menu2_place_slots(fs, map->place0, out, cap);
    if (map->place1 && n < cap) {
        FxZ63Menu2Slot *extra[Z63_MENU2_SLOTS];
        uint32_t m = fx_z63_menu2_place_slots(fs, map->place1, extra, Z63_MENU2_SLOTS);
        for (uint32_t i = 0u; i < m && n < cap; ++i) {
            uint32_t pos = n++;
            while (pos > 0u && (int32_t)extra[i]->order < (int32_t)out[pos - 1u]->order) {
                out[pos] = out[pos - 1u];
                --pos;
            }
            out[pos] = extra[i];
        }
    }
    return n;
}

static FxNativePage *build_native_projected_page(FxPortState *s, FxZ63FeatureState *fs,
                                                 int map_idx, FxNativePage *base_override) {
    if (map_idx < 0 || map_idx >= (int)Z63_NATIVE_PAGE_COUNT) return base_override;
    const Z63NativePageMap *map = &k_native_pages[map_idx];
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t slot_n = collect_native_slots(fs, map, slots, Z63_MENU2_SLOTS);
    if (!slot_n) {
        g_native_proj.built[map_idx] = 0u;
        return base_override;
    }
    FxNativePage *base = base_override ? base_override : fx_port_stock_page(2u, map->page_id);
    if (!base || !base->descriptor) return base_override;
    const FxNativeDescriptor *bd = (const FxNativeDescriptor *)base->descriptor;
    if (!bd->rows || !bd->events) return base_override;
    uint32_t base_n = bd->count;
    uint32_t max_extra = map->pool_cap > base_n ? (map->pool_cap - base_n) : 0u;
    if (max_extra > Z63_NATIVE_EXTRA_MAX) max_extra = Z63_NATIVE_EXTRA_MAX;
    if (!max_extra || base_n > map->pool_cap) return base_override;
    uint32_t add = slot_n < max_extra ? slot_n : max_extra;
    FxNativeRow *dst_rows = g_native_proj.rows + map->pool_off;
    uintptr_t *dst_events = g_native_proj.events + map->pool_off;
    memcpy(dst_rows, (const void *)bd->rows, base_n * sizeof(FxNativeRow));
    memcpy(dst_events, (const void *)bd->events, base_n * sizeof(uintptr_t));
    FxNativeRow tmpl = fs->donor_row;
    if (!tmpl.word[6] && base_n > 0u) tmpl = dst_rows[0];
    FxNativeMenuProfile profile = z63_profile(s, base, map->page_id);
    for (uint32_t i = 0u; i < add; ++i) {
        FxZ63Menu2Slot *sl = slots[i];
        uint32_t idx = (uint32_t)(sl - fs->menu2.slots);
        uint32_t pos = base_n + i;
        uint64_t next = (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) ? Z63_PAGE_OWN :
                        (sl->control == FX_Z63_MENU2_CONTROL_LIST) ? Z63_PAGE_LIST : profile.stay;
        FxNativeRow r = tmpl;
        r.word[0] = Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE;
        r.word[1] = row_help_text_id(fs, Z63_ROW_M2_BASE + idx);
        r.word[2] = 65535u;
        r.word[6] = Z63_ROW_M2_BASE + idx;
        dst_rows[pos] = r;
        if (fx_native_menu_link(g_native_proj.handlers[map_idx][i], profile.navigation,
                                profile.terminal, profile.select_events,
                                (uintptr_t)setup_m2_action, next) != FX_OK)
            return base_override;
        dst_events[pos] = (uintptr_t)g_native_proj.handlers[map_idx][i];
    }
    g_native_proj.pages[map_idx] = *base;
    g_native_proj.descriptors[map_idx] = *bd;
    g_native_proj.descriptors[map_idx].rows = (uintptr_t)dst_rows;
    g_native_proj.descriptors[map_idx].events = (uintptr_t)dst_events;
    g_native_proj.descriptors[map_idx].count = (uint16_t)(base_n + add);
    g_native_proj.pages[map_idx].descriptor = (uintptr_t)&g_native_proj.descriptors[map_idx];
    g_native_proj.built[map_idx] = 1u;
    return &g_native_proj.pages[map_idx];
}

void fx_z63_refresh_pending_menu(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_exchange_explicit(&fs->menu2.dirty, 0u, memory_order_acq_rel)) return;
    FxNativePage *page = fx_port_hal()->ui.current_page();
    if (menu_index(fs, page) >= 0) fx_port_refresh_page(s, page);
    else if (g_setup_proj.built && page == &g_setup_proj.page) {
        if (build_setup_native_page(s, fs)) fx_port_refresh_page(s, page);
    } else {
        int np = native_page_index(page);
        if (np >= 0) {
            FxNativePage *ov = fx_z63_menu_lookup_page_override(s, 2u, k_native_pages[np].page_id);
            if (build_native_projected_page(s, fs, np, ov)) fx_port_refresh_page(s, page);
        }
    }
}

int fx_z63_prepare_menu_page(FxPortState *s, FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (fs && g_setup_proj.built && page == &g_setup_proj.page)
        return build_setup_native_page(s, fs) != 0;
    if (fs) {
        int np = native_page_index(page);
        if (np >= 0) {
            FxNativePage *ov = fx_z63_menu_lookup_page_override(s, 2u, k_native_pages[np].page_id);
            return build_native_projected_page(s, fs, np, ov) != 0;
        }
    }
    int c = fs ? menu_index(fs, page) : -1;
    if (c < 0) return 0;
    FxNativeMenu *menu = c == OWN_INDEX ? &fs->own_menu : &fs->cat_menus[c];
    uint32_t first = 0u;
    while (first < FX_NATIVE_ROWS && menu->rows[first].word[6] != Z63_ROW_M2_BASE + first) ++first;
    uint32_t cap = FX_NATIVE_ROWS - first;
    if (cap < 3u) return 0;
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t count = c == OWN_INDEX
        ? fx_z63_menu2_own_slots(fs, fs->menu2.own_page_owner, slots, Z63_MENU2_SLOTS)
        : fx_z63_menu2_place_slots(fs, k_cats[c].place, slots, Z63_MENU2_SLOTS);
    uint32_t step = count > cap ? cap - 2u : cap;
    uint32_t last = count ? (count - 1u) / step : 0u;
    if (fs->menu_page[c] > last) fs->menu_page[c] = (uint8_t)last;
    uint32_t start = fs->menu_page[c] * step, end = start + step;
    if (end > count) end = count;
    const FxNativeVisibilityProfile *vis = fx_port_hal()->ui.visibility;
    for (uint32_t i = first; i < FX_NATIVE_ROWS; ++i) {
        uint32_t pos = i - first, text = Z63_TEXT_EMPTY, help = 0u;
        uint64_t next = FX_PORT_MENU_STAY_SELECTOR;
        uint32_t j = start + pos - (start != 0u);
        int visible = 1;
        if (start && !pos) text = Z63_TEXT_LIST_PREV;
        else if (j < end) {
            FxZ63Menu2Slot *sl = slots[j];
            uint32_t idx = (uint32_t)(sl - fs->menu2.slots);
            text = Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE;
            help = row_help_text_id(fs, Z63_ROW_M2_BASE + idx);
            if (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) next = Z63_PAGE_OWN;
            if (sl->control == FX_Z63_MENU2_CONTROL_LIST) next = Z63_PAGE_LIST;
        } else if (j == end && end < count) text = Z63_TEXT_LIST_NEXT;
        else visible = !i && !count;
        menu->rows[i].word[0] = text;
        menu->rows[i].word[1] = help;
        for (uint32_t k = 0u; k < FX_NATIVE_EVENTS; ++k)
            if (menu->handlers[i][k].callback == (uintptr_t)m2_row_action)
                menu->handlers[i][k].next = next;
        (void)fx_native_row_visibility(vis, page, Z63_ROW_M2_BASE + i, visible);
        (void)fx_native_row_arrow(vis, page, Z63_ROW_M2_BASE + i, next != FX_PORT_MENU_STAY_SELECTOR);
    }
    return 1;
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
        return fs->own_built ? &fs->own_menu.page : build_category_page(s, fs, OWN_INDEX);
    }
    if (id == Z63_PAGE_LIST) {
        *handled = 1;
        return fs->list_built ? &fs->list_menu.page : build_list_page(s, fs);
    }
    if (id == Z63_PAGE_ABOUT) {
        *handled = 1;
        return build_about_page(s, fs);
    }
    if (id == FX_PORT_SETUP_ID) {
        FxNativePage *sp = build_setup_native_page(s, fs);
        if (sp) {
            *handled = 1;
            return sp;
        }
        return 0;
    }
    FxNativePage *ov = fx_z63_menu_lookup_page_override(s, group, id);
    int np = native_map_index(id);
    if (np >= 0) {
        FxNativePage *proj = build_native_projected_page(s, fs, np, ov);
        if (proj) {
            *handled = 1;
            return proj;
        }
    }
    if (ov) {
        *handled = 1;
        return ov;
    }
    return 0;
}

uint32_t fx_z63_row_value(FxPortState *s, const FxNativePage *page, uint32_t row_id,
                          int *enabled, int *handled) {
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
    if ((page == &g_setup_proj.page || native_page_index(page) >= 0) &&
        row_id >= Z63_ROW_M2_BASE && row_id < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS) {
        uint32_t idx = row_id - Z63_ROW_M2_BASE;
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
        *enabled = master_on && sl->in_use && sl->visible && sl->enabled &&
                   sl->control != FX_Z63_MENU2_CONTROL_STATUS;
        *handled = 1;
        return 0u;
    }
    if (row_id >= Z63_ROW_M2_BASE && row_id < Z63_ROW_M2_BASE + FX_NATIVE_ROWS && menu_index(fs, page) >= 0) {
        const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
        uint32_t text = ((const FxNativeRow *)d->rows)[row_id - Z63_ROW_M2_BASE].word[0];
        uint32_t idx = slot_index(text);
        *enabled = text == Z63_TEXT_LIST_PREV || text == Z63_TEXT_LIST_NEXT;
        if (idx < Z63_MENU2_SLOTS) {
            const FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
            *enabled = master_on && sl->in_use && sl->visible && sl->enabled &&
                       sl->control != FX_Z63_MENU2_CONTROL_STATUS;
        }
        *handled = 1;
        return 0u;
    }
    return 0u;
}
