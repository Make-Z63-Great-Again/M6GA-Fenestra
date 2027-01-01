#ifndef Z63_MENU_SLIDER_H
#define Z63_MENU_SLIDER_H

#include "../z63_features.h"
#include "menu3_projection.h"
#pragma weak fx_z63_m3_proj_collect
#pragma weak fx_z63_m3_proj_list_meta
#include "../z63_c201_addrs.h"
#include "../z63_menu_registry.h"
#include "fenestra_startup_ui.h"
#include "fenestra_memory.h"

enum {
    Z63_HELP_EVENT_ID = 0x02ddu,
    Z63_HELP_PAGE_ID  = 7u,
    Z63_HELP_NONE     = 0xffffu,
};

/* Native Z6III C2.01 ON/OFF slider widget helpers (Airplane/Silent style).
 * Zero .data/.bss and zero raw firmware addresses. */
static inline int fx_z63_slider_ram(const void *p, uint32_t n) {
    uintptr_t a = (uintptr_t)p;
    return p && !(a & 7u) && a >= (uintptr_t)FX_PORT_DDR_MIN &&
           a <= (uintptr_t)FX_PORT_DDR_MAX && n <= (uintptr_t)FX_PORT_DDR_MAX - a;
}

/* The stock mark function dereferences the per-row state at page+0x48. */
static inline void fx_z63_mark_list_rows(const FxPortHal *hal, FxNativePage *page, uint32_t selected) {
    const FxNativeLayoutProfile *layout = hal->ui.layout;
    if (!layout || !layout->reset_check || hal->ui.current_page() != page ||
        !fx_z63_slider_ram((const void *)(uintptr_t)page->unknown[2], 16u)) return;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    if (!d || !d->rows || d->count > FX_NATIVE_ROWS) return;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    void (*set_check)(FxNativePage *, uint32_t, uint32_t) =
        (void (*)(FxNativePage *, uint32_t, uint32_t))layout->reset_check;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t id = rows[i].word[6];
        if (id >= Z63_ROW_LIST_BASE && id < Z63_ROW_LIST_BASE + FX_Z63_MENU2_LIST_MAX)
            set_check(page, id, id - Z63_ROW_LIST_BASE == selected);
    }
}

static inline void fx_z63_make_slider_row(FxNativeRow *row, int keep_arrow) {
    if (!row) return;
    row->word[4] = (row->word[4] & ~(keep_arrow ? UINT32_C(0x01) : UINT32_C(0x41))) |
                   UINT32_C(0x20800001);
    row->word[5] = 0x125eu;
}

static inline void fx_z63_row_slider(const FxPortHal *hal, FxNativePage *page,
                                     uint32_t row_id, int show, int on, int enabled) {
    if (!hal || !hal->ui.visibility || !hal->ui.text) return;
    const FxNativeVisibilityProfile *vis = hal->ui.visibility;
    const FxNativeTextProfile *text = hal->ui.text;
    if (!vis->current_page || !vis->row_lookup || !vis->child_lookup || !vis->set_active ||
        !vis->row_draw || !text->set_disabled || !vis->value_child || vis->row_bytes < 0x70u)
        return;
    if (!fx_z63_slider_ram(page, (uint32_t)sizeof(*page)) ||
        ((void *(*)(void))vis->current_page)() != page ||
        !fx_z63_slider_ram(fx_native_page_rows(page), 0xd8u))
        return;
    void *row = ((void *(*)(uint32_t, void *))vis->row_lookup)(row_id, fx_native_page_rows(page));
    uintptr_t draw = 0u;
    if (!fx_z63_slider_ram(row, vis->row_bytes)) return;
    memcpy(&draw, (const uint8_t *)row + 0x48u, sizeof(draw));
    if (draw != vis->row_draw) return;
    void *holder = ((void *(*)(void *, uint32_t))vis->child_lookup)(row, vis->value_child);
    if (!fx_z63_slider_ram(holder, 0x120u)) return;
    void *icon = 0;
    uint32_t icon_kind = 0u;
    memcpy(&icon, (const uint8_t *)holder + 0x118u, sizeof(icon));
    if (!fx_z63_slider_ram(icon, 0xe8u)) return;
    memcpy(&icon_kind, icon, sizeof(icon_kind));
    if (icon_kind != 0x4debu) return;
    if (show) {
        static const uint32_t k_on[4]  = {0x125cu, 0x125du, 0x125du, 0x125cu};
        static const uint32_t k_off[4] = {0x125eu, 0x125fu, 0x125fu, 0x125eu};
        const uint32_t *ids = on ? k_on : k_off;
        uint32_t zero = 0u;
        memcpy((uint8_t *)icon + 0x08u, &ids[0], sizeof(ids[0]));
        memcpy((uint8_t *)icon + 0xd0u, ids, 16u);
        memcpy((uint8_t *)icon + 0xe0u, &zero, sizeof(zero));
        ((void (*)(void *, uint32_t))vis->set_active)(holder, 1u);
        ((void (*)(void *, uint32_t))vis->set_active)(icon, 1u);
        ((void (*)(void *, uint32_t))text->set_disabled)(holder, (uint32_t)!enabled);
    } else {
        ((void (*)(void *, uint32_t))vis->set_active)(holder, 0u);
        ((void (*)(void *, uint32_t))vis->set_active)(icon, 0u);
    }
    if (hal->ui.title && hal->ui.title->mark_dirty) {
        ((void (*)(void *, uint32_t))hal->ui.title->mark_dirty)(holder, 1u);
        ((void (*)(void *, uint32_t))hal->ui.title->mark_dirty)(icon, 1u);
    }
}

static inline void fx_z63_prepare_sys_sliders(FxPortState *s, FxZ63FeatureState *fs,
                                              FxNativePage *page) {
    const FxPortHal *hal = fx_port_hal();
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    int dev_on = atomic_load_explicit(&fs->gate.dev_mode, memory_order_acquire) != 0u;
    FxPtp *ptp = fx_port_core_ptp(s);
    FxStartupService *startup = fx_port_core_startup(s);
#ifdef FX_CARD_PORT_INPUTS
    fx_z63_row_slider(hal, page, 0x7ff8u, 1, fx_z63_gate_safe_format(s, 0) != 0, 1);
#endif
    fx_z63_row_slider(hal, page, 0x7ff7u, 1, ptp && atomic_load(&ptp->enabled) != 0u,
                      master_on && fx_port_menu_ptp_active());
    fx_z63_row_slider(hal, page, Z63_ROW_DEV_MODE, 1, dev_on, master_on);
    fx_z63_row_slider(hal, page, 0x7ff5u, 1,
                      startup && (atomic_load(&startup->desired) & FX_STARTUP_AUTO) != 0u,
                      startup && fx_startup_enable_interactive(
                          fx_startup_service_shutting_down(startup), atomic_load(&startup->phase)));
}

/* A busy registry is not an empty page. Keep pagination until the next UI tick. */
static inline int fx_z63_collect_cat_slots(FxZ63FeatureState *fs, uint32_t place,
                                          FxZ63Menu2Slot **slots, uint32_t cap, uint32_t *count) {
    FxZ63Menu2State *m = &fs->menu2;
    if (!menu2_lock(m, 200u)) {
        atomic_store_explicit(&m->dirty, 1u, memory_order_release);
        return 0;
    }
    uint32_t n = place == FX_Z63_MENU_PLACE_OWN_PAGE
        ? fx_z63_menu2_own_slots_locked(m, m->own_page_owner, slots, cap)
        : fx_z63_menu2_collect_locked(m, place, slots, 0u, cap);
    if (place == FX_Z63_MENU_PLACE_CAT_SYSTEM)
        n = fx_z63_menu2_collect_locked(m, FX_Z63_MENU_PLACE_CAT_DEBUG, slots, n, cap);
    menu2_unlock(m);
    *count = n;
    return 1;
}

/* A retained OWN page is shared by all parents. Never carry another child's
 * text, links or actions into a new binding while either registry is busy. */
static inline int fx_z63_collect_page_rows(FxZ63FeatureState *fs, uint32_t place,
                                          FxZ63Menu2Slot **slots, uint32_t *count,
                                          FxZ63Menu3RenderRow *rows, uint32_t *n3) {
    FxZ63Menu2State *m = &fs->menu2;
    int ready = fx_z63_collect_cat_slots(fs, place, slots, Z63_MENU2_SLOTS, count);
    *n3 = 0u;
    if (place != FX_Z63_MENU_PLACE_OWN_PAGE) return ready;
    if (ready && m->own_parent_row && fx_z63_m3_proj_collect) {
        *n3 = fx_z63_m3_proj_collect(m->own_origin & 0xffffu, m->own_origin >> 16,
                                    m->own_parent_row, rows, 8u);
        if (*n3 == UINT32_MAX) {
            atomic_store_explicit(&m->dirty, 1u, memory_order_release);
            ready = 0;
        }
    }
    if (!ready) {
        if (m->bound_owner == m->own_page_owner && m->bound_origin == m->own_origin &&
            m->bound_parent_row == m->own_parent_row) return 0;
        *count = *n3 = 0u;
    }
    m->bound_owner = m->own_page_owner;
    m->bound_origin = m->own_origin;
    m->bound_parent_row = m->own_parent_row;
    return 1;
}

/* On a timeout build the correct row IDs from the clicked list, then retry
 * the marks. An unregistered handle has no fallback and cannot loop. */
static inline int fx_z63_read_list_meta(FxZ63Menu2State *m, uint32_t *total, uint32_t *sel) {
    if (fx_z63_m3_proj_list_meta && fx_z63_m3_proj_list_meta(m->list_m3_handle, total, sel)) {
        m->list_m3_count = *total;
        return 1;
    }
    if (*total == UINT32_MAX) {
        *total = m->list_m3_count;
        atomic_store_explicit(&m->dirty, 1u, memory_order_release);
    }
    return 0;
}

static inline void fx_z63_prepare_m2_slider(const FxPortHal *hal, FxNativePage *page,
                                            uint32_t row_id, const FxZ63Menu2Slot *sl,
                                            int visible, int master_on) {
    int show = visible && sl && sl->control == FX_Z63_MENU2_CONTROL_TOGGLE;
    int en = show && master_on && sl->in_use && sl->visible && sl->enabled;
    fx_z63_row_slider(hal, page, row_id, show, show && sl->value != 0u, en);
}

static inline uint32_t fx_z63_fill_system_entries(FxNativeEntry *entries, uint64_t stay,
                                                  uint32_t (*usb_cb)(void *),
                                                  uint32_t (*dev_cb)(void *),
                                                  uint32_t (*en_cb)(void *),
                                                  uint32_t (*mgr_cb)(void *),
                                                  uint32_t (*rst_cb)(void *),
                                                  uint32_t (*reset_cb)(void *),
                                                  uint32_t (*fmt_cb)(void *),
                                                  uint32_t (*clr_cb)(void *)) {
    uint32_t n = 0u;
#ifdef FX_CARD_PORT_INPUTS
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 23u, 0x7ff8u, 0u, 0u, (uintptr_t)fmt_cb, stay};
#else
    (void)fmt_cb; (void)clr_cb;
#endif
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 20u, 0x7ff7u, 0u, 0u, (uintptr_t)usb_cb, stay};
    entries[n++] = (FxNativeEntry){Z63_TEXT_DEV_MODE, Z63_ROW_DEV_MODE, 0u, 0u, (uintptr_t)dev_cb, stay};
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 12u, 0x7ff5u, 0u, 0u, (uintptr_t)en_cb, stay};
    entries[n++] = (FxNativeEntry){Z63_TEXT_STATUS, Z63_ROW_STATUS, 0u, 0u, (uintptr_t)fx_port_noop, stay};
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 11u, 0x7ff4u, 1u, 0u, (uintptr_t)mgr_cb, FX_NATIVE_MANAGER_PAGE_BASE};
#ifdef FX_CARD_PORT_INPUTS
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 2u, 0x7ffau, 0u, 1u, (uintptr_t)fx_port_noop, stay};
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 7u, 0x7ffbu, 0u, 0u, (uintptr_t)clr_cb, stay};
#endif
    entries[n++] = (FxNativeEntry){Z63_TEXT_RESTORE, Z63_ROW_RESTORE, 0u, 0u, (uintptr_t)rst_cb, stay};
    entries[n++] = (FxNativeEntry){FX_PORT_TEXT_BASE + 16u, 0x7ff9u, 0u, 0u, (uintptr_t)reset_cb, stay};
    entries[n++] = (FxNativeEntry){Z63_TEXT_ABOUT_ENTRY, Z63_ROW_ABOUT, 1u, 0u, (uintptr_t)fx_port_noop, Z63_PAGE_ABOUT};
    return n;
}

static inline void fx_z63_apply_cat_sliders(FxNativeMenu *menu, uint32_t cat_idx, uint32_t fixed) {
    for (uint32_t r = 0u; cat_idx == 3u && r < fixed; ++r) {
        uint32_t rid = menu->rows[r].word[6];
        if (rid == 0x7ff8u || rid == 0x7ff7u || rid == Z63_ROW_DEV_MODE || rid == 0x7ff5u)
            fx_z63_make_slider_row(&menu->rows[r], 0);
    }
    for (uint32_t r = fixed; r < FX_NATIVE_ROWS; ++r) fx_z63_make_slider_row(&menu->rows[r], 1);
}

static inline uint32_t plugin_update_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !fs->gate.master_on || !fs->menu2.catalog_count || fx_port_media_removed() ||
        fx_port_hal()->ui.current_page() != &fx_port_core_menu(s)->page) return 0u;
    uint32_t old = atomic_load(&fs->update_status);
    if (old != Z63_UPDATE_REQUEST && old != Z63_UPDATE_LOADING)
        (void)atomic_compare_exchange_strong(&fs->update_status, &old, Z63_UPDATE_REQUEST);
    return 1u;
}

static inline int fx_z63_sys_row_value(FxPortState *s, FxZ63FeatureState *fs,
                                       const FxNativePage *page, uint32_t row_id,
                                       int *enabled) {
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    if (row_id == Z63_ROW_STATUS) {
        uint32_t status = atomic_load(&fs->update_status);
        *enabled = page == &fx_port_core_menu(s)->page && master_on && fs->menu2.catalog_count &&
                   !fx_port_media_removed() && status != Z63_UPDATE_REQUEST && status != Z63_UPDATE_LOADING;
        return 1;
    }
    if (row_id == Z63_ROW_DEV_MODE) { *enabled = master_on; return 1; }
    if (row_id == 0x7ff7u) { *enabled = master_on && fx_port_menu_ptp_active(); return 1; }
    if (row_id == 0x7ff5u) {
        FxStartupService *st = fx_port_core_startup(s);
        *enabled = st && fx_startup_enable_interactive(
            fx_startup_service_shutting_down(st), atomic_load(&st->phase));
        return 1;
    }
#ifdef FX_CARD_PORT_INPUTS
    if (row_id == 0x7ff8u) { *enabled = 1; return 1; }
#endif
    return 0;
}

static inline void fx_z63_set_row_help(FxNativeRow *row, uint32_t help_tid) {
    if (!row) return;
    uint32_t h = (help_tid && help_tid != Z63_HELP_NONE) ? help_tid : Z63_HELP_NONE;
    row->word[1] = h;
    row->word[2] = (h != Z63_HELP_NONE) ? row->word[0] : Z63_HELP_NONE;
}

static inline void fx_z63_append_help_event(FxNativeEvent *ev, uint32_t terminal, uintptr_t cond) {
    if (!ev || !cond) return;
    uint32_t i = 0u;
    for (; i < FX_NATIVE_EVENTS; ++i) {
        uint32_t code = (uint32_t)(ev[i].event & 65535u);
        if (code == Z63_HELP_EVENT_ID) {
            ev[i] = (FxNativeEvent){Z63_HELP_EVENT_ID, (uintptr_t)fx_port_noop, cond, Z63_HELP_PAGE_ID};
            return;
        }
        if (code == terminal) break;
    }
    if (i >= FX_NATIVE_EVENTS || i + 1u >= FX_NATIVE_EVENTS) return;
    ev[i + 1u] = ev[i];
    ev[i] = (FxNativeEvent){Z63_HELP_EVENT_ID, (uintptr_t)fx_port_noop, cond, Z63_HELP_PAGE_ID};
}

static inline void fx_z63_refresh_help_icon(const FxPortHal *hal, FxNativePage *page) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (hal && hal->ui.visibility && hal->ui.visibility->current_page &&
        fx_z63_slider_ram(page, (uint32_t)sizeof(*page)) &&
        fx_z63_slider_ram((const void *)page->surface, 0x20u) &&
        ((void *(*)(void))hal->ui.visibility->current_page)() == page)
        ((void (*)(void *))(uintptr_t)Z63_C201_HELP_ICON_UPDATE_FN)(page);
#else
    (void)hal; (void)page;
#endif
}

static inline uint32_t fx_z63_row_help_text_id(FxZ63FeatureState *fs, uint32_t row_id) {
    if (row_id >= Z63_ROW_M2_BASE && row_id < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS) {
        uint32_t idx = row_id - Z63_ROW_M2_BASE;
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
        return (sl->in_use && (sl->help[0][0] || sl->help[1][0])) ? Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE + 1u : Z63_HELP_NONE;
    }
    static const struct { uint32_t rid, tid; } k_help[] = {
        {Z63_ROW_CAT_PHOTO, Z63_TEXT_HELP_BASE + 0u}, {Z63_ROW_CAT_VIDEO, Z63_TEXT_HELP_BASE + 1u},
        {Z63_ROW_CAT_ASSIST, Z63_TEXT_HELP_BASE + 2u}, {Z63_ROW_CAT_FOCUS, Z63_TEXT_HELP_BASE + 3u},
        {Z63_ROW_CAT_SYSTEM, Z63_TEXT_HELP_BASE + 4u}, {Z63_ROW_CAT_OTHER, Z63_TEXT_HELP_BASE + 5u},
        {Z63_ROW_ABOUT, Z63_TEXT_HELP_BASE + 6u}, {Z63_ROW_STATUS, Z63_TEXT_HELP_BUILTIN_BASE + 0u},
        {0x7ff4u, Z63_TEXT_HELP_BUILTIN_BASE + 1u}, {0x7ff5u, Z63_TEXT_HELP_BUILTIN_BASE + 2u},
        {Z63_ROW_DEV_MODE, Z63_TEXT_HELP_BUILTIN_BASE + 3u}, {0x7ff7u, Z63_TEXT_HELP_BUILTIN_BASE + 4u},
        {0x7ff8u, Z63_TEXT_HELP_BUILTIN_BASE + 5u}, {Z63_ROW_RESTORE, Z63_TEXT_HELP_BASE + 9u},
        {0x7ff9u, Z63_TEXT_HELP_BUILTIN_BASE + 7u}, {0x7ffau, Z63_TEXT_HELP_BASE + 8u},
        {0x7ffbu, Z63_TEXT_HELP_BUILTIN_BASE + 6u},
    };
    for (uint32_t i = 0u; i < sizeof(k_help) / sizeof(k_help[0]); ++i)
        if (k_help[i].rid == row_id) return k_help[i].tid;
    return Z63_HELP_NONE;
}

static inline void fx_z63_bind_menu_help(FxZ63FeatureState *fs, FxNativeMenu *menu, uintptr_t cond) {
    if (!fs || !menu) return;
    uint32_t term = fx_port_hal()->menu.nav_terminal;
    for (uint32_t i = 0u; i < menu->descriptor.count && i < FX_NATIVE_ROWS; ++i) {
        fx_z63_set_row_help(&menu->rows[i], fx_z63_row_help_text_id(fs, menu->rows[i].word[6]));
        fx_z63_append_help_event(menu->handlers[i], term, cond);
    }
}

#endif
