/* Integration bridge binding z63.menu v3 declarative primitives into Nikon
 * native projected pages, OWN_PAGE submenus, LIST_EXTEND pickers, and text.
 * PIE-safe, zero raw firmware addresses, zero heap allocation. */
#include "../z63_features.h"
#include "menu3_projection.h"
#include "video_native_pages_addrs.h"
#include "fenestra_memory.h"

#pragma weak fx_z63_menu3_lookup_mutex_by_option
#pragma weak fx_z63_menu3_collect_inserted
#pragma weak fx_z63_menu3_projection_rows
#pragma weak fx_z63_menu3_collect_page_slots
#pragma weak fx_z63_menu3_collect_for_parent
#pragma weak fx_z63_menu3_get_row
#pragma weak fx_z63_menu3_is_row_active
#pragma weak fx_z63_menu3_dispatch_row_action
#pragma weak fx_z63_menu3_dispatch_own_action
#pragma weak fx_z63_menu3_has_page_content
#pragma weak fx_z63_menu3_lookup_subpage
#pragma weak fx_z63_menu3_lookup_text_override
#pragma weak fx_z63_menu3_lookup_row_state
#pragma weak fx_z63_menu3_lookup_badge
#pragma weak fx_z63_menu3_notify_page
#pragma weak fx_z63_menu3_handle_retired
#pragma weak fx_z63_menu3_take_dirty
#pragma weak fx_z63_menu3_has_mutex_on_page
#pragma weak fx_z63_menu3_notify_stock_pick
#pragma weak fx_z63_menu3_has_parent_cond
#pragma weak fx_z63_menu3_row_targets_own_page
#pragma weak fx_z63_menu3_get_list_meta
#pragma weak fx_z63_menu3_list_label_at
#pragma weak fx_z63_menu3_pick_list_item
#define M3_STOCK_EV_SLOTS 16u
enum { M3_SLOT_ROW, M3_SLOT_DECOR, M3_SLOT_GRADE, M3_SLOT_BADGE };
typedef uint32_t (*M3StockCondFn)(void *p);

typedef struct {
    uint32_t handle, group, page_id, stock_row_id;
    uint8_t in_use, mode;
    uint16_t buf[64];
    uint16_t help[FX_Z63_MENU3_HELP_UTF16];
} M3RenderSlot;

typedef struct {
    uint32_t in_use, group, page_id, stock_row_id;
    uintptr_t orig_cond_sel, orig_cond_sub;
    FxNativeEvent wrapped[FX_NATIVE_EVENTS];
} M3StockEvSlot;

static M3RenderSlot s_render[Z63_M3_RENDER_SLOTS];
/* Published with the projected rows under menu2.lock, independent of mutable text slots. */
typedef struct { uint32_t identity, cap; } M3ProjectedOp;
static M3ProjectedOp s_projected[Z63_M3_RENDER_SLOTS];
static M3StockEvSlot s_stock_ev[M3_STOCK_EV_SLOTS];
static uint32_t s_active_g, s_active_p;

static uint32_t m3_u16_len(const uint16_t *s) { uint32_t n = 0u; while (s && s[n]) ++n; return n; }
static uint32_t m3_append_u16(uint16_t *dst, uint32_t cap, uint32_t pos, const uint16_t *src) {
    while (src && *src && pos + 1u < cap) dst[pos++] = *src++;
    dst[pos] = 0u; return pos;
}
static uint32_t m3_append_i32(uint16_t *dst, uint32_t cap, uint32_t pos, int32_t val) {
    if (val < 0 && pos + 1u < cap) { dst[pos++] = (uint16_t)'-'; val = -val; }
    uint32_t u = (uint32_t)val, n = 0u; char d[12];
    do { d[n++] = (char)('0' + (u % 10u)); u /= 10u; } while (u && n < sizeof(d));
    while (n && pos + 1u < cap) dst[pos++] = (uint16_t)(uint8_t)d[--n];
    dst[pos] = 0u; return pos;
}

static int m3_can_recycle(const M3RenderSlot *sl, uint32_t g, uint32_t p) {
    /* Busy is not proof of retirement. Other pages can stay on the GUI stack. */
    return (sl->mode == M3_SLOT_DECOR || sl->mode == M3_SLOT_BADGE)
        ? (sl->group != g || sl->page_id != p)
        : (fx_z63_menu3_handle_retired && fx_z63_menu3_handle_retired(sl->handle));
}
static uint32_t m3_alloc_slot_ex(uint8_t mode, uint32_t handle, uint32_t group, uint32_t page_id, uint32_t row_id) {
    int is_stock = (mode == M3_SLOT_DECOR || mode == M3_SLOT_BADGE);
    for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i) {
        if (!s_render[i].in_use) continue;
        if (is_stock ? (s_render[i].mode == mode && s_render[i].group == group &&
                        s_render[i].page_id == page_id && s_render[i].stock_row_id == row_id)
                     : (s_render[i].mode != M3_SLOT_DECOR && s_render[i].mode != M3_SLOT_BADGE &&
                        s_render[i].handle == handle)) {
            if (mode == M3_SLOT_GRADE) s_render[i].mode = M3_SLOT_GRADE;
            return i;
        }
    }
    for (uint32_t pass = 0u; pass < 2u; ++pass)
        for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i)
            if (pass ? m3_can_recycle(&s_render[i], group, page_id) : !s_render[i].in_use) {
                s_render[i] = (M3RenderSlot){.in_use = 1u, .mode = mode, .handle = handle, .stock_row_id = row_id, .group = group, .page_id = page_id};
                return i;
            }
    return UINT32_MAX;
}
static uint32_t m3_alloc_render_slot(uint32_t h, uint32_t g, uint32_t p) { return m3_alloc_slot_ex(M3_SLOT_ROW, h, g, p, 0u); }
static uint32_t m3_alloc_stock_slot(uint32_t g, uint32_t p, uint32_t r) { return m3_alloc_slot_ex(M3_SLOT_DECOR, 0u, g, p, r); }
uint32_t fx_z63_m3_proj_bind_badge_slot(uint32_t g, uint32_t p, uint32_t r) { return m3_alloc_slot_ex(M3_SLOT_BADGE, 0u, g, p, r); }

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
    for (uint32_t pass = 0u; pass < 2u && !s; ++pass)
        for (uint32_t i = 0u; i < M3_STOCK_EV_SLOTS; ++i)
            if (pass ? (s_stock_ev[i].group != g || s_stock_ev[i].page_id != p) : !s_stock_ev[i].in_use)
                { s = &s_stock_ev[i]; break; }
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
        fx_z63_menu3_notify_stock_pick && fx_z63_menu3_notify_stock_pick(g, pid, rid) < 0)
        return 0u;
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
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    if (!fs || !fx_z63_menu3_lookup_subpage || !fx_z63_menu3_lookup_subpage(g, pid, rid, &tk, &th, &tok))
        return 0u;
    fs->menu2.own_origin = ident; fs->menu2.own_parent_row = rid;
    fs->menu2.own_page_owner = 0u; fs->menu2.own_title_id = 0u; fs->menu_page[7] = 0u;
    for (uint32_t i = 0u; i < Z63_MENU2_SLOTS; ++i) {
        const FxZ63Menu2Slot *sl = &fs->menu2.slots[i];
        if (!sl->in_use || sl->control != FX_Z63_MENU2_CONTROL_SUBPAGE || sl->token != tok) continue;
        fs->menu2.own_page_owner = sl->owner;
        fs->menu2.own_title_id = (uint16_t)(Z63_TEXT_M2_BASE + i * Z63_TEXT_M2_STRIDE);
        break;
    }
    return 1u;
}
uint32_t fx_z63_m3_proj_collect(uint32_t g, uint32_t p, uint32_t pr, FxZ63Menu3RenderRow *out, uint32_t cap) {
    if (!out || !cap) return 0u;
    if (pr && fx_z63_menu3_collect_for_parent) return fx_z63_menu3_collect_for_parent(g, p, pr, out, cap);
    if (fx_z63_menu3_collect_page_slots) return fx_z63_menu3_collect_page_slots(g, p, out, cap);
    return fx_z63_menu3_collect_inserted ? fx_z63_menu3_collect_inserted(g, p, out, cap) : 0u;
}
uint32_t fx_z63_m3_proj_bind_slot(uint32_t h, uint32_t g, uint32_t p) { return m3_alloc_render_slot(h, g, p); }

/* The three native grade rows are clones of HQ until all of one owner's
 * choices supply their own text. Never offer three identical HQ labels. */
int fx_z63_m3_proj_grade_labels(FxNativeRow *rows, uint32_t group_key) {
    if (!rows || !fx_z63_menu3_lookup_mutex_by_option) return 0;
    uint64_t token = 0u;
    uint32_t tid[3];
    for (uint32_t i = 0; i < 3u; ++i) {
        FxZ63Menu3MutexLabel option;
        if (!fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, group_key,
                                                Z63_VN_FILE_EXTRA_BASE + i, &option) ||
            !option.ready || !option.has_help ||
            !option.token || (i && option.token != token)) return 0;
        token = option.token;
        uint32_t slot = m3_alloc_slot_ex(M3_SLOT_GRADE, option.handle, Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, 0u);
        if (slot >= Z63_M3_RENDER_SLOTS) return 0;
        tid[i] = Z63_TEXT_M3_BASE + slot * Z63_TEXT_M3_STRIDE;
    }
    for (uint32_t i = 0; i < 3u; ++i) { rows[i].word[0] = tid[i]; rows[i].word[1] = tid[i] + 1u; }
    return 1;
}
int fx_z63_m3_proj_bind_mutex_label(FxNativeRow *row, uint32_t page_id, const FxZ63Menu3MutexLabel *opt) {
    if (!row || !opt || !opt->ready) return 0;
    uint32_t slot = m3_alloc_slot_ex(M3_SLOT_GRADE, opt->handle, Z63_VN_MENU_GROUP, page_id, 0u);
    if (slot >= Z63_M3_RENDER_SLOTS) return 0;
    row->word[0] = Z63_TEXT_M3_BASE + slot * Z63_TEXT_M3_STRIDE;
    row->word[1] = opt->has_help ? row->word[0] + 1u : 0u;
    return 1;
}

int fx_z63_m3_proj_mutex_label(FxNativeRow *row, uint32_t page_id, uint32_t group_key, uint32_t option_id) {
    FxZ63Menu3MutexLabel opt;
    return row && fx_z63_menu3_lookup_mutex_by_option &&
           fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, page_id, group_key, option_id, &opt) &&
           fx_z63_m3_proj_bind_mutex_label(row, page_id, &opt);
}

int fx_z63_m3_proj_is_row(uint32_t r) { return r >= Z63_ROW_M3_BASE && r < Z63_ROW_M3_BASE + Z63_M3_RENDER_SLOTS; }
uint32_t fx_z63_m3_proj_slot_cap(uint32_t identity, uint32_t row) {
    if (!fx_z63_m3_proj_is_row(row)) return 0u;
    const M3ProjectedOp *op = &s_projected[row - Z63_ROW_M3_BASE];
    return op->identity == identity ? op->cap : 0u;
}
static int m3_mutex_row_match(uint32_t row_id, int need_active) {
    if (!fx_z63_m3_proj_is_row(row_id) || !fx_z63_menu3_get_row) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    if (!s_render[idx].in_use || s_render[idx].mode != M3_SLOT_ROW) return 0;
    FxZ63Menu3RenderRow rr;
    return fx_z63_menu3_get_row(s_render[idx].handle, &rr) &&
           rr.kind == FX_Z63_MENU3_MUTEX_OPTION && (!need_active || (rr.active && rr.visible));
}
int fx_z63_m3_proj_is_mutex_row(uint32_t row_id) { return m3_mutex_row_match(row_id, 0); }
int fx_z63_m3_proj_is_mutex_active(uint32_t row_id) { return m3_mutex_row_match(row_id, 1); }
static uint32_t m3_row_link_kind(uint32_t kind, uint32_t control) {
    return (kind == FX_Z63_MENU3_INSERT_ROW && control == 5u) ? 1u
         : (kind == FX_Z63_MENU3_LIST_EXTEND ? 2u : 0u);
}
uint32_t fx_z63_m3_proj_link(uint32_t row_id) {
    if (!fx_z63_m3_proj_is_row(row_id) || !fx_z63_menu3_get_row) return 0u;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    if (!s_render[idx].in_use || s_render[idx].mode == M3_SLOT_DECOR || s_render[idx].mode == M3_SLOT_BADGE) return 0u;
    FxZ63Menu3RenderRow rr;
    return fx_z63_menu3_get_row(s_render[idx].handle, &rr) ? m3_row_link_kind(rr.kind, rr.control) : 0u;
}
int fx_z63_m3_proj_enabled(uint32_t row_id, int *enabled) {
    if (!fx_z63_m3_proj_is_row(row_id) || !enabled) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    *enabled = 0;
    if (!s_render[idx].in_use || s_render[idx].mode == M3_SLOT_DECOR || s_render[idx].mode == M3_SLOT_BADGE) return 1;
    if (fx_z63_menu3_is_row_active) { int vis = 0; (void)fx_z63_menu3_is_row_active(s_render[idx].handle, &vis, enabled); return vis ? 1 : 0; }
    FxZ63Menu3RenderRow rr;
    if (fx_z63_menu3_get_row && fx_z63_menu3_get_row(s_render[idx].handle, &rr))
        *enabled = rr.visible && rr.enabled && (rr.kind == FX_Z63_MENU3_VALUE_SLIDER || rr.control != 4u);
    return 1;
}

int fx_z63_m3_proj_action(uint32_t row_id) {
    if (!fx_z63_m3_proj_is_row(row_id)) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    const M3RenderSlot *slot = &s_render[idx];
    FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
    const FxNativePage *cur = fx_port_hal()->ui.current_page();
    if (!slot->in_use || slot->mode != M3_SLOT_ROW || !fs || !cur || !fx_z63_menu3_get_row) return 0;
    uint32_t origin = cur == &fs->own_menu.page ? fs->menu2.own_origin : cur->identity;
    FxZ63Menu3RenderRow rr;
    if (origin != ((slot->page_id << 16) | slot->group) ||
        !fx_z63_menu3_get_row(slot->handle, &rr) ||
        rr.group != slot->group || rr.page_id != slot->page_id) return 0;
    if (rr.kind == FX_Z63_MENU3_LIST_EXTEND) {
        int vis = 0, en = 0;
        if (!fx_z63_menu3_is_row_active || !fx_z63_menu3_is_row_active(slot->handle, &vis, &en) ||
            !vis || !en) return 0;
        fs->menu2.list_m3_handle = rr.handle; fs->menu2.list_origin = origin;
        fs->menu2.list_m3_count = rr.option_count;
        fs->menu2.list_page = 0u; fs->menu2.list_parent = 1u; fs->list_built = 0u;
        return 1;
    }
    /* Only OWN_PAGE repaints immediately in m2_row_action. */
    int (*dispatch)(uint32_t) = cur == &fs->own_menu.page ? fx_z63_menu3_dispatch_own_action
                                                        : fx_z63_menu3_dispatch_row_action;
    if (!dispatch || !dispatch(slot->handle)) return 0;
    if (rr.kind == FX_Z63_MENU3_INSERT_ROW && rr.control == 5u) {
        fs->menu2.own_origin = origin; fs->menu2.own_parent_row = 0u;
        fs->menu2.own_page_owner = rr.owner;
        fs->menu2.own_title_id = (uint16_t)(Z63_TEXT_M3_BASE + idx * Z63_TEXT_M3_STRIDE);
        fs->menu_page[7] = 0u;
    }
    return 1;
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

static void m3_format_row_label(const FxZ63Menu3RenderRow *rr, uint32_t li, uint8_t mode, uint16_t *buf) {
    const uint16_t *t = rr->title[li][0] ? rr->title[li] : rr->title[0];
    if (!t[0] && rr->kind == FX_Z63_MENU3_LIST_EXTEND) t = li ? u"擴展清單" : u"扩展列表";
    uint32_t pos = m3_append_u16(buf, 64u, 0u, t);
    if (mode == M3_SLOT_GRADE) return;
    if (rr->kind == FX_Z63_MENU3_VALUE_SLIDER) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_i32(buf, 64u, pos, rr->value);
        if (rr->unit[0]) pos = m3_append_u16(buf, 64u, pos, rr->unit);
    } else if (rr->kind == FX_Z63_MENU3_MUTEX_OPTION) {
        m3_append_badge(buf, &pos, rr->group, rr->page_id, rr->position);
        return;
    } else if (rr->kind == FX_Z63_MENU3_LIST_EXTEND) {
        pos = m3_append_u16(buf, 64u, pos, u" (");
        pos = m3_append_i32(buf, 64u, pos, (int32_t)rr->option_count);
        pos = m3_append_u16(buf, 64u, pos, u")");
    } else if (rr->control == 1u) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_u16(buf, 64u, pos, rr->value ? (li ? u"開啟" : u"开启") : (li ? u"關閉" : u"关闭"));
    } else if ((rr->control == 2u || rr->control == 6u || rr->control == 4u) &&
               (uint32_t)rr->value < rr->option_count && rr->options[rr->value][0]) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_u16(buf, 64u, pos, rr->options[rr->value]);
    }
    m3_append_badge(buf, &pos, rr->group, rr->page_id, rr->anchor_row_id);
}

int fx_z63_m3_proj_resolve_text(uint32_t off, uint32_t li,
                                const uint16_t **text, uint32_t *bytes) {
    if (off < Z63_TEXT_M3_OFFSET ||
        off >= Z63_TEXT_M3_OFFSET + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE)
        return 0;
    uint32_t idx = (off - Z63_TEXT_M3_OFFSET) / Z63_TEXT_M3_STRIDE;
    uint32_t sub = (off - Z63_TEXT_M3_OFFSET) % Z63_TEXT_M3_STRIDE;
    if (!s_render[idx].in_use) { *text = u""; *bytes = 0u; return 1; }
    M3RenderSlot *sl = &s_render[idx];
    if (sl->mode == M3_SLOT_BADGE) {
        if (!fx_z63_menu3_lookup_badge ||
            !fx_z63_menu3_lookup_badge(sl->group, sl->page_id, sl->stock_row_id, sl->buf))
            { *text = u""; *bytes = 0u; return 1; }
        *text = sl->buf; *bytes = m3_u16_len(sl->buf) * 2u; return 1;
    }
    if (sl->mode == M3_SLOT_DECOR) {
        const uint16_t *t = 0, *h = 0;
        if (!fx_z63_menu3_lookup_text_override ||
            !fx_z63_menu3_lookup_text_override(sl->group, sl->page_id, sl->stock_row_id, li, &t, &h))
            { *text = u""; *bytes = 0u; return 1; }
        if (sub == 1u) {
            uint32_t n = m3_append_u16(sl->help, FX_Z63_MENU3_HELP_UTF16, 0u, h ? h : u"");
            *text = sl->help; *bytes = n * 2u; return 1;
        }
        uint32_t pos = m3_append_u16(sl->buf, 64u, 0u, t ? t : u"");
        m3_append_badge(sl->buf, &pos, sl->group, sl->page_id, sl->stock_row_id);
        *text = sl->buf; *bytes = m3_u16_len(sl->buf) * 2u; return 1;
    }
    FxZ63Menu3RenderRow rr;
    if (!fx_z63_menu3_get_row || !fx_z63_menu3_get_row(sl->handle, &rr))
        { *text = u""; *bytes = 0u; return 1; }
    if (sub == 1u) {
        /* rr is a stack snapshot. The renderer consumes the text after return. */
        const uint16_t *h = rr.help[li][0] ? rr.help[li] : rr.help[0];
        uint32_t n = m3_append_u16(sl->help, FX_Z63_MENU3_HELP_UTF16, 0u, h);
        *text = sl->help; *bytes = n * 2u; return 1;
    }
    m3_format_row_label(&rr, li, sl->mode, sl->buf);
    *text = sl->buf; *bytes = m3_u16_len(sl->buf) * 2u;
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

int fx_z63_m3_proj_has_content(uint32_t g, uint32_t p) { return fx_z63_menu3_has_page_content ? fx_z63_menu3_has_page_content(g, p) : 0; }
int fx_z63_m3_proj_has_parent_cond(uint32_t g, uint32_t p) { return fx_z63_menu3_has_parent_cond ? fx_z63_menu3_has_parent_cond(g, p) : 0; }
uint32_t fx_z63_m3_proj_take_dirty(void) { return fx_z63_menu3_take_dirty ? fx_z63_menu3_take_dirty() : 0u; }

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
    for (uint32_t n = 0u; n < FX_NATIVE_EVENTS; ++n) {
        st->wrapped[n] = orig[n];
        uint32_t ev = (uint32_t)(orig[n].event & 0xffffu);
        if (ev == profile->terminal) break;
        if (has_sub && (ev == Z63_VN_EV_RIGHT_0 || ev == Z63_VN_EV_RIGHT_1)) {
            if (!st->orig_cond_sub) st->orig_cond_sub = orig[n].condition;
            st->wrapped[n].condition = (uintptr_t)m3_stock_cond_sub;
            st->wrapped[n].callback = (uintptr_t)fx_z63_m3_proj_stock_right;
            st->wrapped[n].next = Z63_PAGE_OWN;
        } else if ((has_mutex || has_state) && m3_is_sel_event(ev, profile) &&
                   (orig[n].callback != 0u || orig[n].next != profile->stay)) {
            if (!st->orig_cond_sel) st->orig_cond_sel = orig[n].condition;
            st->wrapped[n].condition = (uintptr_t)m3_stock_cond_sel;
        }
    }
    return (uintptr_t)st->wrapped;
}

static void m3_decorate_stock_rows(uint32_t group, uint32_t id, FxNativeRow *dst_rows,
                                   uintptr_t *dst_events, uint32_t total,
                                   const uint32_t *m3_opt_ids, uint32_t m3_opt_n,
                                   const FxNativeMenuProfile *profile, int preserve_base) {
    int has_mutex = fx_z63_menu3_has_mutex_on_page ? fx_z63_menu3_has_mutex_on_page(group, id) : 0;
    for (uint32_t i = 0u; i < total; ++i) {
        uint32_t rid = dst_rows[i].word[6];
        if (rid >= Z63_ROW_M2_BASE) continue;
        int is_m3_opt = 0;
        for (uint32_t j = 0u; j < m3_opt_n; ++j)
            if (m3_opt_ids[j] == rid) { is_m3_opt = 1; break; }
        const uint16_t *t = 0, *h = 0;
        if (fx_z63_menu3_lookup_text_override &&
            fx_z63_menu3_lookup_text_override(group, id, rid, 0u, &t, &h)) {
            uint32_t rs = m3_alloc_stock_slot(group, id, rid);
            if (rs < Z63_M3_RENDER_SLOTS) {
                dst_rows[i].word[0] = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
                if (h && h[0]) dst_rows[i].word[1] = dst_rows[i].word[0] + 1u;
            }
        }
        /* Native override pages own their event table. Only the projected labels can change. */
        if (preserve_base) continue;
        int vis = 1, en = 1;
        int has_state = fx_z63_menu3_lookup_row_state &&
                        fx_z63_menu3_lookup_row_state(group, id, rid, &vis, &en);
        uint32_t tk = 0u, th = 0u; uint64_t tok = 0u;
        int has_sub = fx_z63_menu3_lookup_subpage &&
                      fx_z63_menu3_lookup_subpage(group, id, rid, &tk, &th, &tok);
        int wrap_mutex = has_mutex && !is_m3_opt;
        if (wrap_mutex || has_state || has_sub)
            dst_events[i] = m3_wrap_stock_events(group, id, rid, dst_events[i],
                                                 wrap_mutex, has_state, has_sub, profile);
    }
}

uint32_t fx_z63_m3_proj_splice_rows(uint32_t group, uint32_t id,
                                    const FxNativeRow *tmpl, FxNativeRow *dst_rows,
                                    uintptr_t *dst_events, uint32_t *total_io, uint32_t cap,
                                    const FxNativeMenuProfile *profile, uintptr_t handlers[3],
                                    int preserve_base) {
    if (!tmpl || !dst_rows || !dst_events || !total_io || !handlers) return 0u;
    uint32_t total = *total_io, m3_opt_ids[12], m3_opt_n = 0u, placed = 0u;
    uint32_t base_ids[64], base_id_n = total < 64u ? total : 64u;
    for (uint32_t i = 0u; i < base_id_n; ++i) base_ids[i] = dst_rows[i].word[6];
    FxNativeRow stock_row0 = total ? dst_rows[0] : *tmpl;
    uintptr_t stock_ev0 = total ? dst_events[0] : 0u;
    FxZ63Menu3ProjectionRow m3_rows[12];
    uint32_t n = fx_z63_menu3_projection_rows ? fx_z63_menu3_projection_rows(group, id, m3_rows, 12u) : 0u;
    for (uint32_t i = 0u; i < n && total < cap; ++i) {
        const FxZ63Menu3ProjectionRow *rr = &m3_rows[i];
        if ((rr->kind == FX_Z63_MENU3_INSERT_ROW || rr->kind == FX_Z63_MENU3_VALUE_SLIDER) &&
            fx_z63_menu3_row_targets_own_page &&
            fx_z63_menu3_row_targets_own_page(rr->handle, base_ids, base_id_n)) continue;
        /* Override pages (e.g. 0x116/0x117) already hold pre-built MUTEX rows. */
        if (rr->kind == FX_Z63_MENU3_MUTEX_OPTION && rr->position) {
            if (m3_opt_n < 12u) m3_opt_ids[m3_opt_n++] = rr->position;
            if (m3_row_exists(dst_rows, total, rr->position)) continue;
        }
        uint32_t rs = m3_alloc_render_slot(rr->handle, group, id);
        if (rs >= Z63_M3_RENDER_SLOTS) continue;
        uint32_t link = m3_row_link_kind(rr->kind, rr->control);
        int is_native_mutex = !preserve_base && rr->kind == FX_Z63_MENU3_MUTEX_OPTION;
        FxNativeRow r = is_native_mutex ? stock_row0 : *tmpl;
        r.word[0] = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
        r.word[1] = r.word[0] + 1u; r.word[2] = 65535u;
        if (is_native_mutex) {
            if (rr->value) r.word[4] |= 0x40u;
            else r.word[4] &= ~0x40u;
        } else {
            r.word[4] = (r.word[4] & ~0xc1u) | (link ? 0x40u : 0u);
        }
        r.word[6] = Z63_ROW_M3_BASE + rs;
        uintptr_t evp = is_native_mutex
            ? fx_z63_m3_proj_radio_events(group, id, stock_ev0, profile,
                                          (rr->flags & FX_Z63_M3_FLAG_NO_BACK) != 0u)
            : 0u;
        if (!evp) evp = handlers[link];
        uint32_t pos = fx_z63_m3_proj_find_splice_pos(rr, dst_rows, total, preserve_base);
        if (pos < total) {
            memmove(&dst_rows[pos + 1u], &dst_rows[pos], (total - pos) * sizeof(FxNativeRow));
            memmove(&dst_events[pos + 1u], &dst_events[pos], (total - pos) * sizeof(uintptr_t));
        }
        dst_rows[pos] = r; dst_events[pos] = evp;
        uint32_t op = evp && (!preserve_base || rr->kind != FX_Z63_MENU3_MUTEX_OPTION) &&
                      (rr->kind != FX_Z63_MENU3_LIST_EXTEND || rr->anchor_row_id == FX_Z63_M3_LIST_GENERIC)
                      ? 1u << (rr->kind - 1u) : 0u;
        s_projected[rs] = (M3ProjectedOp){(id << 16) | group, op};
        ++total; ++placed;
    }
    m3_decorate_stock_rows(group, id, dst_rows, dst_events, total, m3_opt_ids, m3_opt_n, profile, preserve_base);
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
    *text = s ? s : u""; *bytes = m3_u16_len(*text) * 2u;
    return 1u;
}
int fx_z63_m3_proj_list_meta(uint32_t h, uint32_t *t, uint32_t *s) { return fx_z63_menu3_get_list_meta ? fx_z63_menu3_get_list_meta(h, t, s) : 0; }
int fx_z63_m3_proj_list_pick(uint32_t h, uint32_t i) { return fx_z63_menu3_pick_list_item ? fx_z63_menu3_pick_list_item(h, i) : 0; }
