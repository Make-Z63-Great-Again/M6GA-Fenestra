/* PIE-safe Monitor/View-Assist/Blacklevel native page projection and reusable
 * native-page row patch helpers for Nikon Z6III C2.01.
 * Ported cleanly from 57fe7261 menu_layout.c & menu.c without item51 coupling.
 * All raw firmware hex addresses reside in monitor_native_pages_addrs.h.
 * Zero .data.rel.ro: all state lives in zero-initialized .bss and runtime
 * callback/profile structs are constructed on the stack. */
#include "monitor_native_pages.h"
#include "../z63_features.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef FxNativePage *(*FxZ63PageOverrideFn)(void *owner, uint32_t page_id);

/* Defined by Worker 1 (native_page_override.c); weak for standalone compile. */
__attribute__((weak)) extern int fx_z63_menu_register_page_override(
    uint32_t page_id, FxZ63PageOverrideFn fn);
__attribute__((weak)) extern FxNativePage *fx_z63_page_original(
    uint32_t group, uint32_t id);

typedef struct {
    FxNativePage monitor_page;
    FxNativeDescriptor monitor_descriptor;
    FxNativeRow monitor_rows[FX_Z63_MONITOR_STOCK_ROWS];
    uintptr_t monitor_events[FX_Z63_MONITOR_STOCK_ROWS];
    FxNativeEvent va_row_handler[FX_Z63_MENU_HANDLER_EVENTS];
    FxNativeEvent bl_row_handler[FX_Z63_MONITOR_BL_EVENT_COUNT];
    const FxNativePage *stock_monitor_page;
    const FxNativeRow *stock_monitor_rows;
    const uintptr_t *stock_monitor_events;
    uint32_t row29_available;

    FxNativeMenu opt_menu;
    uint32_t opt_page_id;
    uint32_t opt_count;

    FxZ63MonitorNativeCallbacks cbs;
    void *last_owner;
    _Atomic uint32_t installed;
    _Atomic uint32_t feature_mask;
} FxZ63MonitorNativeState;

/* Pure zero-initialized .bss (no absolute pointer relocations). */
static FxZ63MonitorNativeState s_mon;

/* The stock cursor uses an unknown row's group as a header and cursor-cache index. */
int32_t fx_z63_monitor_group_lookup(const void *table, uint32_t count, uint32_t stride,
                                   uint32_t field, uint32_t width, const uint32_t *key,
                                   int32_t fallback) {
    typedef int32_t (*Lookup)(const void *, uint32_t, uint32_t, uint32_t, uint32_t,
                              const uint32_t *, int32_t);
    if (key && count == FX_Z63_MONITOR_STOCK_ROWS && width == sizeof(*key) &&
        *key - Z63_ROW_M2_BASE < Z63_MENU2_SLOTS) {
        const FxNativeRow *rows = (const FxNativeRow *)(uintptr_t)Z63_MNP_MONITOR_ROWS_ADDR;
        key = &rows[FX_Z63_MONITOR_STOCK_ROWS - 1u].word[6];
    }
    return ((Lookup)(uintptr_t)Z63_MNP_GROUP_LOOKUP)(table, count, stride, field, width, key, fallback);
}

static uint32_t mnp_noop(void *context) {
    (void)context;
    return 1u;
}

static uint32_t va_row_select(void *context) {
    (void)context;
    if (!atomic_load_explicit(&s_mon.installed, memory_order_acquire))
        return 0u;
    if (s_mon.cbs.on_va_open)
        return s_mon.cbs.on_va_open(s_mon.last_owner) ? 1u : 0u;
    return 1u;
}

static uint32_t bl_row_select(void *context) {
    (void)context;
    if (!atomic_load_explicit(&s_mon.installed, memory_order_acquire))
        return 0u;
    if (s_mon.cbs.on_bl_open)
        return s_mon.cbs.on_bl_open(s_mon.last_owner) ? 1u : 0u;
    return 1u;
}

static uint32_t opt_row_select(void *context) {
    (void)context;
    if (!atomic_load_explicit(&s_mon.installed, memory_order_acquire))
        return 0u;
    uint32_t idx = 0u;
    if (s_mon.cbs.current_page) {
        const FxNativePage *cur = s_mon.cbs.current_page();
        if (!cur)
            return 0u;
        idx = fx_native_page_row_index(cur);
    } else {
        idx = fx_native_page_row_index(&s_mon.opt_menu.page);
    }
    if (idx >= s_mon.opt_count)
        return 0u;
    int ok = 0;
    if (s_mon.opt_page_id == FX_Z63_VA_OPTION_PAGE_ID) {
        ok = s_mon.cbs.on_va_select ? s_mon.cbs.on_va_select(s_mon.last_owner, idx) : 0;
    } else if (s_mon.opt_page_id == FX_Z63_BL_OPTION_PAGE_ID) {
        ok = s_mon.cbs.on_bl_select ? s_mon.cbs.on_bl_select(s_mon.last_owner, idx) : 0;
    }
    if (ok && s_mon.cbs.refresh_page)
        s_mon.cbs.refresh_page(&s_mon.opt_menu.page);
    return ok ? 1u : 0u;
}

static int link_monitor_row29(uint64_t next_page) {
    if (!s_mon.row29_available || !s_mon.stock_monitor_rows ||
        !s_mon.stock_monitor_events ||
        s_mon.stock_monitor_rows[FX_Z63_MONITOR_BL_ROW].word[6] != FX_Z63_MONITOR_BL_ROW_ID)
        return 0;
    const FxNativeEvent *stock_ev =
        (const FxNativeEvent *)(uintptr_t)s_mon.stock_monitor_events[FX_Z63_MONITOR_BL_ROW];
    if (!stock_ev || stock_ev[FX_Z63_MONITOR_BL_EVENT_COUNT - 1u].event != Z63_MNP_EV_TERMINAL)
        return 0;
    const uint32_t select_events[4] = {
        Z63_MNP_EV_SELECT_0, Z63_MNP_EV_SELECT_1,
        Z63_MNP_EV_SELECT_2, Z63_MNP_EV_SELECT_3,
    };
    memcpy(s_mon.bl_row_handler, stock_ev, sizeof(s_mon.bl_row_handler));
    uint32_t rewrites = 0u;
    for (uint32_t i = 0u; i < FX_Z63_MONITOR_BL_EVENT_COUNT; ++i) {
        uint32_t ev = (uint32_t)s_mon.bl_row_handler[i].event & 0xffffu;
        for (uint32_t k = 0u; k < 4u; ++k) {
            if (ev == select_events[k]) {
                s_mon.bl_row_handler[i].callback = (uintptr_t)bl_row_select;
                s_mon.bl_row_handler[i].condition = 0u;
                s_mon.bl_row_handler[i].next = next_page;
                ++rewrites;
            }
        }
    }
    return rewrites == 4u &&
           s_mon.bl_row_handler[FX_Z63_MONITOR_BL_EVENT_COUNT - 1u].event == Z63_MNP_EV_TERMINAL;
}

static int build_option_menu(uint32_t page_id, const FxNativeRow *donor,
                             const FxZ63MonitorOptSpec *spec) {
    if (!donor || !spec || !spec->title_text || !spec->option_count ||
        spec->option_count > FX_Z63_MONITOR_OPT_MAX)
        return 0;
    if (spec->is_toggle && spec->option_count != 2u)
        return 0;
    const FxNativeEvent *nav_events = s_mon.cbs.nav_events;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (!nav_events)
        nav_events = (const FxNativeEvent *)(uintptr_t)Z63_MNP_NAV_EVENTS_ADDR;
#endif
    if (!nav_events)
        return 0;

    FxNativeEntry entries[FX_Z63_MONITOR_OPT_MAX];
    uint32_t row_base = spec->is_toggle ? Z63_MNP_TOGGLE_ROW_BASE : Z63_MNP_OPT_ROW_BASE;
    for (uint32_t i = 0u; i < spec->option_count; ++i) {
        if (!spec->option_texts[i])
            return 0;
        entries[i].text = spec->option_texts[i];
        entries[i].row = row_base + i;
        entries[i].submenu = 0u;
        entries[i].value = (spec->selected == i) ? 1u : 0u;
        entries[i].action = (uintptr_t)opt_row_select;
        entries[i].next = page_id;
    }

    uintptr_t noop = s_mon.cbs.noop_cb ? s_mon.cbs.noop_cb : (uintptr_t)mnp_noop;
    uintptr_t close_cb = s_mon.cbs.page_close_cb
        ? s_mon.cbs.page_close_cb : (uintptr_t)Z63_MNP_PAGE_CLOSE_CB;
    uintptr_t callbacks[5] = {noop, noop, close_cb, noop, noop};

    FxNativeMenuProfile profile;
    memset(&profile, 0, sizeof(profile));
    profile.page = &s_mon.monitor_page;
    profile.row = donor;
    profile.navigation = nav_events;
    profile.terminal = Z63_MNP_EV_TERMINAL;
    profile.back_event = Z63_MNP_EV_BACK;
    profile.select_events[0] = Z63_MNP_EV_SELECT_0;
    profile.select_events[1] = Z63_MNP_EV_SELECT_1;
    profile.select_events[2] = Z63_MNP_EV_SELECT_2;
    profile.select_events[3] = Z63_MNP_EV_SELECT_3;
    profile.stay = Z63_MNP_EV_STAY;
    profile.back = FX_Z63_MONITOR_PAGE_ID;

    memset(&s_mon.opt_menu, 0, sizeof(s_mon.opt_menu));
    if (fx_native_menu_build(&s_mon.opt_menu, &profile, page_id,
                             spec->title_text, entries, spec->option_count,
                             callbacks) != FX_OK)
        return 0;
    s_mon.opt_page_id = page_id;
    s_mon.opt_count = spec->option_count;
    if (spec->selected < spec->option_count) {
        s_mon.opt_menu.page.selected = (uint16_t)spec->selected;
        s_mon.opt_menu.page.tail = 0u;
    }
    return 1;
}

static int register_all(FxZ63PageOverrideFn fn) {
    if (!fx_z63_menu_register_page_override) return 0;
    int rc = fx_z63_menu_register_page_override(FX_Z63_MONITOR_PAGE_ID, fn);
    rc |= fx_z63_menu_register_page_override(FX_Z63_VA_OPTION_PAGE_ID, fn);
    rc |= fx_z63_menu_register_page_override(FX_Z63_BL_OPTION_PAGE_ID, fn);
    return rc == 0;
}

int fx_z63_monitor_native_init(const FxZ63MonitorNativeCallbacks *cbs) {
    fx_z63_monitor_native_stop();

    const FxNativePage *monitor = 0;
    const FxNativeDescriptor *desc = 0;
    const FxNativeRow *rows = 0;
    const uintptr_t *events = 0;
    uint32_t row29_ok = 0u;

#if defined(__aarch64__) && defined(FX_FREESTANDING)
    monitor = (const FxNativePage *)(uintptr_t)Z63_MNP_MONITOR_PAGE_ADDR;
    desc = (const FxNativeDescriptor *)(uintptr_t)Z63_MNP_MONITOR_DESC_ADDR;
    if (monitor->identity != Z63_MNP_MONITOR_IDENTITY ||
        monitor->descriptor != Z63_MNP_MONITOR_DESC_ADDR ||
        monitor->callbacks != Z63_MNP_MONITOR_CALLBACKS_ADDR ||
        desc->flags != Z63_MNP_MONITOR_DESC_FLAGS ||
        desc->header != Z63_MNP_MONITOR_HEADER_ADDR ||
        desc->rows != Z63_MNP_MONITOR_ROWS_ADDR ||
        desc->events != Z63_MNP_MONITOR_EVENTS_ADDR ||
        desc->count != FX_Z63_MONITOR_STOCK_ROWS)
        return 0;
    rows = (const FxNativeRow *)desc->rows;
    events = (const uintptr_t *)desc->events;
    if (rows[FX_Z63_MONITOR_VIEW_ASSIST_ROW].word[6] != FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID ||
        !events[FX_Z63_MONITOR_VIEW_ASSIST_ROW])
        return 0;
    const FxNativeEvent *row29_ev =
        (const FxNativeEvent *)(uintptr_t)Z63_MNP_MONITOR_ROW29_EVENTS;
    if (rows[FX_Z63_MONITOR_BL_ROW].word[6] == FX_Z63_MONITOR_BL_ROW_ID &&
        events[FX_Z63_MONITOR_BL_ROW] == (uintptr_t)row29_ev &&
        row29_ev[FX_Z63_MONITOR_BL_EVENT_COUNT - 1u].event == Z63_MNP_EV_TERMINAL)
        row29_ok = 1u;
#else
    if (!fx_z63_page_original)
        return 0;
    monitor = fx_z63_page_original(2u, FX_Z63_MONITOR_PAGE_ID);
    if (!monitor || monitor->identity != Z63_MNP_MONITOR_IDENTITY || !monitor->descriptor)
        return 0;
    desc = (const FxNativeDescriptor *)monitor->descriptor;
    rows = (const FxNativeRow *)desc->rows;
    events = (const uintptr_t *)desc->events;
    if (!rows || !events || desc->count != FX_Z63_MONITOR_STOCK_ROWS ||
        rows[FX_Z63_MONITOR_VIEW_ASSIST_ROW].word[6] != FX_Z63_MONITOR_VIEW_ASSIST_ROW_ID ||
        !events[FX_Z63_MONITOR_VIEW_ASSIST_ROW])
        return 0;
    if (rows[FX_Z63_MONITOR_BL_ROW].word[6] == FX_Z63_MONITOR_BL_ROW_ID &&
        events[FX_Z63_MONITOR_BL_ROW]) {
        const FxNativeEvent *row29_ev =
            (const FxNativeEvent *)(uintptr_t)events[FX_Z63_MONITOR_BL_ROW];
        if (row29_ev[FX_Z63_MONITOR_BL_EVENT_COUNT - 1u].event == Z63_MNP_EV_TERMINAL)
            row29_ok = 1u;
    }
#endif

    s_mon.monitor_page = *monitor;
    s_mon.monitor_descriptor = *desc;
    memcpy(s_mon.monitor_rows, rows, sizeof(s_mon.monitor_rows));
    memcpy(s_mon.monitor_events, events, sizeof(s_mon.monitor_events));
    s_mon.monitor_descriptor.rows = (uintptr_t)s_mon.monitor_rows;
    s_mon.monitor_descriptor.events = (uintptr_t)s_mon.monitor_events;
    s_mon.monitor_page.descriptor = (uintptr_t)&s_mon.monitor_descriptor;
    s_mon.stock_monitor_page = monitor;
    s_mon.stock_monitor_rows = rows;
    s_mon.stock_monitor_events = events;
    s_mon.row29_available = row29_ok;
    if (cbs)
        s_mon.cbs = *cbs;
    atomic_store_explicit(&s_mon.feature_mask, 0u, memory_order_release);
    atomic_store_explicit(&s_mon.installed, 1u, memory_order_release);
    if (!register_all(fx_z63_monitor_native_project)) {
        fx_z63_monitor_native_stop();
        return 0;
    }
    return 1;
}

void fx_z63_monitor_native_set_callbacks(const FxZ63MonitorNativeCallbacks *cbs) {
    if (cbs)
        s_mon.cbs = *cbs;
    else
        memset(&s_mon.cbs, 0, sizeof(s_mon.cbs));
}

int fx_z63_monitor_native_sync(void *owner) {
    if (!atomic_load_explicit(&s_mon.installed, memory_order_acquire) ||
        !s_mon.stock_monitor_rows || !s_mon.stock_monitor_events)
        return 0;
    s_mon.last_owner = owner;
    int master_ok = s_mon.cbs.master_allowed ? s_mon.cbs.master_allowed(owner) : 0;
    int enable_va = master_ok && s_mon.cbs.va_enabled && s_mon.cbs.va_enabled(owner);
    int enable_bl = master_ok && s_mon.row29_available &&
                    s_mon.cbs.bl_enabled && s_mon.cbs.bl_enabled(owner);

    FxZ63MonitorOptSpec va_spec;
    uint64_t va_next = FX_Z63_VA_OPTION_PAGE_ID;
    if (enable_va && s_mon.cbs.get_va_options) {
        memset(&va_spec, 0, sizeof(va_spec));
        if (s_mon.cbs.get_va_options(owner, &va_spec) && va_spec.subpage_override)
            va_next = va_spec.subpage_override;
    }

    FxZ63MonitorLayout va_layout;
    va_layout.row = FX_Z63_MONITOR_VIEW_ASSIST_ROW;
    va_layout.terminal = Z63_MNP_EV_TERMINAL;
    va_layout.page = va_next;
    va_layout.action = (uintptr_t)va_row_select;
    va_layout.enabled = enable_va;
    if (fx_z63_monitor_layout(s_mon.monitor_events, s_mon.va_row_handler,
                              s_mon.stock_monitor_events, &va_layout) != FX_OK)
        return 0;

    uint32_t bl_active = 0u;
    if (enable_bl) {
        FxZ63MonitorOptSpec bl_spec;
        memset(&bl_spec, 0, sizeof(bl_spec));
        uint64_t bl_next = FX_Z63_BL_OPTION_PAGE_ID;
        if (s_mon.cbs.get_bl_options && s_mon.cbs.get_bl_options(owner, &bl_spec) &&
            bl_spec.subpage_override)
            bl_next = bl_spec.subpage_override;
        if (link_monitor_row29(bl_next)) {
            FxNativeRow *extra_row = &s_mon.monitor_rows[FX_Z63_MONITOR_BL_ROW];
            *extra_row = s_mon.stock_monitor_rows[FX_Z63_MONITOR_BL_ROW];
            if (bl_spec.row_text) {
                extra_row->word[0] = bl_spec.row_text;
                extra_row->word[2] = 0xffffu;
                extra_row->word[4] = (extra_row->word[4] & ~UINT32_C(0x221d)) | UINT32_C(0x40);
                extra_row->word[5] = 0xffffu;
            }
            extra_row->word[6] = FX_Z63_MONITOR_BL_ROW_ID;
            s_mon.monitor_events[FX_Z63_MONITOR_BL_ROW] = (uintptr_t)s_mon.bl_row_handler;
            bl_active = 1u;
        }
    }
    if (!bl_active) {
        s_mon.monitor_rows[FX_Z63_MONITOR_BL_ROW] =
            s_mon.stock_monitor_rows[FX_Z63_MONITOR_BL_ROW];
        s_mon.monitor_events[FX_Z63_MONITOR_BL_ROW] =
            s_mon.stock_monitor_events[FX_Z63_MONITOR_BL_ROW];
    }

    s_mon.monitor_descriptor.rows = (uintptr_t)s_mon.monitor_rows;
    s_mon.monitor_descriptor.events = (uintptr_t)s_mon.monitor_events;
    s_mon.monitor_descriptor.count = FX_Z63_MONITOR_STOCK_ROWS;
    s_mon.monitor_page.descriptor = (uintptr_t)&s_mon.monitor_descriptor;
    uint32_t mask = (enable_va ? FX_Z63_MONITOR_MASK_VA : 0u) |
                    (bl_active ? FX_Z63_MONITOR_MASK_BL : 0u);
    atomic_store_explicit(&s_mon.feature_mask, mask, memory_order_release);
    return 1;
}

void fx_z63_monitor_native_stop(void) {
    if (atomic_exchange_explicit(&s_mon.installed, 0u, memory_order_acq_rel))
        register_all(0);
    atomic_store_explicit(&s_mon.feature_mask, 0u, memory_order_release);
    memset(&s_mon.cbs, 0, sizeof(s_mon.cbs));
    s_mon.last_owner = 0;
    s_mon.stock_monitor_page = 0;
    s_mon.stock_monitor_rows = 0;
    s_mon.stock_monitor_events = 0;
    s_mon.row29_available = 0u;
    s_mon.opt_page_id = 0u;
    s_mon.opt_count = 0u;
}

int fx_z63_monitor_native_installed(void) {
    return atomic_load_explicit(&s_mon.installed, memory_order_acquire) != 0u;
}

uint32_t fx_z63_monitor_native_feature_mask(void) {
    return atomic_load_explicit(&s_mon.feature_mask, memory_order_acquire);
}

int fx_z63_monitor_page_active(uint64_t window) {
    if (!window || !atomic_load_explicit(&s_mon.installed, memory_order_acquire))
        return 0;
    if (!s_mon.cbs.master_allowed || !s_mon.cbs.master_allowed(s_mon.last_owner))
        return 0;
    return *(const uintptr_t *)((const uint8_t *)(uintptr_t)window +
                                Z63_MNP_WINDOW_DESC_OFFSET) ==
           (uintptr_t)&s_mon.monitor_descriptor;
}

FxNativePage *fx_z63_monitor_native_project(void *owner, uint32_t page_id) {
    int is_custom = (page_id == FX_Z63_VA_OPTION_PAGE_ID ||
                     page_id == FX_Z63_BL_OPTION_PAGE_ID);
    if (!atomic_load_explicit(&s_mon.installed, memory_order_acquire))
        return is_custom ? 0 : (fx_z63_page_original ? fx_z63_page_original(2u, page_id) : 0);

    (void)fx_z63_monitor_native_sync(owner);
    uint32_t mask = atomic_load_explicit(&s_mon.feature_mask, memory_order_acquire);

    if (page_id == FX_Z63_MONITOR_PAGE_ID) {
        if (mask != 0u)
            return &s_mon.monitor_page;
        return fx_z63_page_original ? fx_z63_page_original(2u, page_id) : 0;
    }

    if (page_id == FX_Z63_VA_OPTION_PAGE_ID) {
        if (!(mask & FX_Z63_MONITOR_MASK_VA) || !s_mon.cbs.get_va_options)
            return 0;
        FxZ63MonitorOptSpec spec;
        memset(&spec, 0, sizeof(spec));
        if (!s_mon.cbs.get_va_options(owner, &spec))
            return 0;
        if (!build_option_menu(FX_Z63_VA_OPTION_PAGE_ID,
                               &s_mon.monitor_rows[FX_Z63_MONITOR_VIEW_ASSIST_ROW],
                               &spec))
            return 0;
        return &s_mon.opt_menu.page;
    }

    if (page_id == FX_Z63_BL_OPTION_PAGE_ID) {
        if (!(mask & FX_Z63_MONITOR_MASK_BL) || !s_mon.cbs.get_bl_options)
            return 0;
        FxZ63MonitorOptSpec spec;
        memset(&spec, 0, sizeof(spec));
        if (!s_mon.cbs.get_bl_options(owner, &spec))
            return 0;
        if (!build_option_menu(FX_Z63_BL_OPTION_PAGE_ID,
                               &s_mon.monitor_rows[FX_Z63_MONITOR_BL_ROW],
                               &spec))
            return 0;
        return &s_mon.opt_menu.page;
    }

    return fx_z63_page_original ? fx_z63_page_original(2u, page_id) : 0;
}
