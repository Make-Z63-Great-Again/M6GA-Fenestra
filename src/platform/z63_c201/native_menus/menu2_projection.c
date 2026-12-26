#include "menu2_projection.h"
#include "native_page_override.h"
#include "photo_native_pages_addrs.h"
#include "video_native_pages_addrs.h"
#include "monitor_native_pages_addrs.h"
#include "ai_native_pages_addrs.h"
#include "fenestra_memory.h"

#define Z63_SOUND_PAGE_ID 0x2efu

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
    {FX_PORT_SETUP_ID,              FX_Z63_MENU_PLACE_NATIVE_SETUP,          0u,                            320u, Z63_SETUP_ROW_CAP},
};

static int native_page_index(const FxZ63FeatureState *fs, const FxNativePage *page) {
    if (!fs || !page) return -1;
    for (int i = 0; i < (int)Z63_NATIVE_PAGE_COUNT; ++i)
        if (page == &fs->projection.pages[i]) return i;
    return -1;
}

static int native_map_index(uint32_t page_id) {
    for (int i = 0; i < (int)Z63_NATIVE_PAGE_COUNT; ++i)
        if (k_native_pages[i].page_id == page_id) return i;
    return -1;
}

static int native_slot_matches(const FxZ63FeatureState *fs, int np, uint32_t idx, const FxZ63Menu2Slot *sl) {
    const Z63NativeBinding *b = &fs->projection.bindings[idx];
    const Z63NativePageMap *map = &k_native_pages[np];
    return (b->pages & (1u << np)) && sl->in_use && sl->visible &&
           (sl->place == map->place0 || (map->place1 && sl->place == map->place1)) &&
           b->token == sl->token && !memcmp(b->id, sl->id, sizeof(b->id));
}

static uint32_t native_m2_action(void *p) {
    (void)p;
    FxPortState *s = fx_port_state();
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs) return 1u;
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    int np = native_page_index(fs, cur);
    if (np < 0) return 1u;
    uint32_t idx = fx_native_page_row_index(cur);
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    if (!d || !d->rows || idx >= d->count) return 1u;
    const FxNativeRow *row = &((const FxNativeRow *)d->rows)[idx];
    uint32_t slot = row->word[6] - Z63_ROW_M2_BASE;
    if (slot >= Z63_MENU2_SLOTS || row->word[0] != Z63_TEXT_M2_BASE + slot * Z63_TEXT_M2_STRIDE)
        return 1u;
    int enabled = 0;
    if (idx < fs->projection.base_count[np] ||
        !fx_z63_projection_enabled(fs, cur, row->word[6], &enabled) || !enabled) return 0u;
    return fx_z63_dispatch_m2_slot(s, fs, cur, slot);
}

static uint32_t native_link(const FxZ63Menu2Slot *sl) {
    if (!sl->enabled) return 0u;
    if (sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE) return 1u;
    if (sl->control == FX_Z63_MENU2_CONTROL_LIST) return 2u;
    return 0u;
}

static int native_row_state(FxZ63FeatureState *fs, int np, uint32_t slot, int *enabled, uint32_t *link) {
    *enabled = 0;
    *link = 0u;
    if (slot >= Z63_MENU2_SLOTS || !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire)) return 0;
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) {
        atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
        return 0;
    }
    const FxZ63Menu2Slot *sl = &fs->menu2.slots[slot];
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
    uint32_t slot = row_id - Z63_ROW_M2_BASE, link;
    if (slot >= Z63_MENU2_SLOTS) return 0;
    int np = native_page_index(fs, page);
    if (np < 0) return 0;
    (void)native_row_state(fs, np, slot, enabled, &link);
    return 1;
}

/* The common page refresh also resets stock disabled states and check marks. */
static void prepare_extra_rows(FxZ63FeatureState *fs, FxNativePage *page, int np) {
    const FxPortHal *hal = fx_port_hal();
    const FxNativeDescriptor *d = &fs->projection.descriptors[np];
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    uintptr_t *events = (uintptr_t *)d->events;
    for (uint32_t i = fs->projection.base_count[np]; i < d->count; ++i) {
        uint32_t row = rows[i].word[6], link;
        int enabled;
        int visible = native_row_state(fs, np, row - Z63_ROW_M2_BASE, &enabled, &link);
        events[i] = (uintptr_t)fs->projection.handlers[link];
        (void)fx_native_row_visibility(hal->ui.visibility, page, row, visible);
        (void)fx_native_row_arrow(hal->ui.visibility, page, row, link != 0u);
        if (fx_native_text_prepare(hal->ui.text, page, row, rows[i].word[0], 0u, enabled, 0) != FX_OK)
            continue;
        void *widget = FX_PORT_FN(FX_PORT_GUI_FIND_ROW, void *(*)(uint32_t, void *))(row, fx_native_page_rows(page));
        if (widget) FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(widget, 1u);
    }
}

static uint64_t native_open(FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    int np = native_page_index(fs, page);
    if (np < 0) return 0u;
    uint64_t result = ((uint64_t (*)(FxNativePage *))fs->projection.original_open[np])(page);
    if (fx_port_hal()->ui.current_page() == page) prepare_extra_rows(fs, page, np);
    return result;
}

void fx_z63_refresh_projection(FxPortState *s, FxNativePage *page) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    int np = native_page_index(fs, page);
    if (np < 0) return;
    const FxPortHal *hal = fx_port_hal();
    void *mutex = (void *)(uintptr_t)FX_PORT_GUI_MUTEX;
    FX_PORT_FN(FX_PORT_GUI_LOCK_FN, void (*)(void *))(mutex);
    if (hal->ui.current_page() == page && atomic_load_explicit(&s->menu_attached, memory_order_acquire) &&
        !fx_startup_service_shutting_down(fx_port_core_startup(s))) {
        prepare_extra_rows(fs, page, np);
        if (fx_native_menu_draw(&hal->ui.menu_draw, page) == FX_OK)
            FX_PORT_FN(FX_PORT_GUI_COMPOSITOR_SUBMIT, void (*)(void *, uint32_t, uint32_t))(
                (void *)(uintptr_t)FX_PORT_GUI_COMPOSITOR_CTX, 3u, 7u);
    }
    FX_PORT_FN(FX_PORT_GUI_UNLOCK_FN, void (*)(void *))(mutex);
}

/* The compact navigation table is common to every group-2 page. */
static int native_links(FxZ63FeatureState *fs, const FxNativeMenuProfile *profile) {
    if (fs->projection.linked) return 1;
    const uint64_t next[] = {profile->stay, Z63_PAGE_OWN, Z63_PAGE_LIST};
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (fx_native_menu_link(fs->projection.handlers[i], profile->navigation,
                                profile->terminal, profile->select_events,
                                (uintptr_t)native_m2_action, next[i]) != FX_OK) return 0;
    }
    for (uint32_t i = 0u; i < FX_NATIVE_EVENTS; ++i) {
        const FxNativeEvent *ev = &fs->projection.handlers[0][i];
        if ((ev->event & 65535u) == profile->terminal) break;
        if (ev->callback == (uintptr_t)native_m2_action) {
            fs->projection.linked = 1u;
            return 1;
        }
    }
    return 0;
}

/* Both runs are borrowed from place_slots. Check them again under menu2.lock. */
static int merge_slots(const Z63NativePageMap *map, FxZ63Menu2Slot **slots,
                       uint32_t first, uint32_t count) {
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63Menu2Slot *sl = slots[i];
        if (!sl->in_use || !sl->visible || sl->place != (i < first ? map->place0 : map->place1)) return 0;
        uint32_t pos = i;
        while (pos && (int32_t)sl->order < (int32_t)slots[pos - 1u]->order) {
            slots[pos] = slots[pos - 1u];
            --pos;
        }
        slots[pos] = sl;
    }
    return 1;
}

static void bind_callbacks(FxZ63FeatureState *fs, FxNativePage *page, const FxNativePage *base, int np) {
    const uintptr_t *cb = (const uintptr_t *)base->callbacks;
    if (!cb || !cb[0]) {
        page->callbacks = base->callbacks;
        return;
    }
    /* A service can install its own callback table on the returned page. */
    if (page->callbacks && page->callbacks != base->callbacks &&
        page->callbacks != (uintptr_t)fs->projection.callbacks[np]) return;
    fs->projection.original_open[np] = cb[0];
    memcpy(fs->projection.callbacks[np], cb, sizeof(fs->projection.callbacks[np]));
    fs->projection.callbacks[np][0] = (uintptr_t)native_open;
    page->callbacks = (uintptr_t)fs->projection.callbacks[np];
}

static FxNativePage *build_native_projected_page(FxPortState *s, FxZ63FeatureState *fs,
                                                 int map_idx, FxNativePage *base_override) {
    const Z63NativePageMap *map = &k_native_pages[map_idx];
    FxNativePage *page = &fs->projection.pages[map_idx];
    if (map->page_id != FX_PORT_SETUP_ID && !atomic_load_explicit(&fs->gate.master_on, memory_order_acquire))
        return base_override;
    if (atomic_load_explicit(&fs->menu2.lock, memory_order_acquire)) return base_override;
    FxZ63Menu2Slot *slots[Z63_MENU2_SLOTS];
    uint32_t n = fx_z63_menu2_place_slots(fs, map->place0, slots, Z63_MENU2_SLOTS);
    uint32_t add = n;
    if (map->place1 && n < Z63_MENU2_SLOTS)
        add += fx_z63_menu2_place_slots(fs, map->place1, slots + n, Z63_MENU2_SLOTS - n);
    if (!add) return base_override;
    /* Never overwrite live Nikon widgets, selection or the navigation chain. */
    if (fx_port_hal()->ui.current_page() == page) return page;
    FxNativePage *base = base_override ? base_override : fx_port_stock_page(2u, map->page_id);
    int setup = map->page_id == FX_PORT_SETUP_ID;
    if (!base || base == page || base->identity != ((map->page_id << 16) | 2u) ||
        (!setup && !base->descriptor) || base->surface || base->content) return base_override;
    const FxNativeDescriptor *bd = setup ? &s->setup : (const FxNativeDescriptor *)base->descriptor;
    const FxNativeRow *rows = setup ? s->rows : (const FxNativeRow *)bd->rows;
    const uintptr_t *events = setup ? s->events : (const uintptr_t *)bd->events;
    uint32_t base_n = bd->count;
    if (!rows || !events || !base_n || base_n > map->pool_cap ||
        (setup && base_n > FX_PORT_SETUP_STOCK_ROW_COUNT + 2u) ||
        map->pool_off + map->pool_cap > Z63_NATIVE_ROW_POOL) return base_override;
    FxNativeMenuProfile profile = fx_port_make_menu_profile(s, base, &fs->donor_row, map->page_id);
    if (atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return base_override;
    FxNativePage *result = base_override;
    if (!merge_slots(map, slots, n, add) || !native_links(fs, &profile)) goto done;
    FxNativeRow *dst_rows = fs->projection.rows + map->pool_off;
    uintptr_t *dst_events = fs->projection.events + map->pool_off;
    if (base_n + add > map->pool_cap) {
        /* Retain at most one larger buffer per crowded page. Never truncate the base. */
        uint32_t cap = map->pool_cap + Z63_MENU2_SLOTS;
        if (!fs->projection.overflow[map_idx])
            fs->projection.overflow[map_idx] = fx_port_allocate(cap * (sizeof(*dst_events) + sizeof(*dst_rows)));
        dst_events = fs->projection.overflow[map_idx];
        if (!dst_events) goto done;
        dst_rows = (FxNativeRow *)(dst_events + cap);
    }
    memcpy(dst_rows, rows, base_n * sizeof(FxNativeRow));
    memcpy(dst_events, events, base_n * sizeof(uintptr_t));
    FxNativeRow tmpl = fs->donor_row;
    if (!tmpl.word[6]) tmpl = dst_rows[0];
    tmpl.word[7] = dst_rows[0].word[7];
    for (uint32_t i = 0u; i < add; ++i) {
        FxZ63Menu2Slot *sl = slots[i];
        uint32_t idx = (uint32_t)(sl - fs->menu2.slots);
        uint32_t pos = base_n + i;
        uint32_t link = native_link(sl);
        Z63NativeBinding *binding = &fs->projection.bindings[idx];
        if (binding->token != sl->token || memcmp(binding->id, sl->id, sizeof(sl->id))) {
            binding->token = sl->token;
            memcpy(binding->id, sl->id, sizeof(sl->id));
            binding->pages = 0u;
        }
        binding->pages |= 1u << map_idx;
        FxNativeRow r = tmpl;
        r.word[0] = Z63_TEXT_M2_BASE + idx * Z63_TEXT_M2_STRIDE;
        r.word[1] = (sl->help[0][0] || sl->help[1][0]) ? r.word[0] + 1u : 0u;
        r.word[2] = 65535u;
        r.word[4] = (r.word[4] & ~0x41u) | (link ? 0x40u : 0u);
        r.word[6] = Z63_ROW_M2_BASE + idx;
        dst_rows[pos] = r;
        dst_events[pos] = (uintptr_t)fs->projection.handlers[link];
    }
    fs->projection.base_count[map_idx] = (uint16_t)base_n;
    if (!page->identity) *page = *base;
    bind_callbacks(fs, page, base, map_idx);
    fs->projection.descriptors[map_idx] = *bd;
    fs->projection.descriptors[map_idx].rows = (uintptr_t)dst_rows;
    fs->projection.descriptors[map_idx].events = (uintptr_t)dst_events;
    fs->projection.descriptors[map_idx].count = (uint16_t)(base_n + add);
    page->descriptor = (uintptr_t)&fs->projection.descriptors[map_idx];
    result = page;
done:
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
    return result;
}

FxNativePage *fx_z63_project_menu_page(FxPortState *s, uint32_t id) {
    int np = native_map_index(id);
    FxNativePage *ov = id == FX_PORT_SETUP_ID ? 0 : fx_z63_menu_lookup_page_override(s, 2u, id);
    return np < 0 ? ov : build_native_projected_page(s, fx_z63_fs(s), np, ov);
}
