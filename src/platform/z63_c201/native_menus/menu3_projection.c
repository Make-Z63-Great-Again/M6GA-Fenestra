/* Integration bridge binding z63.menu v3 declarative primitives into
 * Nikon native projected pages, OWN_PAGE co-attached submenus, and text lookup.
 * PIE-safe, zero raw firmware addresses, zero heap allocation. */
#include "../z63_features.h"
#include "menu3_registry.h"
#include "video_native_pages_addrs.h"
#include "fenestra_memory.h"

#pragma weak fx_z63_menu3_lookup_mutex_by_option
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

typedef struct {
    uint32_t handle;
    uint32_t group;
    uint32_t page_id;
    uint32_t in_use;
    uint16_t buf[64];
    uint16_t help[FX_Z63_MENU3_HELP_UTF16];
} M3RenderSlot;

static M3RenderSlot s_render[Z63_M3_RENDER_SLOTS];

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

static uint32_t m3_alloc_render_slot(uint32_t handle, uint32_t group, uint32_t page_id) {
    for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i) {
        if (s_render[i].in_use && s_render[i].handle == handle) return i;
    }
    for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i) {
        if (!s_render[i].in_use) {
            s_render[i].in_use = 1u;
            s_render[i].handle = handle;
            s_render[i].group = group;
            s_render[i].page_id = page_id;
            return i;
        }
    }
    for (uint32_t i = 0u; i < Z63_M3_RENDER_SLOTS; ++i) {
        FxZ63Menu3RenderRow old;
        if (s_render[i].group != group || s_render[i].page_id != page_id ||
            (fx_z63_menu3_get_row && !fx_z63_menu3_get_row(s_render[i].handle, &old))) {
            s_render[i].in_use = 1u;
            s_render[i].handle = handle;
            s_render[i].group = group;
            s_render[i].page_id = page_id;
            return i;
        }
    }
    return UINT32_MAX;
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

/* The three native grade rows are clones of HQ until all of one owner's
 * choices supply their own text. Never offer three identical HQ labels. */
int fx_z63_m3_proj_grade_labels(FxNativeRow *rows, uint32_t group_key) {
    if (!rows || !fx_z63_menu3_lookup_mutex_by_option) return 0;
    uint64_t token = 0u;
    uint32_t tid[3];
    for (uint32_t i = 0; i < 3u; ++i) {
        FxZ63Menu3RenderRow option;
        if (!fx_z63_menu3_lookup_mutex_by_option(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, group_key,
                                                Z63_VN_FILE_EXTRA_BASE + i, &option) ||
            !option.visible || !option.enabled || !option.title[0][0] || !option.help[0][0] ||
            !option.token || (i && option.token != token)) return 0;
        token = option.token;
        uint32_t slot = m3_alloc_render_slot(option.handle, option.group, option.page_id);
        if (slot >= Z63_M3_RENDER_SLOTS) return 0;
        tid[i] = Z63_TEXT_M3_BASE + slot * Z63_TEXT_M3_STRIDE;
    }
    for (uint32_t i = 0; i < 3u; ++i) {
        rows[i].word[0] = tid[i];
        rows[i].word[1] = tid[i] + 1u;
    }
    return 1;
}

int fx_z63_m3_proj_is_row(uint32_t row_id) {
    return row_id >= Z63_ROW_M3_BASE && row_id < Z63_ROW_M3_BASE + Z63_M3_RENDER_SLOTS;
}

int fx_z63_m3_proj_enabled(uint32_t row_id, int *enabled) {
    if (!fx_z63_m3_proj_is_row(row_id) || !enabled) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    *enabled = 0;
    if (!s_render[idx].in_use) return 1;
    if (fx_z63_menu3_is_row_active) {
        int vis = 0;
        (void)fx_z63_menu3_is_row_active(s_render[idx].handle, &vis, enabled);
        return vis ? 1 : 0;
    }
    if (!fx_z63_menu3_get_row) return 1;
    FxZ63Menu3RenderRow rr;
    if (fx_z63_menu3_get_row(s_render[idx].handle, &rr))
        *enabled = rr.visible && rr.enabled &&
                   (rr.kind == FX_Z63_MENU3_VALUE_SLIDER || rr.control != 4u);
    return 1;
}

int fx_z63_m3_proj_action(uint32_t row_id) {
    if (!fx_z63_m3_proj_is_row(row_id) || !fx_z63_menu3_dispatch_row_action) return 0;
    uint32_t idx = row_id - Z63_ROW_M3_BASE;
    if (!s_render[idx].in_use) return 0;
    if (fx_z63_menu3_get_row) {
        FxZ63Menu3RenderRow rr;
        if (fx_z63_menu3_get_row(s_render[idx].handle, &rr) && rr.control == 5u) {
            FxZ63FeatureState *fs = fx_z63_fs(fx_port_state());
            if (fs) {
                fs->menu2.own_origin = (rr.page_id << 16) | rr.group;
                fs->menu2.own_parent_row = 0u;
                fs->menu2.own_page_owner = rr.owner;
                fs->menu2.own_title_id = (uint16_t)(Z63_TEXT_M3_BASE + idx * Z63_TEXT_M3_STRIDE);
                fs->menu_page[7] = 0u;
            }
        }
    }
    return fx_z63_menu3_dispatch_row_action(s_render[idx].handle);
}

int fx_z63_m3_proj_resolve_text(uint32_t off, uint32_t li,
                                const uint16_t **text, uint32_t *bytes) {
    if (off < Z63_TEXT_M3_OFFSET ||
        off >= Z63_TEXT_M3_OFFSET + Z63_M3_RENDER_SLOTS * Z63_TEXT_M3_STRIDE)
        return 0;
    uint32_t idx = (off - Z63_TEXT_M3_OFFSET) / Z63_TEXT_M3_STRIDE;
    uint32_t sub = (off - Z63_TEXT_M3_OFFSET) % Z63_TEXT_M3_STRIDE;
    if (!s_render[idx].in_use || !fx_z63_menu3_get_row) {
        *text = u""; *bytes = 0u; return 1;
    }
    FxZ63Menu3RenderRow rr;
    if (!fx_z63_menu3_get_row(s_render[idx].handle, &rr)) {
        *text = u""; *bytes = 0u; return 1;
    }
    if (sub == 1u) {
        const uint16_t *h = rr.help[li][0] ? rr.help[li] : rr.help[0];
        /* rr is a stack snapshot. The renderer consumes the text after return. */
        uint16_t *help = s_render[idx].help;
        uint32_t n = m3_append_u16(help, FX_Z63_MENU3_HELP_UTF16, 0u, h);
        *text = help; *bytes = n * 2u;
        return 1;
    }
    uint16_t *buf = s_render[idx].buf;
    const uint16_t *t = rr.title[li][0] ? rr.title[li] : rr.title[0];
    uint32_t pos = m3_append_u16(buf, 64u, 0u, t);
    if (rr.kind == FX_Z63_MENU3_VALUE_SLIDER) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_i32(buf, 64u, pos, rr.value);
        if (rr.unit[0]) pos = m3_append_u16(buf, 64u, pos, rr.unit);
    } else if (rr.control == 1u) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_u16(buf, 64u, pos, rr.value ? (li ? u"開啟" : u"开启") : (li ? u"關閉" : u"关闭"));
    } else if ((rr.control == 2u || rr.control == 6u || rr.control == 4u) &&
               (uint32_t)rr.value < rr.option_count && rr.options[rr.value][0]) {
        pos = m3_append_u16(buf, 64u, pos, u": ");
        pos = m3_append_u16(buf, 64u, pos, rr.options[rr.value]);
    }
    uint16_t badge[FX_Z63_MENU3_LIST_LABEL_UTF16];
    if (fx_z63_menu3_lookup_badge &&
        fx_z63_menu3_lookup_badge(rr.group, rr.page_id, rr.anchor_row_id, badge) && badge[0]) {
        pos = m3_append_u16(buf, 64u, pos, u" [");
        pos = m3_append_u16(buf, 64u, pos, badge);
        pos = m3_append_u16(buf, 64u, pos, u"]");
    }
    (void)pos;
    uint32_t len = 0u;
    while (buf[len]) ++len;
    *text = buf; *bytes = len * 2u;
    return 1;
}

void fx_z63_m3_proj_notify_page(uint32_t group, uint32_t page_id, int enter) {
    if (fx_z63_menu3_notify_page) fx_z63_menu3_notify_page(group, page_id, enter);
}

int fx_z63_m3_proj_has_content(uint32_t group, uint32_t page_id) {
    return fx_z63_menu3_has_page_content ? fx_z63_menu3_has_page_content(group, page_id) : 0;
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
            fx_z63_menu3_has_child_for_row(group, page_id, row_id)) {
            (void)fx_native_row_arrow(hal->ui.visibility, page, row_id, 1);
        }
    }
}

uint32_t fx_z63_m3_proj_take_dirty(void) {
    return fx_z63_menu3_take_dirty ? fx_z63_menu3_take_dirty() : 0u;
}

uint32_t fx_z63_m3_proj_append_rows(uint32_t group, uint32_t id, uint32_t parent_row,
                                    const FxNativeRow *tmpl, FxNativeRow *dst_rows,
                                    uintptr_t *dst_events, uintptr_t handler,
                                    uintptr_t subpage_handler, uint32_t cap) {
    if (!tmpl || !dst_rows || !dst_events || !cap) return 0u;
    FxZ63Menu3RenderRow m3_rows[12];
    uint32_t limit = cap < 12u ? cap : 12u;
    uint32_t n = fx_z63_m3_proj_collect(group, id, parent_row, m3_rows, limit);
    uint32_t placed = 0u;
    for (uint32_t i = 0u; i < n; ++i) {
        uint32_t rs = m3_alloc_render_slot(m3_rows[i].handle, group, id);
        if (rs >= Z63_M3_RENDER_SLOTS) continue;
        int is_sub = (m3_rows[i].kind == FX_Z63_MENU3_INSERT_ROW && m3_rows[i].control == 5u && subpage_handler);
        FxNativeRow r = *tmpl;
        r.word[0] = Z63_TEXT_M3_BASE + rs * Z63_TEXT_M3_STRIDE;
        r.word[1] = r.word[0] + 1u;
        r.word[2] = 65535u;
        r.word[4] = (r.word[4] & ~0xc1u) | (is_sub ? 0x40u : 0u);
        r.word[6] = Z63_ROW_M3_BASE + rs;
        dst_rows[placed] = r;
        dst_events[placed] = is_sub ? subpage_handler : handler;
        ++placed;
    }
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
