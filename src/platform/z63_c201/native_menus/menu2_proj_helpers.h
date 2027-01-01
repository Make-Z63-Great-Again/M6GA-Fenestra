#ifndef FENESTRA_Z63_MENU2_PROJ_HELPERS_H
#define FENESTRA_Z63_MENU2_PROJ_HELPERS_H

#include "../../../core_port_profiles.h"

/* Private helpers extracted from menu2_projection.c to keep SLOC/CC within
 * R-ARCH-06 ceilings. Zero mutable state (zero .bss). */

static inline Z63ProjectedPage *projected(FxZ63FeatureState *fs, int np) {
    if ((unsigned)np >= Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX) return 0;
    if (np < (int)Z63_NATIVE_PAGE_COUNT) return &fs->projection.fixed[np];
    Z63DynamicPage *d = fs->projection.dynamic[(unsigned)np - Z63_NATIVE_PAGE_COUNT];
    return d ? &d->projected : 0;
}

static inline int native_page_index(FxZ63FeatureState *fs, const FxNativePage *page) {
    if (!fs || !page) return -1;
    for (int i = 0; i < (int)(Z63_NATIVE_PAGE_COUNT + Z63_DYNAMIC_PAGE_MAX); ++i) {
        const Z63ProjectedPage *p = projected(fs, i);
        if (p && page == &p->page) return i;
    }
    return -1;
}

static inline uint32_t page_place(uint32_t id) {
    return FX_Z63_MENU_PLACE_NATIVE_PAGE(id & 65535u, id >> 16);
}

/* Keep the original rows paired with their event tables. Move the single
 * quality list after all other providers have finished projecting rows. */
static inline void place_video_quality(FxNativeRow *rows, uintptr_t *events, uint32_t *total,
                                       uint32_t quality_id) {
    uint32_t anchor = *total, from = *total;
    for (uint32_t i = 0; i < *total; ++i) {
        if (rows[i].word[6] == Z63_VN_ROW_NRAW_STOCK) anchor = i;
        if (rows[i].word[6] == quality_id) from = i;
    }
    if (from == *total) return;
    FxNativeRow quality = rows[from];
    uintptr_t handler = events[from];
    if (anchor >= from) {
        /* An incompatible parent must never turn this into an appended row. */
        --*total;
        memmove(rows + from, rows + from + 1u, (*total - from) * sizeof(*rows));
        memmove(events + from, events + from + 1u, (*total - from) * sizeof(*events));
        return;
    }
    uint32_t to = anchor + 1u;
    memmove(rows + to + 1u, rows + to, (from - to) * sizeof(*rows));
    memmove(events + to + 1u, events + to, (from - to) * sizeof(*events));
    rows[to] = quality;
    events[to] = handler;
}

/* Native quality badges use the alignment of the N-RAW value child. Source-2
 * text preparation has just forced its own alignment. Match the adjacent value
 * without changing its text source or retaining any original GUI pointers. */
static inline void align_h265_quality(const FxNativeTextProfile *tp, FxNativePage *page,
                                      void *row, uint32_t value_id) {
    if (!tp || page->identity != Z63_VN_IDENT_ROOT || !tp->row_lookup || !tp->value_lookup ||
        !tp->set_alignment || tp->value_bytes < 28u ||
        !fx_native_ram_contains(row, tp->row_bytes, 8u)) return;
    void *content = fx_native_page_rows(page);
    if (!fx_native_ram_contains(content, 0xd8u, 8u)) return;
    void *anchor = ((void *(*)(uint32_t, void *))tp->row_lookup)(Z63_VN_ROW_NRAW_STOCK, content);
    if (!fx_native_ram_contains(anchor, tp->row_bytes, 8u) || anchor == row) return;
    void *(*child)(void *, uint32_t) = (void *(*)(void *, uint32_t))tp->value_lookup;
    const uint32_t *from = child(anchor, tp->value_child);
    uint32_t *to = child(row, tp->value_child);
    if (!fx_native_ram_contains(from, tp->value_bytes, 8u) ||
        !fx_native_ram_contains(to, tp->value_bytes, 8u) ||
        to[2] != value_id || to[3] != 2u || from[6] > 3u || to[6] == from[6]) return;
    ((void (*)(void *, uint32_t))tp->set_alignment)(to, from[6]);
}

static inline int slot_belongs_to_page(FxZ63FeatureState *fs, int np, const FxZ63Menu2Slot *sl) {
    if (sl->place == page_place(projected(fs, np)->page.identity)) return 1;
    if (np >= (int)Z63_NATIVE_PAGE_COUNT) return 0;
    const Z63NativePageMap *map = &k_native_pages[np];
    if (sl->place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265)
        return map->page_id == Z63_VN_PAGE_ROOT && sl->list_labels && sl->list_total;
    return sl->place == map->place0 || (map->place1 && sl->place == map->place1);
}

static inline uint32_t collect_slots(FxZ63Menu2State *m, int np, uint32_t place, FxZ63Menu2Slot **slots) {
    if (np < 0) return fx_z63_menu2_collect_locked(m, place, slots, 0u, Z63_DYNAMIC_EXTRA_MAX);
    const Z63NativePageMap *map = &k_native_pages[np];
    uint32_t n = fx_z63_menu2_collect_locked(m, map->place0, slots, 0u, Z63_MENU2_SLOTS);
    if (map->page_id == Z63_VN_PAGE_ROOT)
        n = fx_z63_menu2_collect_locked(m, FX_Z63_MENU_PLACE_NATIVE_VIDEO_H265, slots, n, Z63_MENU2_SLOTS);
    if (map->place1) n = fx_z63_menu2_collect_locked(m, map->place1, slots, n, Z63_MENU2_SLOTS);
    return fx_z63_menu2_collect_locked(m, place, slots, n, Z63_MENU2_SLOTS);
}

static inline int nr_choice(const FxZ63Menu2Slot *sl) {
    return sl->gate_code == Z63_FEATURE_NLOG_NR && sl->place == FX_Z63_MENU_PLACE_NATIVE_VIDEO_TONE &&
           sl->control == FX_Z63_MENU2_CONTROL_CHOICE && sl->option_count == FX_Z63_NLOG_NR_COUNT;
}

static inline int pixel_row(FxZ63FeatureState *fs, uint32_t identity, uint32_t slot) {
    return identity == Z63_RETOUCH_ID && slot < fs->menu2.catalog_count && slot + 1u == fs->pixel_slot &&
           fx_z63_pixel_pending && fx_z63_pixel_request;
}

static inline int native_slot_matches(FxZ63FeatureState *fs, int np, uint32_t idx, FxZ63Menu2Slot *sl) {
    const Z63NativeBinding *b = &fs->projection.bindings[idx];
    if (!(b->pages & (1u << np)) || !sl->in_use || !sl->visible ||
        b->token != sl->token || memcmp(b->id, sl->id, sizeof(b->id))) return 0;
    if (nr_choice(sl) && (!fx_z63_nlog_nr_menu_level || !fx_z63_nlog_nr_apply ||
        !fx_z63_nlog_nr_menu_level(sl->owner, sl->generation, &sl->value))) return 0;
    return slot_belongs_to_page(fs, np, sl);
}

static inline uint32_t native_link(const FxZ63Menu2Slot *sl) {
    if (!sl->enabled) return 0u;
    if (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) return 1u;
    if (sl->control == FX_Z63_MENU2_CONTROL_LIST) return 2u;
    return 0u;
}

static inline int native_row_state(FxZ63FeatureState *fs, int np, uint32_t slot, int *enabled, uint32_t *link) {
    *enabled = 0; *link = 0u;
    if (slot >= Z63_MENU2_SLOTS || !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire)) return 0;
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
        return -1; /* Retry without hiding a valid row for one frame. */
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

static inline uint32_t pixel_click(FxZ63FeatureState *fs, const FxNativePage *cur, Z63DynamicPage *d) {
    int state = fx_z63_pixel_pending();
    if (!state || !d) return 0u;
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

static inline void pixel_filter_slots(FxZ63FeatureState *fs, uint32_t identity,
                                      FxZ63Menu2Slot **slots, uint32_t *add) {
    uint32_t owner = atomic_load(&fs->pixel_slot);
    if (!owner || !pixel_row(fs, identity, owner - 1u)) return;
    uint32_t kept = 0u;
    for (uint32_t i = 0u; i < *add; ++i)
        if (slots[i]->owner != owner || memcmp(slots[i]->id, "pxshift.retouch", sizeof("pxshift.retouch")))
            slots[kept++] = slots[i];
    if (fx_z63_pixel_pending() && kept < Z63_DYNAMIC_EXTRA_MAX) slots[kept++] = &fs->menu2.slots[owner - 1u];
    *add = kept;
}

/* A retained page can reopen between ticks. Its old intent must not follow it. */
static inline void pixel_leave(Z63DynamicPage *d) {
    if (atomic_exchange(&d->pixel_wait, 0u) && fx_z63_pixel_request) fx_z63_pixel_request(0);
}

static inline int pixel_idle_locked(FxPortState *s, FxZ63FeatureState *fs) {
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

static inline void pixel_resume(FxPortState *s, FxZ63FeatureState *fs) {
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

static inline void reflow_setup_rows(const FxPortHal *hal, FxNativePage *page, const Z63ProjectedPage *p) {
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

static inline int clip_dyn(int map_idx, uint32_t base_n, uint32_t cap, int m3_state,
                           uint32_t *add, uint32_t *m3_add) {
    if (map_idx < (int)Z63_NATIVE_PAGE_COUNT) return 1;
    if (base_n == cap && !m3_state) return 0;
    if (base_n + *add + *m3_add > cap) {
        if (*add > cap - base_n) *add = cap - base_n;
        if (*m3_add > cap - base_n - *add) *m3_add = cap - base_n - *add;
    }
    return 1;
}

static inline void record_parent_row(const FxNativePage *cur, uint32_t identity) {
    if (!cur || cur->identity == identity || !cur->descriptor || !fx_z63_menu3_set_parent_row) return;
    const FxNativeDescriptor *cd = (const FxNativeDescriptor *)cur->descriptor;
    uint32_t cidx = fx_native_page_row_index(cur);
    if (cd->rows && cidx < cd->count)
        fx_z63_menu3_set_parent_row(((const FxNativeRow *)cd->rows)[cidx].word[6]);
}

static inline void sync_tone_parent(const FxNativePage *page) {
    if (page && page->identity == Z63_VN_IDENT_TONE &&
        fx_z63_video_native_tone_parent && fx_z63_menu3_set_parent_row) {
        uint32_t par = fx_z63_video_native_tone_parent();
        if (par) fx_z63_menu3_set_parent_row(par);
    }
}

#endif
