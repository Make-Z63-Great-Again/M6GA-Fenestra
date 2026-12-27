#include "menu2_projection.h"
#include "menu3_projection.h"
#include "menu3_registry.h"
#include "../module_services/port_abi/port_nlog_nr.h"
#include "native_page_override.h"
#include "photo_sdr_slot.h"
#include "video_native_pages_addrs.h"
#include "monitor_native_pages_addrs.h"
#include "ai_native_pages_addrs.h"
#include "fenestra_memory.h"

#define Z63_SOUND_PAGE_ID 0x2efu
#define Z63_DYNAMIC_EXTRA_MAX 8u

typedef struct {
    uint32_t page_id, place0, place1;
    uint16_t pool_off, pool_cap;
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
    {FX_PORT_SETUP_ID,              FX_Z63_MENU_PLACE_NATIVE_SETUP,          0u,                            320u, Z63_SETUP_ROW_CAP},
};

static Z63ProjectedPage *projected(FxZ63FeatureState *fs, int np) {
    if ((unsigned)np >= Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX) return 0;
    if (np < (int)Z63_NATIVE_PAGE_COUNT) return &fs->projection.fixed[np];
    Z63DynamicPage *d = fs->projection.dynamic[(unsigned)np - Z63_NATIVE_PAGE_COUNT];
    return d ? &d->projected : 0;
}

static int native_page_index(FxZ63FeatureState *fs, const FxNativePage *page) {
    if (!fs || !page) return -1;
    for (int i = 0; i < (int)(Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX); ++i) {
        const Z63ProjectedPage *p = projected(fs, i);
        if (p && page == &p->page) return i;
    }
    return -1;
}
static uint32_t page_place(uint32_t id) { return FX_Z63_MENU_PLACE_NATIVE_PAGE(id & 65535u, id >> 16); }
static int native_map_index(uint32_t id) {
    for (int i = 0; i < (int)Z63_NATIVE_PAGE_COUNT; ++i) if (k_native_pages[i].page_id == id) return i;
    return -1;
}

/* The intermediate Core link has no module services. */
#pragma weak fx_z63_pixel_pending
#pragma weak fx_z63_pixel_request
#pragma weak fx_z63_nlog_nr_menu_level
#pragma weak fx_z63_nlog_nr_apply
#pragma weak fx_z63_menu3_lookup_subpage
#pragma weak fx_z63_menu3_has_child_for_row
#pragma weak fx_z63_menu3_set_parent_row
#pragma weak fx_z63_m3_proj_collect
#pragma weak fx_z63_m3_proj_splice_rows
#pragma weak fx_z63_m3_proj_link
#pragma weak fx_z63_m3_proj_is_row
#pragma weak fx_z63_m3_proj_is_mutex_row
#pragma weak fx_z63_m3_proj_apply_mutex_marks
#pragma weak fx_z63_m3_proj_has_stock_decor
#pragma weak fx_z63_m3_proj_take_dirty
#pragma weak fx_z63_m3_proj_enabled
#pragma weak fx_z63_m3_proj_action
#pragma weak fx_z63_m3_proj_notify_page
#pragma weak fx_z63_m3_proj_has_content
#pragma weak fx_z63_m3_proj_apply_stock_state

static int nr_choice(const FxZ63Menu2Slot *sl) {
    return sl->gate_code == Z63_FEATURE_NLOG_NR && sl->place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE &&
           sl->control == FX_Z63_MENU2_CONTROL_CHOICE && sl->option_count == FX_Z63_NLOG_NR_COUNT;
}

static int slot_belongs_to_page(FxZ63FeatureState *fs, int np, const FxZ63Menu2Slot *sl) {
    if (sl->place == page_place(projected(fs, np)->page.identity)) return 1;
    if (np >= (int)Z63_NATIVE_PAGE_COUNT) return 0;
    const Z63NativePageMap *map = &k_native_pages[np];
    return sl->place == map->place0 || (map->place1 && sl->place == map->place1);
}

static int native_slot_matches(FxZ63FeatureState *fs, int np, uint32_t idx, FxZ63Menu2Slot *sl) {
    const Z63NativeBinding *b = &fs->projection.bindings[idx];
    if (!(b->pages & (1u << np)) || !sl->in_use || !sl->visible ||
        b->token != sl->token || memcmp(b->id, sl->id, sizeof(b->id))) return 0;
    if (nr_choice(sl) && (!fx_z63_nlog_nr_menu_level || !fx_z63_nlog_nr_apply ||
        !fx_z63_nlog_nr_menu_level(sl->owner, sl->generation, &sl->value))) return 0;
    return slot_belongs_to_page(fs, np, sl);
}

static int pixel_row(FxZ63FeatureState *fs, uint32_t identity, uint32_t slot) {
    return identity == Z63_RETOUCH_ID && slot < fs->menu2.catalog_count && slot + 1u == fs->pixel_slot &&
           fx_z63_pixel_pending && fx_z63_pixel_request;
}

static int pixel_idle_locked(FxPortState *s, FxZ63FeatureState *fs) {
    FxZ63Menu2State *m = &fs->menu2;
    uint32_t id = fs->pixel_slot;
    if (!id || id > m->catalog_count || id > s->capacity || !s->owners || fs->projection.pending_open ||
        !s->menu_attached || fx_port_media_removed() ||
        fx_startup_service_shutting_down(fx_port_core_startup(s))) return 0;
    const FxPlatformOwner *owner = atomic_load(&s->owners[id - 1u]);
    if (!owner || owner->owner != id || owner->phase != FX_OWNER_RUNNING || owner->binding_lock) return 0;
    uint32_t slot = z63_pixel_list(fs);
    if (slot == Z63_MENU2_SLOTS || !m->slots[slot].list_labels || m->slots[slot].value != Z63_PIXEL_IDLE_ACK)
        return 0;
    /* Nikon can retain list_parent, widgets and the descriptor after Back. */
    const FxPortHal *hal = fx_port_hal();
    const FxNativePage *cur = hal && hal->ui.current_page ? hal->ui.current_page() : 0;
    if (!cur || cur == &fs->list_menu.page || cur == &fs->own_menu.page || cur->identity == Z63_RETOUCH_ID ||
        cur->previous == (uintptr_t)&fs->list_menu.page) return 0;
    uint32_t page = cur->identity >> 16;
    if (!page || (page >= FX_PORT_FENESTRA_ID && page < FX_NATIVE_EXTENSION_PAGE_LIMIT)) return 0;
    for (uint32_t i = m->catalog_count; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &m->slots[i];
        if (sl->in_use && sl->owner == id && (sl->generation != owner->generation || sl->event_count)) return 0;
    }
    for (unsigned i = 0; i < Z63_DYNAMIC_PAGE_MAX; ++i) {
        const Z63DynamicPage *d = fs->projection.dynamic[i];
        if (d && (d->pixel_wait || (d->projected.page.identity == Z63_RETOUCH_ID &&
                                    cur->previous == (uintptr_t)&d->projected.page))) return 0;
    }
    return hal->ui.current_page() == cur;
}

int fx_z63_pixel_idle(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return 0;
    int idle = pixel_idle_locked(s, fs);
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    return idle;
}

static uint32_t pixel_click(FxZ63FeatureState *fs, const FxNativePage *cur, int np) {
    int state = fx_z63_pixel_pending();
    if (!state || np < (int)Z63_NATIVE_PAGE_COUNT) return 0u;
    Z63DynamicPage *d = fs->projection.dynamic[(unsigned)np - Z63_NATIVE_PAGE_COUNT];
    uint32_t slot = z63_pixel_list(fs);
    if (state == 2 && slot < Z63_MENU2_SLOTS) {
        d->pixel_wait = 0u;
        return fx_z63_dispatch_m2_locked(fs, cur, slot);
    }
    if (state == 1 || state == 3) {
        fx_z63_pixel_request(1);
        d->pixel_wait = 100u; /* Bound the wait for asynchronous LIST registration. */
    }
    return 0u; /* Veto navigation until the list is published. */
}

static uint32_t native_m2_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 0u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    int np = native_page_index(fs, cur);
    if (np < 0) return 0u;
    uint32_t idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || !d->rows || idx >= d->count) return 0u;
    const FxNativeRow *row = &((const FxNativeRow *)d->rows)[idx];
    if (fx_z63_m3_proj_is_row && fx_z63_m3_proj_is_row(row->word[6])) {
        uint32_t ok = fx_z63_m3_proj_action ? (uint32_t)fx_z63_m3_proj_action(row->word[6]) : 0u;
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release); return ok;
    }
    uint32_t slot = row->word[6] - Z63_ROW_M2_BASE;
    int pixel = pixel_row(fs, cur->identity, slot);
    if (slot >= Z63_MENU2_SLOTS || row->word[0] != Z63_TEXT_M2_BASE + slot * Z63_TEXT_M2_STRIDE + (pixel ? Z63_PIXEL_TITLE : 0u))
        return 0u;
    /* Validate and enqueue under one lock so unregister cannot redirect a click. */
    if (idx < projected(fs, np)->base_count ||
        atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return 0u;
    FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
    uint32_t result = 0u;
    if (pixel) result = pixel_click(fs, cur, np);
    else if (native_slot_matches(fs, np, slot, sl)) {
        if (nr_choice(sl))
            result = sl->enabled && fx_z63_nlog_nr_apply((sl->value + 1u) % FX_Z63_NLOG_NR_COUNT) == 0;
        else result = fx_z63_dispatch_m2_locked(fs, cur, slot);
    }
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    return result;
}

static uint32_t native_link(const FxZ63Menu2Slot *sl) {
    if (!sl->enabled) return 0u;
    if (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) return 1u;
    if (sl->control == FX_Z63_MENU2_CONTROL_LIST) return 2u;
    return 0u;
}

static int native_row_state(FxZ63FeatureState *fs, int np, uint32_t slot, int *enabled, uint32_t *link) {
    *enabled = 0; *link = 0u;
    if (slot >= Z63_MENU2_SLOTS || !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire)) return 0;
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
        return 0;
    }
    FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
    if (pixel_row(fs, projected(fs, np)->page.identity, slot)) {
        int state = fx_z63_pixel_pending();
        *enabled = state == 1 || state == 3 || (state == 2 && z63_pixel_list(fs) < Z63_MENU2_SLOTS);
        *link = *enabled ? 2u : 0u;
        atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
        return state != 0;
    }
    int visible = native_slot_matches(fs, np, slot, sl);
    if (visible) {
        *enabled = sl->enabled && sl->control != FX_Z63_MENU2_CONTROL_STATUS;
        *link = native_link(sl);
    }
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    return visible;
}

int fx_z63_projection_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                              uint32_t row_id, int *enabled) {
    if (fx_z63_m3_proj_enabled && fx_z63_m3_proj_enabled(row_id, enabled)) return 1;
    uint32_t slot = row_id - Z63_ROW_M2_BASE, link;
    if (slot >= Z63_MENU2_SLOTS) return 0;
    int np = native_page_index(fs, page);
    if (np < 0) return 0;
    (void)native_row_state(fs, np, slot, enabled, &link);
    return 1;
}

static void reflow_setup_rows(const FxPortHal *hal, FxNativePage *page, const Z63ProjectedPage *p) {
    const FxNativeLayoutProfile *lay = hal->ui.layout;
    if (!lay || !lay->count_rows || !lay->repair_selection || !lay->place_rows ||
        !lay->resize_canvas || !lay->scrollbar) return;
    uint32_t count = ((uint32_t (*)(void *, uint32_t))lay->count_rows)(page, UINT32_C(0x50002));
    if (!count || count > p->descriptor.count || count == page->count) return;
    page->count = (uint16_t)count;
    ((void (*)(void *))lay->repair_selection)(page);
    ((void (*)(void *))lay->place_rows)(page);
    ((void (*)(void *))lay->resize_canvas)(page);
    if (lay->prepare_viewport) ((void (*)(void *))lay->prepare_viewport)(page);
    ((void (*)(void *))lay->scrollbar)(page);
}

/* The common page refresh also resets stock disabled states and check marks. */
static void prepare_extra_rows(FxZ63FeatureState *fs, FxNativePage *page, int np, int move_cursor) {
    const FxPortHal *hal = fx_port_hal();
    const Z63ProjectedPage *p = projected(fs, np);
    const FxNativeDescriptor *d = &p->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    uintptr_t *events = (uintptr_t *)d->events;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t row = rows[i].word[6], link = 0u;
        int is_m3 = fx_z63_m3_proj_is_row && fx_z63_m3_proj_is_row(row);
        int is_m2 = row >= Z63_ROW_M2_BASE && row < Z63_ROW_M2_BASE + Z63_MENU2_SLOTS;
        if (!is_m3 && !is_m2) continue;
        int enabled = 0, visible = 0;
        if (is_m3) {
            visible = fx_z63_m3_proj_enabled ? fx_z63_m3_proj_enabled(row, &enabled) : 0;
            link = (visible && enabled && fx_z63_m3_proj_link) ? fx_z63_m3_proj_link(row) : 0u;
        } else visible = native_row_state(fs, np, row - Z63_ROW_M2_BASE, &enabled, &link);
        if (!is_m3 || !fx_z63_m3_proj_is_mutex_row || !fx_z63_m3_proj_is_mutex_row(row))
            events[i] = (uintptr_t)fs->projection.handlers[link];
        (void)fx_native_row_visibility(hal->ui.visibility, page, row, visible);
        (void)fx_native_row_arrow(hal->ui.visibility, page, row, link != 0u);
        if (fx_native_text_prepare(hal->ui.text, page, row, rows[i].word[0], 0u, enabled, 0) != FX_OK) continue;
        void *w = FX_PORT_FN(FX_PORT_GUI_FIND_ROW, void *(*)(uint32_t, void *))(row, fx_native_page_rows(page));
        if (w) FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(w, 1u);
    }
    if (fx_z63_m3_proj_apply_mutex_marks)
        fx_z63_m3_proj_apply_mutex_marks(page, page->identity & 0xffffu, page->identity >> 16, move_cursor);
    if (fx_z63_m3_proj_apply_stock_state)
        fx_z63_m3_proj_apply_stock_state(page, page->identity & 0xffffu, page->identity >> 16);
    if (page->identity == ((FX_PORT_SETUP_ID << 16) | 2u)) reflow_setup_rows(hal, page, p);
}

static void rebind_projected_rows_locked(FxZ63FeatureState *fs, Z63ProjectedPage *p, int np);

/* A retained page can reopen between ticks. Its old intent must not follow it. */
static void pixel_leave(Z63DynamicPage *d) {
    if (atomic_exchange(&d->pixel_wait, 0u) && fx_z63_pixel_request) fx_z63_pixel_request(0);
}

static void pixel_resume(FxPortState *s, FxZ63FeatureState *fs) {
    for (unsigned i = 0; i < Z63_DYNAMIC_PAGE_MAX; ++i) {
        Z63DynamicPage *d = fs->projection.dynamic[i];
        if (!d || !atomic_load(&d->pixel_wait)) continue;
        void *mutex = (void *)(uintptr_t)FX_PORT_GUI_MUTEX;
        FX_PORT_FN(FX_PORT_GUI_LOCK_FN, void (*)(void *))(mutex);
        FxNativePage *page = &d->projected.page;
        if (fx_port_hal()->ui.current_page() != page || page->identity != Z63_RETOUCH_ID ||
            !atomic_load(&s->menu_attached) || fx_startup_service_shutting_down(fx_port_core_startup(s))) {
            pixel_leave(d);
        } else if (d->pixel_wait && !atomic_exchange(&fs->menu2.lock, 1u)) {
            int state = fx_z63_pixel_pending ? fx_z63_pixel_pending() : 0;
            uint32_t slot = z63_pixel_list(fs);
            int open = state == 2 && slot < Z63_MENU2_SLOTS && fx_z63_dispatch_m2_locked(fs, page, slot);
            if (!state) pixel_leave(d);
            else if (state != 2) d->pixel_wait = 0u;
            else if (!open && (fs->pixel_ticket & 3u) == PX_STARTED && !--d->pixel_wait) {
                fs->pixel_timeout = 1u;
                fs->menu2.dirty = 1u;
            }
            atomic_store(&fs->menu2.lock, 0u);
            if (open) {
                FX_PORT_FN(FX_PORT_MENU_NAVIGATE_GROUP, uint64_t (*)(uint32_t, uint32_t))(2u, Z63_PAGE_LIST);
                d->pixel_wait = 0u;
            }
        }
        FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
    }
}

static uint64_t native_open(FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    int np = native_page_index(fs, page);
    if (np < 0) return 0u;
    if (np >= (int)Z63_NATIVE_PAGE_COUNT) pixel_leave(fs->projection.dynamic[(unsigned)np - Z63_NATIVE_PAGE_COUNT]);
    const FxPortHal *hal = fx_port_hal();
    Z63ProjectedPage *p = projected(fs, np);
    if (!atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        rebind_projected_rows_locked(fs, p, np);
        atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    }
    uint64_t result = ((uint64_t (*)(FxNativePage *))p->original_open)(page);
    if (fx_z63_m3_proj_notify_page)
        fx_z63_m3_proj_notify_page(page->identity & 0xffffu, page->identity >> 16, 1);
    if (hal->ui.current_page() == page) {
        atomic_store_explicit(&fs->projection.pending_open, 0u, memory_order_release);
        prepare_extra_rows(fs, page, np, 1);
    } else {
        uint32_t g = page->identity & 0xffffu, pid = page->identity >> 16;
        if (fx_z63_m3_proj_apply_mutex_marks) fx_z63_m3_proj_apply_mutex_marks(page, g, pid, 1);
        int need_delay = p->descriptor.count > p->base_count || page->identity == ((FX_PORT_SETUP_ID << 16) | 2u) ||
                         (fx_z63_m3_proj_has_stock_decor && fx_z63_m3_proj_has_stock_decor(page, g, pid));
        fs->projection.pending_ticks = need_delay ? 30u : 0u;
        if (need_delay) atomic_store_explicit(&fs->projection.pending_open, (uintptr_t)page, memory_order_release);
        else if ((FxNativePage *)atomic_load_explicit(&fs->projection.pending_open, memory_order_acquire) == page)
            atomic_store_explicit(&fs->projection.pending_open, 0u, memory_order_release);
    }
    return result;
}

void fx_z63_flush_pending_open(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return;
    if (atomic_load(&fs->pixel_slot)) pixel_resume(s, fs);
    FxNativePage *page = (FxNativePage *)atomic_load_explicit(&fs->projection.pending_open, memory_order_acquire);
    if (!page) return;
    const FxPortHal *hal = fx_port_hal();
    void *mutex = (void *)(uintptr_t)FX_PORT_GUI_MUTEX;
    FX_PORT_FN(FX_PORT_GUI_LOCK_FN, void (*)(void *))(mutex);
    int matched = hal->ui.current_page() == page;
    int np = matched ? native_page_index(fs, page) : -1;
    if (matched && np >= 0 && atomic_load_explicit(&s->menu_attached, memory_order_acquire) &&
        !fx_startup_service_shutting_down(fx_port_core_startup(s))) {
        atomic_store_explicit(&fs->projection.pending_open, 0u, memory_order_release);
        fs->projection.pending_ticks = 0u;
        prepare_extra_rows(fs, page, np, 0);
        if (fx_native_menu_draw(&hal->ui.menu_draw, page) == FX_OK)
            FX_PORT_FN(FX_PORT_GUI_COMPOSITOR_SUBMIT, void (*)(void *, uint32_t, uint32_t))(
                (void *)(uintptr_t)FX_PORT_GUI_COMPOSITOR_CTX, 3u, 7u);
    } else if (matched || !fs->projection.pending_ticks || --fs->projection.pending_ticks == 0u) {
        atomic_store_explicit(&fs->projection.pending_open, 0u, memory_order_release);
    }
    FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
}

void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    int np = native_page_index(fs, page);
    if (np < 0 && !fx_z63_photo_sdr_target(page)) return;
    const FxPortHal *hal = fx_port_hal();
    void *mutex = (void *)(uintptr_t)FX_PORT_GUI_MUTEX;
    FX_PORT_FN(FX_PORT_GUI_LOCK_FN, void (*)(void *))(mutex);
    if (hal->ui.current_page() == page && atomic_load_explicit(&s->menu_attached, memory_order_acquire) &&
        !fx_startup_service_shutting_down(fx_port_core_startup(s))) {
        if (np >= 0) {
            Z63ProjectedPage *p = projected(fs, np);
            if (p && p->descriptor.count == p->base_count && p->original_refresh) (void)((uint64_t (*)(FxNativePage *))p->original_refresh)(page);
            prepare_extra_rows(fs, page, np, 0);
        }
        if (fx_z63_photo_sdr_target(page) && fx_z63_photo_sdr_refresh) fx_z63_photo_sdr_refresh(page);
        if (fx_native_menu_draw(&hal->ui.menu_draw, page) == FX_OK)
            FX_PORT_FN(FX_PORT_GUI_COMPOSITOR_SUBMIT, void (*)(void *, uint32_t, uint32_t))(
                (void *)(uintptr_t)FX_PORT_GUI_COMPOSITOR_CTX, 3u, 7u);
    }
    FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
}

/* The Port navigation table is shared by all projections. */
static int native_links(FxZ63FeatureState *fs, const FxNativeMenuProfile *profile) {
    if (fs->projection.linked) return 1;
    const uint64_t next[] = {profile->stay, Z63_PAGE_OWN, Z63_PAGE_LIST};
    for (uint32_t i = 0u; i < 3u; ++i)
        if (fx_native_menu_link(fs->projection.handlers[i], profile->navigation,
                                profile->terminal, profile->select_events,
                                (uintptr_t)native_m2_action, next[i]) != FX_OK) return 0;
    for (uint32_t i = 0u; i < FX_NATIVE_EVENTS; ++i) {
        const FxNativeEvent *ev = &fs->projection.handlers[0][i];
        if ((ev->event & 65535u) == profile->terminal) break;
        if (ev->callback != (uintptr_t)native_m2_action) continue;
        /* Only a condition can veto navigation when the click failed to bind a child. */
        for (uint32_t link = 1u; link <= 2u; ++link) {
            FxNativeEvent *child = &fs->projection.handlers[link][i];
            child->condition = ev->callback;
            child->callback = (uintptr_t)fx_port_noop;
        }
        fs->projection.linked = 1u;
    }
    return fs->projection.linked;
}

/* Only recycle a retired page after the GUI has dropped its widgets. */
static int dynamic_index(FxZ63FeatureState *fs, uint32_t identity, const FxNativePage *current) {
    int count = 0;
    while (count < (int)Z63_DYNAMIC_PAGE_MAX) {
        const Z63DynamicPage *d = fs->projection.dynamic[count];
        if (!d) break;
        if (d->projected.page.identity == identity) return count;
        ++count;
    }
    for (int i = 0; i < count; ++i) {
        const FxNativePage *page = &fs->projection.dynamic[i]->projected.page;
        if (page == current || page->surface || page->content) continue;
        FxZ63Menu2Slot *slot;
        if (!fx_z63_menu2_collect_locked(&fs->menu2, page_place(page->identity), &slot, 0u, 1u)) return i;
    }
    return count < (int)Z63_DYNAMIC_PAGE_MAX ? count : -1;
}

static uint64_t native_refresh(FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    int np = native_page_index(fs, page);
    if (np < 0) return 0u;
    Z63ProjectedPage *p = projected(fs, np);
    uint64_t result = p->original_refresh ? ((uint64_t (*)(FxNativePage *))p->original_refresh)(page) : 0u;
    if (fx_z63_m3_proj_apply_stock_state) fx_z63_m3_proj_apply_stock_state(page, page->identity & 0xffffu, page->identity >> 16);
    if (p->descriptor.count == p->base_count) {
        if ((FxNativePage *)atomic_load_explicit(&fs->projection.pending_open, memory_order_acquire) == page) atomic_store_explicit(&fs->projection.pending_open, 0u, memory_order_release);
        if (fx_z63_m3_proj_take_dirty) (void)fx_z63_m3_proj_take_dirty();
    }
    return result;
}

static void bind_callbacks(Z63ProjectedPage *p, const FxNativePage *base) {
    FxNativePage *page = &p->page; const uintptr_t *cb = (const uintptr_t *)base->callbacks;
    if (!cb || !cb[0]) { page->callbacks = base->callbacks; return; }
    /* A service can install its own callback table on the returned page. */
    if (page->callbacks && page->callbacks != base->callbacks && page->callbacks != (uintptr_t)p->callbacks) return;
    p->original_open = cb[0]; p->original_refresh = cb[4]; memcpy(p->callbacks, cb, sizeof(p->callbacks));
    p->callbacks[0] = (uintptr_t)native_open;
    if (cb[4]) p->callbacks[4] = (uintptr_t)native_refresh;
    page->callbacks = (uintptr_t)p->callbacks;
}

static uint32_t collect_slots(FxZ63Menu2State *m, int np, uint32_t place, FxZ63Menu2Slot **slots) {
    if (np < 0) return fx_z63_menu2_collect_locked(m, place, slots, 0u, Z63_DYNAMIC_EXTRA_MAX);
    const Z63NativePageMap *map = &k_native_pages[np];
    uint32_t n = fx_z63_menu2_collect_locked(m, map->place0, slots, 0u, Z63_MENU2_SLOTS);
    if (map->place1) n = fx_z63_menu2_collect_locked(m, map->place1, slots, n, Z63_MENU2_SLOTS);
    return fx_z63_menu2_collect_locked(m, place, slots, n, Z63_MENU2_SLOTS);
}

static int projection_storage(FxZ63MenuProjection *proj, int np, uint32_t count, FxNativeRow **rows, uintptr_t **events) {
    if (np >= (int)Z63_NATIVE_PAGE_COUNT) {
        unsigned i = (unsigned)np - Z63_NATIVE_PAGE_COUNT;
        Z63DynamicPage *d = proj->dynamic[i];
        if (!d) {
            if (!(d = fx_port_allocate(sizeof(*d)))) return 0;
            memset(&d->projected, 0, sizeof(d->projected));
            atomic_init(&d->pixel_wait, 0u);
            d->pixel_labels = 0;
            proj->dynamic[i] = d;
        }
        *rows = d->rows; *events = d->events; return 1;
    }
    const Z63NativePageMap *map = &k_native_pages[np];
    if (map->pool_off + map->pool_cap > Z63_NATIVE_ROW_POOL) return 0;
    if (count <= map->pool_cap) { *rows = proj->rows + map->pool_off; *events = proj->events + map->pool_off; return 1; }
    uint32_t cap = map->pool_cap + Z63_MENU2_SLOTS;
    if (!proj->overflow[np] && !(proj->overflow[np] = fx_port_allocate(cap * (sizeof(**events) + sizeof(**rows))))) return 0;
    *events = proj->overflow[np]; *rows = (FxNativeRow *)(*events + cap); return 1;
}

static void bind_slot(Z63NativeBinding *b, const FxZ63Menu2Slot *sl, int np) {
    if (b->token != sl->token || memcmp(b->id, sl->id, sizeof(sl->id))) {
        b->token = sl->token; memcpy(b->id, sl->id, sizeof(sl->id)); b->pages = 0u;
    }
    b->pages |= 1u << np;
}

static void rebind_projected_rows_locked(FxZ63FeatureState *fs, Z63ProjectedPage *p, int np) {
    const FxNativeDescriptor *d = &p->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    uintptr_t *events = (uintptr_t *)d->events;
    if (!rows || !events) return;
    for (uint32_t i = p->base_count; i < d->count; ++i) {
        uint32_t idx = rows[i].word[6] - Z63_ROW_M2_BASE;
        if (idx >= Z63_MENU2_SLOTS) continue;
        if (pixel_row(fs, p->page.identity, idx)) {
            events[i] = (uintptr_t)fs->projection.handlers[2];
            continue;
        }
        FxZ63Menu2Slot *sl = &fs->menu2.slots[idx];
        Z63NativeBinding *b = &fs->projection.bindings[idx];
        if (!sl->in_use || !sl->visible || memcmp(b->id, sl->id, sizeof(b->id)) || !slot_belongs_to_page(fs, np, sl)) continue;
        bind_slot(b, sl, np); events[i] = (uintptr_t)fs->projection.handlers[native_link(sl)];
    }
}

static FxNativePage *reuse_projected_page(FxZ63FeatureState *fs, Z63ProjectedPage *p,
                                          int np, const FxNativePage *current) {
    if (!p || (current != &p->page && !p->page.surface && !p->page.content)) return 0;
    if (current != &p->page) rebind_projected_rows_locked(fs, p, np);
    return &p->page;
}

static void fill_projected_rows(FxZ63FeatureState *fs, int map_idx, uint32_t group, uint32_t id,
                                FxZ63Menu2Slot **slots, uint32_t add, uint32_t base_n,
                                uint32_t cap, FxNativeRow *dst_rows, uintptr_t *dst_events,
                                Z63ProjectedPage *p, const FxNativePage *base,
                                const FxNativeDescriptor *bd, const FxNativeMenuProfile *profile,
                                uint32_t identity, int setup, int preserve_base) {
    if (setup && dst_rows[0].word[0] == FX_PORT_TEXT_BASE) dst_rows[0].word[4] &= ~UINT32_C(0x80);
    FxNativeRow tmpl = fs->donor_row.word[6] ? fs->donor_row : dst_rows[0];
    tmpl.word[7] = dst_rows[0].word[7];
    for (uint32_t i = 0u; i < add; ++i) {
        FxZ63Menu2Slot *sl = slots[i]; uint32_t idx = (uint32_t)(sl - fs->menu2.slots), pos = base_n + i, link = native_link(sl);
        int pixel = pixel_row(fs, identity, idx);
        if (pixel) link = 2u; /* The condition vetoes navigation during loading. */
        else bind_slot(&fs->projection.bindings[idx], sl, map_idx);
        FxNativeRow r = tmpl;
        r.word[0] = Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE; r.word[1] = (sl->help[0][0] || sl->help[1][0]) ? r.word[0] + 1u : 0u;
        if (pixel) { r.word[0] += Z63_PIXEL_TITLE; r.word[1] = r.word[0] + 1u; }
        r.word[2] = 65535u; r.word[4] = (r.word[4] & ~0xc1u) | (link ? 0x40u : 0u); r.word[6] = Z63_ROW_M2_BASE + idx;
        dst_rows[pos] = r; dst_events[pos] = (uintptr_t)fs->projection.handlers[link];
    }
    uint32_t total = base_n + add;
    uintptr_t h3[3] = {(uintptr_t)fs->projection.handlers[0], (uintptr_t)fs->projection.handlers[1], (uintptr_t)fs->projection.handlers[2]};
    if (fx_z63_m3_proj_splice_rows)
        (void)fx_z63_m3_proj_splice_rows(group, id, &tmpl, dst_rows, dst_events, &total, cap, profile, h3, preserve_base);
    p->base_count = (uint16_t)base_n;
    if (p->page.identity != identity) p->page = *base;
    bind_callbacks(p, base); p->descriptor = *bd;
    p->descriptor.rows = (uintptr_t)dst_rows; p->descriptor.events = (uintptr_t)dst_events;
    p->descriptor.count = (uint16_t)total; p->page.descriptor = (uintptr_t)&p->descriptor;
}

static int clip_dyn(int map_idx, uint32_t base_n, uint32_t cap, int m3_state, uint32_t *add, uint32_t *m3_add) {
    if (map_idx < (int)Z63_NATIVE_PAGE_COUNT) return 1;
    if (base_n == cap && !m3_state) return 0;
    if (base_n + *add + *m3_add > cap) { if (*add > cap - base_n) *add = cap - base_n; if (*m3_add > cap - base_n - *add) *m3_add = cap - base_n - *add; }
    return 1;
}

static void record_parent_row(const FxNativePage *cur, uint32_t identity) {
    if (!cur || cur->identity == identity || !cur->descriptor || !fx_z63_menu3_set_parent_row) return;
    const FxNativeDescriptor *cd = (const FxNativeDescriptor *)cur->descriptor;
    uint32_t cidx = fx_native_page_row_index(cur);
    if (cd->rows && cidx < cd->count)
        fx_z63_menu3_set_parent_row(((const FxNativeRow *)cd->rows)[cidx].word[6]);
}

static FxNativePage *build_native_projected_page(FxPortState *s, FxZ63FeatureState *fs,
                                                 uint32_t group, uint32_t id, FxNativePage *ov) {
    int setup = group == 2u && id == FX_PORT_SETUP_ID, map_idx = group == 2u ? native_map_index(id) : -1;
    uint32_t identity = (id << 16) | group;
    const FxNativePage *current = fx_port_hal()->ui.current_page();
    if (!ov) record_parent_row(current, identity);
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t add = collect_slots(&fs->menu2, map_idx, page_place(identity), slots);
    uint32_t owner = atomic_load(&fs->pixel_slot);
    if (owner && pixel_row(fs, identity, owner - 1u)) {
        uint32_t kept = 0u;
        for (uint32_t i = 0; i < add; ++i)
            if (slots[i]->owner != owner || memcmp(slots[i]->id, "pxshift.retouch", sizeof("pxshift.retouch")))
                slots[kept++] = slots[i];
        add = kept;
        if (fx_z63_pixel_pending() && add < Z63_DYNAMIC_EXTRA_MAX) slots[add++] = &fs->menu2.slots[owner - 1u];
    }
    FxZ63Menu3RenderRow m3_probe[12];
    /* The GUI stack supplies the parent at open. Keep links across parent changes. */
    uint32_t m3_add = fx_z63_m3_proj_collect ? fx_z63_m3_proj_collect(group, id, 0u, m3_probe, 12u) : 0u;
    int m3_state = fx_z63_m3_proj_has_content && fx_z63_m3_proj_has_content(group, id);
    if (!add && !m3_add && !m3_state) return ov;
    uint32_t cap = Z63_DYNAMIC_ROW_CAP;
    if (map_idx < 0) { int i = dynamic_index(fs, identity, current); if (i < 0) return ov; map_idx = (int)Z63_NATIVE_PAGE_COUNT + i; }
    else cap = k_native_pages[map_idx].pool_cap;
    Z63ProjectedPage *p = projected(fs, map_idx);
    FxNativePage *reused = reuse_projected_page(fs, p, map_idx, current);
    if (reused) return reused;
    FxNativePage *base = ov ? ov : fx_port_stock_page(group, id);
    if (!base || (p && base == &p->page) || base->identity != identity || (!setup && !base->descriptor) || base->surface || base->content) return ov;
    const FxNativeDescriptor *bd = setup ? &s->setup : (const FxNativeDescriptor *)base->descriptor;
    const FxNativeRow *rows = setup ? s->rows : (const FxNativeRow *)bd->rows;
    const uintptr_t *events = setup ? s->events : (const uintptr_t *)bd->events;
    uint32_t base_n = bd->count;
    if (!rows || !events || !base_n || base_n > cap || (setup && base_n > FX_PORT_SETUP_STOCK_ROW_COUNT + 2u)) return ov;
    if (!clip_dyn(map_idx, base_n, cap, m3_state, &add, &m3_add)) return ov;
    uint32_t storage_cap = map_idx < (int)Z63_NATIVE_PAGE_COUNT
        ? (base_n + add + m3_add <= cap ? cap : base_n + add + m3_add) : cap;
    FxNativeMenuProfile profile = fx_port_make_menu_profile(s, base, &fs->donor_row, id);
    FxNativeRow *dst_rows; uintptr_t *dst_events;
    if (!native_links(fs, &profile) || !projection_storage(&fs->projection, map_idx, storage_cap, &dst_rows, &dst_events)) return ov;
    p = projected(fs, map_idx);
    memcpy(dst_rows, rows, base_n * sizeof(FxNativeRow)); memcpy(dst_events, events, base_n * sizeof(uintptr_t));
    fill_projected_rows(fs, map_idx, group, id, slots, add, base_n, storage_cap, dst_rows, dst_events, p, base, bd, &profile, identity, setup, ov != 0);
    return &p->page;
}

int fx_z63_bind_tone_lut_own_page(FxZ63FeatureState *fs, const FxNativePage *cur) {
    if (!fs || !cur || cur->identity != Z63_VN_IDENT_TONE) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    uint32_t row = fx_native_page_row_index(cur);
    if (!d || !d->events || row >= d->count) return 0;
    const FxNativeEvent *ev = (const FxNativeEvent *)((const uintptr_t *)d->events)[row];
    if (!ev) return 0;
    uint32_t term = fx_port_hal()->menu.nav_terminal;
    int linked = 0;
    for (uint32_t i = 0u; i < Z63_VN_EVENT_COUNT && (ev[i].event & 65535u) != term; ++i)
        if (((ev[i].event & 65535u) == Z63_VN_EV_RIGHT_0 || (ev[i].event & 65535u) == Z63_VN_EV_RIGHT_1) && ev[i].next == Z63_PAGE_OWN)
            { linked = 1; break; }
    if (!linked) return 0;
    uint32_t row_id = ((const FxNativeRow *)d->rows)[row].word[6], tk = 0u, th = 0u;
    if (row_id >= Z63_ROW_M2_BASE) return 0;
    uint64_t tok = 0u;
    fs->menu2.own_origin = cur->identity;
    fs->menu2.own_parent_row = row_id;
    if (fx_z63_menu3_set_parent_row) fx_z63_menu3_set_parent_row(row_id);
    fs->menu2.own_page_owner = 0u; fs->menu2.own_title_id = 0u;
    int has_sub = fx_z63_menu3_lookup_subpage && fx_z63_menu3_lookup_subpage(cur->identity & 0xffffu, cur->identity >> 16, row_id, &tk, &th, &tok);
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (!sl->in_use || sl->control != FX_Z63_MENU2_CONTROL_SUBPAGE) continue;
        if (has_sub ? sl->token == tok : !memcmp(sl->id, "videocol.lut", 13u)) {
            fs->menu2.own_page_owner = sl->owner;
            fs->menu2.own_title_id = Z63_TEXT_M2_BASE + i * Z63_TEXT_M2_STRIDE;
            return 1;
        }
    }
    if (fx_z63_menu3_has_child_for_row && fx_z63_menu3_has_child_for_row(cur->identity & 0xffffu, cur->identity >> 16, row_id))
        fs->menu2.own_title_id = Z63_TEXT_VN_BASE + 2u;
    return 1;
}

FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t group, uint32_t id) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !group || group > 15u || !id || id > 65535u) return 0;
    FxNativePage *ov = group == 2u && id != FX_PORT_SETUP_ID
        ? fx_z63_menu_lookup_page_override(s, group, id) : 0;
    if ((group == 2u && id == Z63_PNP_PAGE_SDR_ID) || ((group != 2u || id != FX_PORT_SETUP_ID) &&
        !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire))) return ov;
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return ov;
    FxNativePage *result = build_native_projected_page(s, fs, group, id, ov);
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    return result;
}
