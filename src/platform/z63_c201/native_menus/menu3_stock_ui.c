/* Stock native radio-row events, yellow checkmarks, and right-side value
 * badges for z63.menu v3. Split from menu3_projection.c to keep SLOC <= 500.
 * Zero raw firmware addresses (reuses HAL & video_native_pages_addrs.h). */
#include "../z63_features.h"
#include "menu3_projection.h"
#include "menu2_projection.h"
#include "../module_services/live_view.h"
#include "ai_native_pages_addrs.h"
#include "photo_native_pages_addrs.h"
#include "video_native_pages_addrs.h"
#include "../../../core_port_profiles.h"

#pragma weak fx_z63_menu3_lookup_row_state
#pragma weak fx_z63_menu3_has_child_for_row
#pragma weak fx_z63_menu3_lookup_badge

#pragma weak fx_z63_fn3_report_slot
#pragma weak fx_z63_menu3_dispatch_shortcut
extern uint32_t *fx_z63_fn3_report_slot(void);
extern int fx_z63_app_ready(void);
#pragma weak fx_z63_app_ready
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
#pragma weak fx_test_view
#endif

#define M3_RADIO_EV_SLOTS 8u
#define M3_BADGE_SAVE_SLOTS 8u
#define M3_STOCK_DYNAMIC_SLOT_MAX 0x12bu

typedef struct {
    uint32_t in_use, group, page_id, row_id, orig_src, orig_id, orig_align;
} M3SavedBadge;

static M3SavedBadge s_badge_saved[M3_BADGE_SAVE_SLOTS];

typedef struct {
    uint32_t in_use, group, page_id;
    uint8_t no_back;
    FxNativeEvent wrapped[FX_NATIVE_EVENTS];
} M3RadioEvSlot;

static M3RadioEvSlot s_radio_ev[M3_RADIO_EV_SLOTS];

/* Only inspect Port-owned projected arrays. A UI callback, firmware page lookup
 * or following an unverified descriptor pointer is unsafe on the worker. */
static void projected_target(const FxZ63Menu3TargetQuery *r, FxZ63Menu3TargetInfo *out,
                             const Z63ProjectedPage *p, const FxNativeRow *pool,
                             const uintptr_t *events, uint32_t capacity) {
    const FxNativeDescriptor *d = &p->descriptor;
    if (p->page.identity != ((r->page_id << 16) | r->group) || p->page.descriptor != (uintptr_t)d ||
        p->page.callbacks != (uintptr_t)p->callbacks || !p->callbacks[0] || !p->original_open ||
        !p->base_count || p->base_count > d->count || d->count > capacity || d->rows < (uintptr_t)pool) return;
    uintptr_t offset = d->rows - (uintptr_t)pool;
    if (offset % sizeof(*pool) || offset / sizeof(*pool) > capacity - (uint32_t)d->count) return;
    if (d->events != (uintptr_t)(events + offset / sizeof(*pool))) return;
    const FxNativeRow *rows = pool + offset / sizeof(*pool);
    if (r->scope == FX_Z63_M3_NATIVE_PAGE) {
        out->evidence |= FX_Z63_M3_EVIDENCE_PROJECTED;
        out->ops_mask |= FX_Z63_M3_CAP_PAGE_HOOK;
        for (uint32_t i = 0u; i < d->count; ++i)
            out->ops_mask |= fx_z63_m3_proj_slot_cap(p->page.identity, rows[i].word[6]);
        return;
    }
    if (r->row_or_slot >= Z63_ROW_M2_BASE) return;
    for (uint32_t i = 0u; i < d->count; ++i) {
        if (rows[i].word[6] != r->row_or_slot) continue;
        out->evidence |= FX_Z63_M3_EVIDENCE_PROJECTED;
        out->ops_mask |= FX_Z63_M3_CAP_ROW_STATE;
        return;
    }
}

void fx_z63_m3_proj_target(const FxZ63Menu3TargetQuery *r, FxZ63Menu3TargetInfo *out) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs || atomic_exchange_explicit(&fs->menu2.lock, 1u, memory_order_acquire)) return;
    const FxZ63MenuProjection *proj = &fs->projection;
    if (proj->linked) {
        for (uint32_t i = 0; i < Z63_NATIVE_PAGE_COUNT; ++i)
            projected_target(r, out, &proj->fixed[i], proj->rows, proj->events, Z63_NATIVE_ROW_POOL);
        for (uint32_t i = 0; i < Z63_DYNAMIC_PAGE_MAX; ++i) {
            const Z63DynamicPage *dyn = atomic_load_explicit(&proj->dynamic[i], memory_order_acquire);
            if (dyn) projected_target(r, out, &dyn->projected, dyn->rows, dyn->events, Z63_DYNAMIC_ROW_CAP);
        }
    }
    atomic_store_explicit(&fs->menu2.lock, 0u, memory_order_release);
}

static uint32_t m3_live_context(void) {
#if !defined(__aarch64__) || !defined(FX_FREESTANDING)
    if (!fx_test_view) return FX_Z63_M3_CTX_ANY;
#endif
    if (!fx_z63_app_ready || !fx_z63_app_ready()) return FX_Z63_M3_CTX_ANY;
    uint32_t view = fx_z63_live_view();
    return view == Z63_VIEW_PHOTO ? FX_Z63_M3_CTX_PHOTO :
           view == Z63_VIEW_VIDEO ? FX_Z63_M3_CTX_VIDEO : FX_Z63_M3_CTX_ANY;
}

void fx_z63_m3_proj_tick_shortcuts(uint8_t *prev) {
    if (!prev || !fx_z63_fn3_report_slot || !fx_z63_menu3_dispatch_shortcut) return;
    const _Atomic uint32_t *slot = (const _Atomic uint32_t *)fx_z63_fn3_report_slot();
    /* fn3_gates.S: slot[0] enables synthesis, slot[1] is 1 while both keys are down, 3 on rolling release. */
    int down = slot && atomic_load_explicit(&slot[0], memory_order_acquire) == 1u &&
               atomic_load_explicit(&slot[1], memory_order_acquire) == 1u;
    if (down && !*prev) (void)fx_z63_menu3_dispatch_shortcut(m3_live_context(), FX_Z63_M3_KEY_FN3);
    *prev = (uint8_t)down;
}

/* Only the accepted RIGHT callback fires. Condition probes do not emit input. */
uint32_t fx_z63_m3_proj_stock_right(void *p) {
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (fs && fx_z63_menu3_dispatch_shortcut) {
        uint32_t origin = fs->menu2.own_origin;
        uint32_t ctx = FX_Z63_M3_CTX_ANY;
        if ((origin & 0xffffu) == Z63_VN_MENU_GROUP) {
            switch (origin >> 16) {
            case Z63_PNP_PAGE_IMAGE_ID: case Z63_PNP_PAGE_AREA_ID: case Z63_PNP_PAGE_TONE_ID:
            case Z63_AI_NATIVE_PAGE_PHOTO_AF: ctx = FX_Z63_M3_CTX_PHOTO; break;
            case Z63_VN_PAGE_ROOT: case Z63_VN_PAGE_FILE: case Z63_VN_PAGE_TONE:
            case Z63_AI_NATIVE_PAGE_VIDEO_169: case Z63_AI_NATIVE_PAGE_VIDEO_16A:
                ctx = FX_Z63_M3_CTX_VIDEO; break;
            }
        }
        (void)fx_z63_menu3_dispatch_shortcut(ctx, FX_Z63_M3_KEY_RIGHT);
    }
    return fx_port_noop(p);
}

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

static M3SavedBadge *find_saved_badge(uint32_t g, uint32_t p, uint32_t rid) {
    for (uint32_t i = 0u; i < M3_BADGE_SAVE_SLOTS; ++i)
        if (s_badge_saved[i].in_use && s_badge_saved[i].group == g &&
            s_badge_saved[i].page_id == p && s_badge_saved[i].row_id == rid)
            return &s_badge_saved[i];
    return 0;
}

static void save_badge_orig(uint32_t g, uint32_t p, uint32_t rid,
                            uint32_t orig_src, uint32_t orig_id, uint32_t orig_align) {
    M3SavedBadge *sv = find_saved_badge(g, p, rid);
    if (sv) return;
    for (uint32_t i = 0u; i < M3_BADGE_SAVE_SLOTS; ++i) {
        if (s_badge_saved[i].in_use) continue;
        s_badge_saved[i] = (M3SavedBadge){1u, g, p, rid, orig_src, orig_id, orig_align};
        return;
    }
}

static void restore_badge_widget(const FxPortHal *hal, FxNativePage *page,
                                 uint32_t group, uint32_t page_id, uint32_t row_id) {
    M3SavedBadge *sv = find_saved_badge(group, page_id, row_id);
    if (!sv) return;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    const FxNativeTextProfile *tp = hal ? hal->ui.text : 0;
    void *page_rows = page ? fx_native_page_rows(page) : 0;
    if (tp && tp->row_lookup && tp->value_lookup && fx_native_ram_contains(page_rows, 0xd8u, 8u)) {
        void *row = ((void *(*)(uint32_t, void *))tp->row_lookup)(row_id, page_rows);
        if (fx_native_ram_contains(row, tp->row_bytes, 8u)) {
            void *val = ((void *(*)(void *, uint32_t))tp->value_lookup)(row, tp->value_child);
            if (fx_native_ram_contains(val, tp->value_bytes, 8u)) {
                const uint32_t *vw = (const uint32_t *)val;
                if (vw[3] != sv->orig_src) {
                    ((void (*)(void *))(uintptr_t)Z63_VN_STOCK_WIDGET_RESET)(val);
                    ((void (*)(void *, uint32_t, uint32_t))(uintptr_t)Z63_VN_STOCK_WIDGET_SET)(
                        val, sv->orig_src, sv->orig_id);
                    if (tp->set_alignment)
                        ((void (*)(void *, uint32_t))tp->set_alignment)(val, sv->orig_align);
                    if ((uintptr_t)FX_PORT_GUI_MARK_DIRTY)
                        FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(row, 1u);
                }
            }
        }
    }
#else
    (void)hal; (void)page;
#endif
    sv->in_use = 0u;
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
            ascii, slot, Z63_VN_BADGE_TEXT_SLOT);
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
    } else if (src == 1u && tp->release_text) {
        uint32_t rs = fx_z63_m3_proj_bind_badge_slot(group, page_id, row_id);
        if (rs < Z63_M3_RENDER_SLOTS) {
            uint32_t tid = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
            save_badge_orig(group, page_id, row_id, src, slot, vw[6]);
            ((void (*)(void *))(uintptr_t)Z63_VN_STOCK_WIDGET_RESET)(val);
            ((void (*)(void *))(uintptr_t)Z63_VN_STOCK_WIDGET_DIRTY)(val);
            ((void (*)(void *, uint32_t, uint32_t))tp->set_text)(val, tid, 2u);
            if (tp->set_alignment)
                ((void (*)(void *, uint32_t))tp->set_alignment)(val, 2u);
            (void)((uint32_t (*)(void *))tp->release_text)(val);
            if ((uintptr_t)FX_PORT_GUI_MARK_DIRTY)
                FX_PORT_FN(FX_PORT_GUI_MARK_DIRTY, void (*)(void *, uint32_t))(row, 1u);
        }
    }
#else
    (void)hal; (void)page; (void)group; (void)page_id; (void)row_id; (void)badge;
#endif
}

void fx_z63_m3_proj_restore_stock_badges(FxNativePage *page, uint32_t group, uint32_t page_id) {
    const FxPortHal *hal = fx_port_hal();
    for (uint32_t i = 0u; i < M3_BADGE_SAVE_SLOTS; ++i)
        if (s_badge_saved[i].in_use && s_badge_saved[i].group == group &&
            s_badge_saved[i].page_id == page_id)
            restore_badge_widget(hal, page, group, page_id, s_badge_saved[i].row_id);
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
        else
            restore_badge_widget(hal, page, group, page_id, row_id);
    }
}
