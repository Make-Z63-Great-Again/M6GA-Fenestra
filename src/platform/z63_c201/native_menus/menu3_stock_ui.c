/* Stock native radio-row events, yellow checkmarks, and right-side value
 * badges for z63.menu v3. Split from menu3_projection.c to keep SLOC <= 500.
 * Zero raw firmware addresses (reuses HAL & video_native_pages_addrs.h). */
#include "../z63_features.h"
#include "menu3_projection.h"
#include "video_native_pages_addrs.h"
#include "../../../core_port_profiles.h"

#pragma weak fx_z63_menu3_lookup_row_state
#pragma weak fx_z63_menu3_has_child_for_row
#pragma weak fx_z63_menu3_lookup_badge

#define M3_RADIO_EV_SLOTS 8u
#define M3_STOCK_DYNAMIC_SLOT_MAX 0x12bu

typedef struct {
    uint32_t in_use, group, page_id;
    uint8_t no_back;
    FxNativeEvent wrapped[FX_NATIVE_EVENTS];
} M3RadioEvSlot;

static M3RadioEvSlot s_radio_ev[M3_RADIO_EV_SLOTS];

static int is_sel_event(uint32_t ev, const FxNativeMenuProfile *profile) {
    if (!profile) return 0;
    for (uint32_t k = 0u; k < 4u; ++k)
        if (profile->select_events[k] != 0xffffu && ev == profile->select_events[k]) return 1;
    return 0;
}

static int current_row_id(uint32_t *row_id_out) {
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur || !cur->descriptor) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    uint32_t idx = fx_native_page_row_index(cur);
    if (!d->rows || idx >= d->count) return 0;
    *row_id_out = ((const FxNativeRow *)d->rows)[idx].word[6];
    return 1;
}

static uint32_t m3_radio_can_pick(void *p) {
    (void)p;
    uint32_t rid = 0u;
    int en = 0;
    if (!current_row_id(&rid) || !fx_z63_m3_proj_enabled(rid, &en)) return 0u;
    return en ? 1u : 0u;
}

static uint32_t m3_radio_do_pick_back(void *p) {
    (void)p;
    uint32_t rid = 0u;
    if (!current_row_id(&rid)) return 0u;
    return fx_z63_m3_proj_action(rid) ? 1u : 0u;
}

static uint32_t m3_radio_do_pick_stay(void *p) {
    uint32_t ok = m3_radio_do_pick_back(p);
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (fs) atomic_store_explicit(&fs->menu2.dirty, 1u, memory_order_release);
    return ok;
}

static M3RadioEvSlot *alloc_radio_slot(uint32_t g, uint32_t p, uint8_t no_back) {
    for (uint32_t i = 0u; i < M3_RADIO_EV_SLOTS; ++i)
        if (s_radio_ev[i].in_use && s_radio_ev[i].group == g &&
            s_radio_ev[i].page_id == p && s_radio_ev[i].no_back == no_back)
            return &s_radio_ev[i];
    for (uint32_t pass = 0u; pass < 2u; ++pass)
        for (uint32_t i = 0u; i < M3_RADIO_EV_SLOTS; ++i)
            if (pass ? (s_radio_ev[i].group != g || s_radio_ev[i].page_id != p)
                     : !s_radio_ev[i].in_use) {
                s_radio_ev[i].in_use = 1u;
                s_radio_ev[i].group = g;
                s_radio_ev[i].page_id = p;
                s_radio_ev[i].no_back = no_back;
                return &s_radio_ev[i];
            }
    return 0;
}

uintptr_t fx_z63_m3_proj_radio_events(uint32_t g, uint32_t p, uintptr_t stock_ev,
                                      const FxNativeMenuProfile *profile, int no_back) {
    if (!stock_ev || !profile) return 0u;
    M3RadioEvSlot *slot = alloc_radio_slot(g, p, no_back ? 1u : 0u);
    if (!slot) return 0u;
    const FxNativeEvent *orig = (const FxNativeEvent *)stock_ev;
    for (uint32_t n = 0u; n < FX_NATIVE_EVENTS; ++n) {
        slot->wrapped[n] = orig[n];
        uint32_t ev = (uint32_t)(orig[n].event & 0xffffu);
        if (ev == profile->terminal) break;
        if (is_sel_event(ev, profile) &&
            (orig[n].callback != 0u || orig[n].next != profile->stay)) {
            slot->wrapped[n].condition = (uintptr_t)m3_radio_can_pick;
            slot->wrapped[n].callback = (uintptr_t)(no_back ? m3_radio_do_pick_stay : m3_radio_do_pick_back);
            slot->wrapped[n].next = no_back ? profile->stay : orig[n].next;
        }
    }
    return (uintptr_t)slot->wrapped;
}

uint32_t fx_z63_m3_proj_find_splice_pos(const FxZ63Menu3ProjectionRow *rr,
                                        const FxNativeRow *dst_rows,
                                        uint32_t total, int preserve_base) {
    if (preserve_base) return total;
    if (rr->kind == FX_Z63_MENU3_MUTEX_OPTION) {
        uint32_t pf = rr->flags & (FX_Z63_M3_FLAG_POS_BEFORE | FX_Z63_M3_FLAG_POS_AFTER);
        if (!rr->splice_anchor || !pf) return total;
        for (uint32_t j = 0u; j < total; ++j) {
            if (dst_rows[j].word[6] != rr->splice_anchor) continue;
            if (pf & FX_Z63_M3_FLAG_POS_BEFORE) return j;
            uint32_t k = j + 1u;
            while (k < total && fx_z63_m3_proj_is_row(dst_rows[k].word[6])) ++k;
            return k;
        }
        return total;
    }
    if (!rr->anchor_row_id ||
        (rr->kind != FX_Z63_MENU3_INSERT_ROW && rr->kind != FX_Z63_MENU3_VALUE_SLIDER) ||
        (rr->position != FX_Z63_M3_POS_BEFORE && rr->position != FX_Z63_M3_POS_AFTER))
        return total;
    for (uint32_t j = 0u; j < total; ++j)
        if (dst_rows[j].word[6] == rr->anchor_row_id)
            return (rr->position == FX_Z63_M3_POS_BEFORE) ? j : (j + 1u);
    return total;
}

void fx_z63_m3_proj_apply_mutex_marks(FxNativePage *page, uint32_t group,
                                      uint32_t page_id, int move_cursor) {
    (void)group; (void)page_id;
    const FxPortHal *hal = fx_port_hal();
    if (!page || !page->descriptor || !hal || !hal->ui.layout || !hal->ui.layout->reset_check)
        return;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    if (!rows || !d->count) return;
    int has_m3_mutex = 0;
    uint32_t active_rid = 0u;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t rid = rows[i].word[6];
        if (!fx_z63_m3_proj_is_mutex_row(rid)) continue;
        has_m3_mutex = 1;
        if (!active_rid && fx_z63_m3_proj_is_mutex_active(rid)) active_rid = rid;
    }
    if (!has_m3_mutex) return;
    void (*set_check)(FxNativePage *, uint32_t, uint32_t) =
        (void (*)(FxNativePage *, uint32_t, uint32_t))hal->ui.layout->reset_check;
    if (active_rid) {
        for (uint32_t i = 0u; i < d->count; ++i)
            if (rows[i].word[6] != active_rid) set_check(page, rows[i].word[6], 0u);
#if defined(__aarch64__) && defined(FX_FREESTANDING)
        if (move_cursor &&
            ((uint32_t (*)(void))(uintptr_t)Z63_VN_STOCK_CURSOR_MODE)() != 1u)
            ((void (*)(FxNativePage *, uint32_t))(uintptr_t)Z63_VN_STOCK_CURSOR_SET)(
                page, active_rid);
#else
        (void)move_cursor;
#endif
        set_check(page, active_rid, 1u);
    } else {
        for (uint32_t i = 0u; i < d->count; ++i)
            if (fx_z63_m3_proj_is_mutex_row(rows[i].word[6]))
                set_check(page, rows[i].word[6], 0u);
    }
}

static void apply_stock_value_badge(const FxPortHal *hal, FxNativePage *page,
                                    uint32_t group, uint32_t page_id, uint32_t row_id,
                                    const uint16_t badge[FX_Z63_MENU3_LIST_LABEL_UTF16]) {
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    const FxNativeTextProfile *tp = hal->ui.text;
    if (!tp || !tp->row_lookup || !tp->value_lookup || !tp->set_text || !badge || !badge[0])
        return;
    void *page_rows = fx_native_page_rows(page);
    if (!fx_native_ram_contains(page_rows, 0xd8u, 8u)) return;
    void *row = ((void *(*)(uint32_t, void *))tp->row_lookup)(row_id, page_rows);
    if (!fx_native_ram_contains(row, tp->row_bytes, 8u)) return;
    void *val = ((void *(*)(void *, uint32_t))tp->value_lookup)(row, tp->value_child);
    if (!fx_native_ram_contains(val, tp->value_bytes, 8u)) return;
    const uint32_t *vw = (const uint32_t *)val;
    uint32_t slot = vw[2], src = vw[3];
    if (src == 3u && slot <= M3_STOCK_DYNAMIC_SLOT_MAX) {
        char ascii[FX_Z63_MENU3_LIST_LABEL_UTF16];
        uint32_t n = 0u;
        while (n + 1u < sizeof(ascii) && badge[n]) {
            if (badge[n] >= 0x80u) return;
            ascii[n] = (char)badge[n];
            ++n;
        }
        ascii[n] = '\0';
        if (!n) return;
        ((void (*)(const char *, uint32_t, uint32_t))(uintptr_t)Z63_VN_STOCK_TEXT_STORE)(
            ascii, slot, n);
        ((void (*)(void *, uint32_t, uint32_t))tp->set_text)(val, slot, 3u);
        if ((uintptr_t)FX_PORT_GUI_MARK_DIRTY)
            FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(row, 1u);
    } else if (src == 2u && tp->release_text) {
        uint32_t rs = fx_z63_m3_proj_bind_badge_slot(group, page_id, row_id);
        if (rs < Z63_M3_RENDER_SLOTS) {
            uint32_t tid = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
            ((void (*)(void *, uint32_t, uint32_t))tp->set_text)(val, tid, 2u);
            (void)((uint32_t (*)(void *))tp->release_text)(val);
            if ((uintptr_t)FX_PORT_GUI_MARK_DIRTY)
                FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(row, 1u);
        }
    }
#else
    (void)hal; (void)page; (void)group; (void)page_id; (void)row_id; (void)badge;
#endif
}

int fx_z63_m3_proj_has_stock_decor(FxNativePage *page, uint32_t group, uint32_t page_id) {
    if (!page || !page->descriptor) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    if (!rows) return 0;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t rid = rows[i].word[6];
        int vis = 1, en = 1;
        if (rid >= Z63_ROW_M2_BASE) continue;
        if (fx_z63_menu3_lookup_row_state &&
            fx_z63_menu3_lookup_row_state(group, page_id, rid, &vis, &en))
            return 1;
        if (fx_z63_menu3_has_child_for_row &&
            fx_z63_menu3_has_child_for_row(group, page_id, rid))
            return 1;
    }
    return 0;
}

void fx_z63_m3_proj_apply_stock_state(FxNativePage *page, uint32_t group, uint32_t page_id) {
    const FxPortHal *hal = fx_port_hal();
    if (!page || !page->descriptor || !hal) return;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)page->descriptor;
    const FxNativeRow *rows = (const FxNativeRow *)d->rows;
    if (!rows) return;
    for (uint32_t i = 0u; i < d->count; ++i) {
        uint32_t row_id = rows[i].word[6];
        if (row_id >= Z63_ROW_M2_BASE) continue;
        int vis = 1, en = 1;
        if (fx_z63_menu3_lookup_row_state &&
            fx_z63_menu3_lookup_row_state(group, page_id, row_id, &vis, &en)) {
            (void)fx_native_row_visibility(hal->ui.visibility, page, row_id, vis);
            if (!en) (void)fx_native_text_prepare(hal->ui.text, page, row_id, rows[i].word[0], 0u, 0, 0);
        }
        if (fx_z63_menu3_has_child_for_row &&
            fx_z63_menu3_has_child_for_row(group, page_id, row_id))
            (void)fx_native_row_arrow(hal->ui.visibility, page, row_id, 1);
        uint16_t badge[FX_Z63_MENU3_LIST_LABEL_UTF16];
        if (fx_z63_menu3_lookup_badge &&
            fx_z63_menu3_lookup_badge(group, page_id, row_id, badge) && badge[0])
            apply_stock_value_badge(hal, page, group, page_id, row_id, badge);
    }
}
