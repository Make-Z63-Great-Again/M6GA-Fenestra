/* Integration bridge binding z63.menu v3 declarative primitives into
 * Nikon native projected pages, OWN_PAGE co-attached submenus, paginated
 * LIST_EXTEND pickers, stock-row wrapping, and text lookup.
 * PIE-safe, zero raw firmware addresses, zero heap allocation. */
#include "../z63_features.h"
#include "menu3_registry.h"
#include "video_native_pages_addrs.h"
#include "fenestra_memory.h"

#pragma weak fx_z63_menu3_collect_inserted
#pragma weak fx_z63_menu3_collect_page_slots
#pragma weak fx_z63_menu3_collect_for_parent
#pragma weak fx_z63_menu3_get_row
#pragma weak fx_z63_menu3_is_row_active
#pragma weak fx_z63_menu3_dispatch_row_action
#pragma weak fx_z63_menu3_has_page_content
#pragma weak fx_z63_menu3_lookup_subpage
#pragma weak fx_z63_menu3_lookup_text_override
#pragma weak fx_z63_menu3_lookup_row_state
#pragma weak fx_z63_menu3_lookup_badge
#pragma weak fx_z63_menu3_notify_page
#pragma weak fx_z63_menu3_set_parent_row
#pragma weak fx_z63_menu3_get_parent_row
#pragma weak fx_z63_menu3_take_dirty
#pragma weak fx_z63_menu3_has_child_for_row
#pragma weak fx_z63_menu3_has_mutex_on_page
#pragma weak fx_z63_menu3_notify_stock_pick
#pragma weak fx_z63_menu3_has_parent_cond
#pragma weak fx_z63_menu3_get_list_meta
#pragma weak fx_z63_menu3_list_label_at
#pragma weak fx_z63_menu3_pick_list_item
#pragma weak fx_z63_fn3_report_slot
#pragma weak fx_z63_menu3_dispatch_shortcut
extern uint32_t *fx_z63_fn3_report_slot(void);
extern int fx_z63_menu3_dispatch_shortcut(uint32_t context, uint32_t key_role);

#define M3_STOCK_EV_SLOTS 16u
#define M3_EVF_SEL        1u
#define M3_EVF_RIGHT      2u

typedef uint32_t (*M3StockCondFn)(void *p);

typedef struct {
    uint32_t handle, group, page_id, stock_row_id;
    uint8_t in_use, is_stock_decor;
    uint16_t buf[64];
} M3RenderSlot;

typedef struct {
    uint32_t in_use, group, page_id, stock_row_id;
    uintptr_t orig_cond_sel, orig_cond_sub;
    FxNativeEvent wrapped[FX_NATIVE_EVENTS];
} M3StockEvSlot;

static M3RenderSlot s_render[Z63_M3_RENDER_SLOTS];
static M3StockEvSlot s_stock_ev[M3_STOCK_EV_SLOTS];
static uint32_t s_active_g, s_active_p;

static uint32_t m3_u16_len(const uint16_t *s) {
    uint32_t n = 0u;
    while (s && s[n]) ++n;
    return n;
}

static uint32_t m3_append_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const uint16_t *src) {
    while (src && *src && pos + 1u < cap) dst[pos++] = *src++;
    dst[pos] = 0u;
    return pos;
}

static uint32_t m3_append_i32(uint16_t *dst, uint32_t cap, uint32_t pos, int32_t val) {
    if (val < 0 && pos + 1u < cap) { dst[pos++] = (uint16_t)'-'; val = -val; }
    uint32_t u = (uint32_t)val;
    char d[12];
    uint32_t n = 0u;
    do { d[n++] = (char)('0' + (u % 10u)); u /= 10u; } while (u && n < sizeof(d));
    while (n && pos + 1u < cap) dst[pos++] = (uint16_t)(uint8_t)d[--n];
    dst[pos] = 0u;
    return pos;
}

static uint32_t m3_alloc_slot_ex(uint8_t decor, uint32_t handle, uint32_t group, uint32_t page_id, uint32_t row_id) {
    for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i) {
        if (!s_render[i].in_use || s_render[i].is_stock_decor != decor) continue;
        if (decor ? (s_render[i].group == group && s_render[i].page_id == page_id && s_render[i].stock_row_id == row_id)
                  : (s_render[i].handle == handle)) return i;
    }
    for (uint32_t pass = 0u; pass < 2u; ++pass)
        for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i)
            if (pass ? (s_render[i].group != group || s_render[i].page_id != page_id) : !s_render[i].in_use) {
                s_render[i].in_use = 1u; s_render[i].is_stock_decor = decor;
                s_render[i].handle = handle; s_render[i].stock_row_id = row_id;
                s_render[i].group = group; s_render[i].page_id = page_id;
                return i;
            }
    return UINT32_MAX;
}
static uint32_t m3_alloc_render_slot(uint32_t h, uint32_t g, uint32_t p) { return m3_alloc_slot_ex(0u, h, g, p, 0u); }
static uint32_t m3_alloc_stock_slot(uint32_t g, uint32_t p, uint32_t r) { return m3_alloc_slot_ex(1u, 0u, g, p, r); }

static M3StockEvSlot *m3_find_stock_ev(uint32_t g, uint32_t p, uint32_t row_id) {
    for (uint32_t i = 0u; i < M3_STOCK_EV_SLOTS; ++i)
        if (s_stock_ev[i].in_use && s_stock_ev[i].group == g &&
            s_stock_ev[i].page_id == p && s_stock_ev[i].stock_row_id == row_id)
            return &s_stock_ev[i];
    return 0;
}

static M3StockEvSlot *m3_alloc_stock_ev(uint32_t g, uint32_t p, uint32_t row_id) {
    M3StockEvSlot *s = m3_find_stock_ev(g, p, row_id);
    if (s) return s;
    for (uint32_t i = 0u; i < M3_STOCK_EV_SLOTS; ++i)
        if (!s_stock_ev[i].in_use) { s = &s_stock_ev[i]; break; }
    if (!s)
        for (uint32_t i = 0u; i < M3_STOCK_EV_SLOTS; ++i)
            if (s_stock_ev[i].group != g || s_stock_ev[i].page_id != p) { s = &s_stock_ev[i]; break; }
    if (!s) return 0;
    memset(s, 0, sizeof(*s));
    s->in_use = 1u; s->group = g; s->page_id = p; s->stock_row_id = row_id;
    return s;
}

static int m3_current_row(uint32_t *g, uint32_t *p, uint32_t *row_id, uint32_t *ident) {
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!cur || !cur->descriptor) return 0;
    const FxNativeDescriptor *d = (const FxNativeDescriptor *)cur->descriptor;
    uint32_t idx = fx_native_page_row_index(cur);
    if (!d->rows || idx >= d->count) return 0;
    *g = cur->identity & 0xffffu;
    *p = cur->identity >> 16;
    *row_id = ((const FxNativeRow *)d->rows)[idx].word[6];
    if (ident) *ident = cur->identity;
    return 1;
}

static uint32_t m3_stock_cond_sel(void *p) {
    uint32_t g = 0u, pid = 0u, rid = 0u;
    if (!m3_current_row(&g, &pid, &rid, 0)) return 1u;
    M3StockEvSlot *st = m3_find_stock_ev(g, pid, rid);
    if (st && st->orig_cond_sel && !((M3StockCondFn)st->orig_cond_sel)(p)) return 0u;
    int vis = 1, en = 1;
    if (fx_z63_menu3_lookup_row_state &&
        fx_z63_menu3_lookup_row_state(g, pid, rid, &vis, &en) && (!vis || !en))
        return 0u;
    if (fx_z63_menu3_has_mutex_on_page && fx_z63_menu3_has_mutex_on_page(g, pid) &&
        fx_z63_menu3_notify_stock_pick)
        (void)fx_z63_menu3_notify_stock_pick(g, pid, rid);
    return 1u;
}

static uint32_t m3_stock_cond_sub(void *p) {
    uint32_t g = 0u, pid = 0u, rid = 0u, ident = 0u;
    if (!m3_current_row(&g, &pid, &rid, &ident)) return 0u;
    M3StockEvSlot *st = m3_find_stock_ev(g, pid, rid);
    if (st && st->orig_cond_sub && !((M3StockCondFn)st->orig_cond_sub)(p)) return 0u;
    int vis = 1, en = 1;
    if (fx_z63_menu3_lookup_row_state &&
        fx_z63_menu3_lookup_row_state(g, pid, rid, &vis, &en) && (!vis || !en))
        return 0u;
    uint32_t tk = 0u, th = 0u; uint64_t tok = 0u;
    if (!fx_z63_menu3_lookup_subpage || !fx_z63_menu3_lookup_subpage(g, pid, rid, &tk, &th, &tok))
        return 0u;
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs) return 0u;
    fs->menu2.own_origin = ident;
    fs->menu2.own_parent_row = rid;
    fs->menu2.own_page_owner = 0u;
    fs->menu2.own_title_id = 0u;
    fs->menu_page[7] = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (sl->in_use && sl->control == FX_Z63_MENU2_CONTROL_SUBPAGE && sl->token == tok) {
            fs->menu2.own_page_owner = sl->owner;
            fs->menu2.own_title_id = (uint16_t)(Z63_TEXT_M2_BASE + i * Z63_TEXT_M2_STRIDE);
            break;
        }
    }
    return 1u;
}

uint32_t fx_z63_m3_proj_collect(uint32_t group, uint32_t page_id, uint32_t parent_row_id,
                                FxZ63Menu3RenderRow *out, uint32_t cap) {
    if (!out || !cap) return 0u;
    if (parent_row_id && fx_z63_menu3_collect_for_parent)
        return fx_z63_menu3_collect_for_parent(group, page_id, parent_row_id, out, cap);
    if (fx_z63_menu3_collect_page_slots)
        return fx_z63_menu3_collect_page_slots(group, page_id, out, cap);
    if (fx_z63_menu3_collect_inserted)
        return fx_z63_menu3_collect_inserted(group, page_id, out, cap);
    return 0u;
}

uint32_t fx_z63_m3_proj_bind_slot(uint32_t handle, uint32_t group, uint32_t page_id) {
    return m3_alloc_render_slot(handle, group, page_id);
}

int fx_z63_m3_proj_is_row(uint32_t row_id) {
    return row_id >= Z63_ROW_M3_BASE && row_id < Z63_ROW_M3_BASE + Z63_M3_RENDER_SLOTS;
}

static uint32_t m3_row_link_kind(const FxZ63Menu3RenderRow *rr) {
    if (rr->kind == FX_Z63_MENU3_INSERT_ROW && rr->control == 5u) return 1u;
    if (rr->kind == FX_Z63_MENU3_LIST_EXTEND) return 2u;
    return 0u;
}

uint32_t fx_z63_m3_proj_link(uint32_t row_id) {
    if (!fx_z63_m3_proj_is_row(row_id) || !fx_z63_menu3_get_row) return 0u;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    if (!s_render[idx].in_use || s_render[idx].is_stock_decor) return 0u;
    FxZ63Menu3RenderRow rr;
    return fx_z63_menu3_get_row(s_render[idx].handle, &rr) ? m3_row_link_kind(&rr) : 0u;
}

int fx_z63_m3_proj_enabled(uint32_t row_id, int *enabled) {
    if (!fx_z63_m3_proj_is_row(row_id) || !enabled) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    *enabled = 0;
    if (!s_render[idx].in_use || s_render[idx].is_stock_decor) return 1;
    if (fx_z63_menu3_is_row_active) {
        int vis = 0;
        (void)fx_z63_menu3_is_row_active(s_render[idx].handle, &vis, enabled);
        return vis ? 1 : 0;
    }
    if (!fx_z63_menu3_get_row) return 1;
    FxZ63Menu3RenderRow rr;
    if (fx_z63_menu3_get_row(s_render[idx].handle, &rr))
        *enabled = rr.visible && rr.enabled &&
                   (rr.kind != FX_Z63_MENU3_INSERT_ROW || rr.control != 4u);
    return 1;
}

int fx_z63_m3_proj_action(uint32_t row_id) {
    if (!fx_z63_m3_proj_is_row(row_id)) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    if (!s_render[idx].in_use || s_render[idx].is_stock_decor) return 0;
    if (fx_z63_menu3_get_row) {
        FxZ63Menu3RenderRow rr;
        if (fx_z63_menu3_get_row(s_render[idx].handle, &rr)) {
            FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
            if (rr.kind == FX_Z63_MENU3_LIST_EXTEND && fs) {
                fs->menu2.list_m3_handle = rr.handle;
                fs->menu2.list_origin = (rr.page_id << 16) | rr.group;
                fs->menu2.list_page = 0u;
                fs->menu2.list_parent = 1u;
                fs->list_built = 0u;
                return 1;
            }
            if (rr.kind == FX_Z63_MENU3_INSERT_ROW && rr.control == 5u && fs) {
                fs->menu2.own_origin = (rr.page_id << 16) | rr.group;
                fs->menu2.own_parent_row = 0u;
                fs->menu2.own_page_owner = rr.owner;
                fs->menu2.own_title_id = (uint16_t)(Z63_TEXT_M3_BASE + idx * Z63_TEXT_M3_STRIDE);
                fs->menu_page[7] = 0u;
            }
        }
    }
    return fx_z63_menu3_dispatch_row_action
        ? fx_z63_menu3_dispatch_row_action(s_render[idx].handle) : 0;
}

static void m3_append_badge(uint16_t *buf, uint32_t *pos, uint32_t g, uint32_t p, uint32_t row_id) {
    uint16_t badge[FX_Z63_MENU3_LIST_LABEL_UTF16];
    if (fx_z63_menu3_lookup_badge &&
        fx_z63_menu3_lookup_badge(g, p, row_id, badge) && badge[0]) {
        *pos = m3_append_u16(buf, 64u, *pos, u" [");
        *pos = m3_append_u16(buf, 64u, *pos, badge);
        *pos = m3_append_u16(buf, 64u, *pos, u"]");
    }
}

int fx_z63_m3_proj_resolve_text(uint32_t off, uint32_t li,
                                const uint16_t **text, uint32_t *bytes) {
    if (off < Z63_TEXT_M3_OFFSET ||
        off >= Z63_TEXT_M3_OFFSET + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE)
        return 0;
    uint32_t idx = (off - Z63_TEXT_M3_OFFSET) / Z63_TEXT_M3_STRIDE;
    uint32_t sub = (off - Z63_TEXT_M3_OFFSET) % Z63_TEXT_M3_STRIDE;
    if (!s_render[idx].in_use) { *text = u""; *bytes = 0u; return 1; }
    uint16_t *buf = s_render[idx].buf;
    if (s_render[idx].is_stock_decor) {
        const uint16_t *t = 0, *h = 0;
        if (!fx_z63_menu3_lookup_text_override ||
            !fx_z63_menu3_lookup_text_override(s_render[idx].group, s_render[idx].page_id,
                                               s_render[idx].stock_row_id, li, &t, &h)) {
            *text = u""; *bytes = 0u; return 1;
        }
        if (sub == 1u) {
            const uint16_t *src = (h && h[0]) ? h : u"";
            *text = src; *bytes = m3_u16_len(src) * 2u; return 1;
        }
        uint32_t pos = m3_append_u16(buf, 64u, 0u, (t && t[0]) ? t : u"");
        m3_append_badge(buf, &pos, s_render[idx].group, s_render[idx].page_id, s_render[idx].stock_row_id);
        *text = buf; *bytes = m3_u16_len(buf) * 2u; return 1;
    }
    if (!fx_z63_menu3_get_row) { *text = u""; *bytes = 0u; return 1; }
    FxZ63Menu3RenderRow rr;
    if (!fx_z63_menu3_get_row(s_render[idx].handle, &rr)) { *text = u""; *bytes = 0u; return 1; }
    if (sub == 1u) {
        const uint16_t *h = rr.help[li][0] ? rr.help[li] : rr.help[0];
        *text = h; *bytes = m3_u16_len(h) * 2u; return 1;
    }
    const uint16_t *t = rr.title[li][0] ? rr.title[li] : rr.title[0];
    uint32_t pos = m3_append_u16(buf, 64u, 0u, t);
    if (rr.kind == FX_Z63_MENU3_VALUE_SLIDER) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_i32(buf, 64u, pos, rr.value);
        if (rr.unit[0]) pos = m3_append_u16(buf, 64u, pos, rr.unit);
    } else if (rr.kind == FX_Z63_MENU3_MUTEX_OPTION) {
        m3_append_badge(buf, &pos, rr.group, rr.page_id, rr.position);
        if (rr.active) pos = m3_append_u16(buf, 64u, pos, li ? u" [已選]" : u" [已选]");
    } else if (rr.kind == FX_Z63_MENU3_LIST_EXTEND) {
        pos = m3_append_u16(buf, 64u, pos, u" (");
        pos = m3_append_i32(buf, 64u, pos, (int32_t)rr.option_count);
        pos = m3_append_u16(buf, 64u, pos, u")");
    } else if (rr.control == 1u) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_u16(buf, 64u, pos, rr.value ? (li ? u"開啟" : u"开启") : (li ? u"關閉" : u"关闭"));
    } else if ((rr.control == 2u || rr.control == 6u || rr.control == 4u) &&
               (uint32_t)rr.value < rr.option_count && rr.options[rr.value][0]) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_u16(buf, 64u, pos, rr.options[rr.value]);
    }
    if (rr.kind != FX_Z63_MENU3_MUTEX_OPTION)
        m3_append_badge(buf, &pos, rr.group, rr.page_id, rr.anchor_row_id);
    *text = buf; *bytes = m3_u16_len(buf) * 2u;
    return 1;
}

void fx_z63_m3_proj_notify_page(uint32_t group, uint32_t page_id, int enter) {
    if (!fx_z63_menu3_notify_page) return;
    if (enter) {
        if ((s_active_g || s_active_p) && (s_active_g != group || s_active_p != page_id))
            fx_z63_menu3_notify_page(s_active_g, s_active_p, 0);
        s_active_g = group; s_active_p = page_id;
        fx_z63_menu3_notify_page(group, page_id, 1);
    } else {
        fx_z63_menu3_notify_page(group, page_id, 0);
        if (s_active_g == group && s_active_p == page_id) { s_active_g = 0u; s_active_p = 0u; }
    }
}

int fx_z63_m3_proj_has_content(uint32_t group, uint32_t page_id) {
    return fx_z63_menu3_has_page_content ? fx_z63_menu3_has_page_content(group, page_id) : 0;
}

int fx_z63_m3_proj_has_parent_cond(uint32_t group, uint32_t page_id) {
    return fx_z63_menu3_has_parent_cond ? fx_z63_menu3_has_parent_cond(group, page_id) : 0;
}

void fx_z63_m3_proj_apply_stock_state(FxNativePage *page, uint32_t group, uint32_t page_id) {
    const FxPortHal *hal = fx_port_hal();
    if (!page || !page->descriptor) return;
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
    }
}

void fx_z63_m3_proj_tick_shortcuts(uint8_t *prev) {
    if (!prev || !fx_z63_fn3_report_slot || !fx_z63_menu3_dispatch_shortcut) return;
    uint32_t *slot = fx_z63_fn3_report_slot();
    uint32_t down = slot ? atomic_load_explicit((_Atomic uint32_t *)slot, memory_order_acquire) != 0u : 0u;
    if (down && !*prev) (void)fx_z63_menu3_dispatch_shortcut(FX_Z63_M3_CTX_ANY, FX_Z63_M3_KEY_FN3);
    *prev = (uint8_t)down;
}

uint32_t fx_z63_m3_proj_take_dirty(void) {
    return fx_z63_menu3_take_dirty ? fx_z63_menu3_take_dirty() : 0u;
}

static int m3_row_exists(const FxNativeRow *rows, uint32_t total, uint32_t row_id) {
    for (uint32_t i = 0u; i < total; ++i)
        if (rows[i].word[6] == row_id) return 1;
    return 0;
}

static int m3_is_sel_event(uint32_t ev, const FxNativeMenuProfile *profile) {
    if (!profile) return 0;
    for (uint32_t k = 0u; k < 4u; ++k)
        if (profile->select_events[k] != 0xffffu && ev == profile->select_events[k]) return 1;
    return 0;
}

static uintptr_t m3_wrap_stock_events(uint32_t g, uint32_t p, uint32_t row_id,
                                       uintptr_t src_ev, int has_mutex, int has_state,
                                       int has_sub, const FxNativeMenuProfile *profile) {
    if (!src_ev || !profile || (!has_mutex && !has_state && !has_sub)) return src_ev;
    M3StockEvSlot *st = m3_alloc_stock_ev(g, p, row_id);
    if (!st) return src_ev;
    const FxNativeEvent *orig = (const FxNativeEvent *)src_ev;
    uint32_t n = 0u;
    while (n < FX_NATIVE_EVENTS) {
        st->wrapped[n] = orig[n];
        uint32_t ev = (uint32_t)(orig[n].event & 0xffffu);
        if (ev == profile->terminal) break;
        if (has_sub && (ev == Z63_VN_EV_RIGHT_0 || ev == Z63_VN_EV_RIGHT_1)) {
            if (!st->orig_cond_sub) st->orig_cond_sub = orig[n].condition;
            st->wrapped[n].condition = (uintptr_t)m3_stock_cond_sub;
            st->wrapped[n].callback = (uintptr_t)fx_port_noop;
            st->wrapped[n].next = Z63_PAGE_OWN;
        } else if ((has_mutex || has_state) && m3_is_sel_event(ev, profile) &&
                   (orig[n].callback != 0u || orig[n].next != profile->stay)) {
            if (!st->orig_cond_sel) st->orig_cond_sel = orig[n].condition;
            st->wrapped[n].condition = (uintptr_t)m3_stock_cond_sel;
        }
        ++n;
    }
    return (uintptr_t)st->wrapped;
}

uint32_t fx_z63_m3_proj_splice_rows(uint32_t group, uint32_t id, uint32_t parent_row,
                                    const FxNativeRow *tmpl, FxNativeRow *dst_rows,
                                    uintptr_t *dst_events, uint32_t *total_io, uint32_t cap,
                                    const FxNativeMenuProfile *profile, uintptr_t handlers[3],
                                    uint32_t base_n) {
    if (!tmpl || !dst_rows || !dst_events || !total_io || !handlers) return 0u;
    uint32_t total = *total_io;
    FxZ63Menu3RenderRow m3_rows[12];
    uint32_t n = fx_z63_m3_proj_collect(group, id, parent_row, m3_rows, 12u);
    uint32_t m3_opt_ids[12];
    uint32_t m3_opt_n = 0u;
    uint32_t placed = 0u;
    for (uint32_t i = 0u; i < n && total < cap; ++i) {
        const FxZ63Menu3RenderRow *rr = &m3_rows[i];
        /* Native override pages (e.g. 0x116/0x117) already hold pre-built MUTEX rows. */
        if (rr->kind == FX_Z63_MENU3_MUTEX_OPTION && rr->position) {
            if (m3_opt_n < 12u) m3_opt_ids[m3_opt_n++] = rr->position;
            if (m3_row_exists(dst_rows, total, rr->position)) continue;
        }
        uint32_t rs = m3_alloc_render_slot(rr->handle, group, id);
        if (rs >= Z63_M3_RENDER_SLOTS) continue;
        uint32_t link = m3_row_link_kind(rr);
        FxNativeRow r = *tmpl;
        r.word[0] = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
        r.word[1] = r.word[0] + 1u;
        r.word[2] = 65535u;
        r.word[4] = (r.word[4] & ~0xc1u) | (link ? 0x40u : 0u);
        r.word[6] = Z63_ROW_M3_BASE + rs;
        uint32_t pos = total;
        int anchored = (rr->kind == FX_Z63_MENU3_INSERT_ROW || rr->kind == FX_Z63_MENU3_VALUE_SLIDER) &&
                       (rr->position == FX_Z63_M3_POS_BEFORE || rr->position == FX_Z63_M3_POS_AFTER) &&
                       rr->anchor_row_id != 0u;
        if (anchored) {
            for (uint32_t j = 0u; j < total; ++j) {
                if (dst_rows[j].word[6] == rr->anchor_row_id) {
                    pos = (rr->position == FX_Z63_M3_POS_BEFORE) ? j : (j + 1u);
                    break;
                }
            }
        }
        if (pos < total) {
            memmove(&dst_rows[pos + 1u], &dst_rows[pos], (total - pos) * sizeof(FxNativeRow));
            memmove(&dst_events[pos + 1u], &dst_events[pos], (total - pos) * sizeof(uintptr_t));
        }
        dst_rows[pos] = r;
        dst_events[pos] = handlers[link];
        ++total;
        ++placed;
    }
    int has_mutex = fx_z63_menu3_has_mutex_on_page ? fx_z63_menu3_has_mutex_on_page(group, id) : 0;
    for (uint32_t i = 0u; i < total; ++i) {
        uint32_t rid = dst_rows[i].word[6];
        if (rid >= Z63_ROW_M2_BASE) continue;
        int is_m3_opt = 0;
        for (uint32_t j = 0u; j < m3_opt_n; ++j)
            if (m3_opt_ids[j] == rid) { is_m3_opt = 1; break; }
        (void)base_n;
        const uint16_t *t = 0, *h = 0;
        if (fx_z63_menu3_lookup_text_override &&
            fx_z63_menu3_lookup_text_override(group, id, rid, 0u, &t, &h)) {
            uint32_t rs = m3_alloc_stock_slot(group, id, rid);
            if (rs < Z63_M3_RENDER_SLOTS) {
                dst_rows[i].word[0] = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
                if (h && h[0]) dst_rows[i].word[1] = dst_rows[i].word[0] + 1u;
            }
        }
        int vis = 1, en = 1;
        int has_state = fx_z63_menu3_lookup_row_state
            ? fx_z63_menu3_lookup_row_state(group, id, rid, &vis, &en) : 0;
        uint32_t tk = 0u, th = 0u; uint64_t tok = 0u;
        int has_sub = fx_z63_menu3_lookup_subpage
            ? fx_z63_menu3_lookup_subpage(group, id, rid, &tk, &th, &tok) : 0;
        int wrap_mutex = has_mutex && !is_m3_opt;
        if (wrap_mutex || has_state || has_sub)
            dst_events[i] = m3_wrap_stock_events(group, id, rid, dst_events[i],
                                                 wrap_mutex, has_state, has_sub, profile);
    }
    *total_io = total;
    return placed;
}

uint32_t fx_z63_m3_proj_fill_own_row(const FxZ63Menu3RenderRow *m3_own, uint32_t idx,
                                     uint32_t count, uint32_t *help_out, int *visible_out) {
    if (!m3_own || idx >= count) { if (visible_out) *visible_out = 0; return Z63_TEXT_EMPTY; }
    uint32_t rs = m3_alloc_render_slot(m3_own[idx].handle, m3_own[idx].group, m3_own[idx].page_id);
    if (rs >= Z63_M3_RENDER_SLOTS) { if (visible_out) *visible_out = 0; return Z63_TEXT_EMPTY; }
    uint32_t text = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
    if (help_out) *help_out = text + 1u;
    if (visible_out) *visible_out = 1;
    return text;
}

uint32_t fx_z63_m3_proj_list_label(uint32_t handle, uint32_t item,
                                   const uint16_t **text, uint32_t *bytes) {
    if (!fx_z63_menu3_list_label_at || !text || !bytes) return 0u;
    const uint16_t *s = fx_z63_menu3_list_label_at(handle, item);
    *text = s ? s : u"";
    *bytes = m3_u16_len(*text) * 2u;
    return 1u;
}

int fx_z63_m3_proj_list_meta(uint32_t handle, uint32_t *total, uint32_t *selected) {
    return fx_z63_menu3_get_list_meta ? fx_z63_menu3_get_list_meta(handle, total, selected) : 0;
}

int fx_z63_m3_proj_list_pick(uint32_t handle, uint32_t item) {
    return fx_z63_menu3_pick_list_item ? fx_z63_menu3_pick_list_item(handle, item) : 0;
}
