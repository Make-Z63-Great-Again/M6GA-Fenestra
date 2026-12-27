#ifndef FX_Z63_RELEASE_MODE_H
#define FX_Z63_RELEASE_MODE_H
#include "menu2_projection.h"
#include "fenestra_memory.h"

#define Z63_PAGE_RELEASE_MODE 0x8du

typedef struct FxZ63ReleaseStorage {
    FxNativePage page;
    FxNativeDescriptor desc;
    FxNativeRow rows[10];
    uintptr_t events[10];
    FxNativeEvent actions[FX_NATIVE_EVENTS];
} FxZ63ReleaseMenu;

static inline int release_actions_ok(const FxNativeEvent *a, const FxNativeEvent *b) {
    static const uint16_t nav[] = {0x2ab,0x2ac,0x2b0,0x2b1,0x2b2,0x2b3,0x2b8,0x2ca,
                                   0x2cb,0x2cc,0x2cd,0x2db,0x2ae,0x338,0x3f2};
    /* C30 and C60 share the navigation events. Only the three selection
     * callbacks differ. Do not inherit either action on any other event. */
    for (uint32_t i = 0; i < sizeof(nav) / sizeof(nav[0]); ++i) {
        if (a[i].event != nav[i] || b[i].event != nav[i]) return 0;
        if (i == 5 || i == 6 || i == 11) {
            if (!a[i].callback || !b[i].callback || a[i].callback == b[i].callback ||
                a[i].callback != a[5].callback || b[i].callback != b[5].callback) return 0;
        } else if (memcmp(&a[i], &b[i], sizeof(*a))) return 0;
    }
    for (uint32_t i = 0; i < sizeof(nav) / sizeof(nav[0]); ++i) {
        if (i != 5 && i != 6 && i != 11 &&
            (a[i].callback == a[5].callback || a[i].callback == b[5].callback)) return 0;
    }
    return 1;
}

static inline FxNativePage *fx_z63_release_project(FxZ63ReleaseMenu *out, const FxNativePage *stock,
                                     uint32_t title, uint32_t id, uintptr_t open, uint32_t next) {
    static const uint32_t ids[] = {0x2e11,0x2e12,0x2e13,0x2e14,0x2ece,0x2e15,0x2ea7,0x2ea8,0x2e16};
    static const uint32_t enter[] = {0x2b3,0x2b8,0x2cc,0x2db};
    enum { INSERT = 6, STOCK_ROWS = 9 };
    if (!out || !stock || stock == &out->page || !title || !id || !open || !next ||
        stock->identity != ((Z63_PAGE_RELEASE_MODE << 16) | 2u) ||
        fx_native_page_row_index(stock) >= STOCK_ROWS) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)stock->descriptor;
    if (!d || d == &out->desc || d->flags != 0x80001008u || !d->header ||
        d->count != STOCK_ROWS || !d->rows || !d->events) return 0;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    const uintptr_t *events = (const uintptr_t *)d->events;
    for (uint32_t i = 0; i < STOCK_ROWS; ++i)
        if (rows[i].word[6] != ids[i] || ids[i] == id || !events[i]) return 0;

    const FxNativeEvent *a = (const FxNativeEvent *)events[INSERT - 1];
    const FxNativeEvent *b = (const FxNativeEvent *)events[INSERT];
    if (!release_actions_ok(a, b) ||
        fx_native_menu_link(out->actions, a, 0x3f2u, enter, open, next) != FX_OK) return 0;
    for (uint32_t i = 0; i < STOCK_ROWS; ++i) {
        uint32_t dest = i + (i >= INSERT);
        out->rows[dest] = rows[i];
        out->events[dest] = events[i];
    }
    FxNativeRow *row = &out->rows[INSERT];
    *row = rows[INSERT - 1];
    row->word[0] = title;
    row->word[1] = title + 1u;
    row->word[2] = row->word[5] = 0xffffu;
    row->word[4] = (row->word[4] & ~0x221du) | 0x40u;
    row->word[6] = id;
    out->events[INSERT] = (uintptr_t)out->actions;
    out->desc = *d;
    out->desc.rows = (uintptr_t)out->rows;
    out->desc.events = (uintptr_t)out->events;
    out->desc.count = STOCK_ROWS + 1;
    out->page = *stock;
    out->page.descriptor = (uintptr_t)&out->desc;
    if (out->page.count == STOCK_ROWS) ++out->page.count;
    if ((uint16_t)stock->tail >= INSERT) ++out->page.tail;
    else if (fx_native_page_row_index(stock) >= INSERT) ++out->page.selected;
    return &out->page;
}

/* Both the page lookup and click validate the same live owner under menu2.lock. */
static inline uint32_t release_slot(FxZ63FeatureState *fs) {
    FxZ63Menu2Slot *page;
    if (!fx_z63_menu2_collect_locked(&fs->menu2, FX_Z63_MENU_PLACE_NATIVE_RELEASE, &page, 0u, 1u) ||
        !page->owner || !page->enabled) return Z63_MENU2_SLOTS;
    for (uint32_t i = 0; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *status = &fs->menu2.slots[i];
        if (status->in_use && status->visible && status->owner == page->owner &&
            status->token == page->token && status->generation == page->generation &&
            status->place == FX_Z63_MENU_PLACE_OWN_PAGE && status->control == FX_Z63_MENU2_CONTROL_STATUS &&
            !memcmp(status->id, "burstc40.mode", sizeof("burstc40.mode"))) return (uint32_t)(page - fs->menu2.slots);
    }
    return Z63_MENU2_SLOTS;
}

static inline int release_enabled(FxZ63FeatureState *fs, const FxNativePage *page,
                                  uint32_t slot, int *enabled) {
    if (!fs || !fs->release_storage || page != &fs->release_storage->page) return 0;
    *enabled = 0;
    if (!atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        *enabled = atomic_load(&fs->gate.master_on) && release_slot(fs) == slot;
        atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    }
    return 1;
}

static inline uint32_t release_status_action(void *unused) {
    (void)unused;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs || !fs->release_storage || fx_port_hal()->ui.current_page() != &fs->release_storage->page ||
        atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return 0u;
    uint32_t slot = release_slot(fs);
    uint32_t ok = slot < Z63_MENU2_SLOTS && fs->release_storage->rows[6].word[6] == Z63_ROW_M2_BASE + slot &&
                  fx_z63_dispatch_m2_locked(fs, &fs->release_storage->page, slot);
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    return ok;
}

static inline FxNativePage *project_release(FxZ63FeatureState *fs, uint32_t slot) {
    if (!fs->release_storage) fs->release_storage = fx_port_allocate(sizeof(*fs->release_storage));
    if (!fs->release_storage) return 0;
    if (fx_port_hal()->ui.current_page() == &fs->release_storage->page) return &fs->release_storage->page;
    return fx_z63_release_project(fs->release_storage, fx_port_stock_page(2u, Z63_PAGE_RELEASE_MODE),
            Z63_TEXT_M2_BASE + slot * Z63_TEXT_M2_STRIDE, Z63_ROW_M2_BASE + slot,
            (uintptr_t)release_status_action, Z63_PAGE_OWN);
}

#endif
