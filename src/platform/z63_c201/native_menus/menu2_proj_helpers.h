#ifndef FENESTRA_Z63_MENU2_PROJ_HELPERS_H
#define FENESTRA_Z63_MENU2_PROJ_HELPERS_H

/* Private helpers extracted from menu2_projection.c to keep SLOC/CC within
 * R-ARCH-06 ceilings. Zero mutable state (zero .bss). */

#define Z63_DYNAMIC_ROW_CAP 64u
#define Z63_DYNAMIC_EXTRA_MAX 8u

typedef struct Z63DynamicPage {
    Z63ProjectedPage projected;
    _Atomic uint32_t pixel_wait;
    uintptr_t events[Z63_DYNAMIC_ROW_CAP];
    FxNativeRow rows[Z63_DYNAMIC_ROW_CAP];
} Z63DynamicPage;

static inline int pixel_row(FxZ63FeatureState *fs, uint32_t identity, uint32_t slot) {
    return identity == Z63_RETOUCH_ID && slot < fs->menu2.catalog_count && slot + 1u == fs->pixel_slot &&
           fx_z63_pixel_pending && fx_z63_pixel_request;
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
            else if (open || state != 2) d->pixel_wait = 0u;
            else if ((fs->pixel_ticket & 3u) == PX_STARTED && !--d->pixel_wait) {
                fs->pixel_timeout = 1u;
                fs->menu2.dirty = 1u;
            }
            atomic_store(&fs->menu2.lock, 0u);
            if (open) FX_PORT_FN(FX_PORT_MENU_NAVIGATE_GROUP, uint64_t (*)(uint32_t, uint32_t))(2u, Z63_PAGE_LIST);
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

#endif
