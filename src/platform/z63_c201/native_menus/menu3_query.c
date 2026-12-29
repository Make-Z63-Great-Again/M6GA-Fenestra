/* Query & runtime dispatch helpers for z63.menu v3 native page renderers.
 * PIE-safe, zero heap allocation, zero raw firmware addresses, lock-protected. */
#include "menu3_internal.h"
#include "nraw_menu_commit.h"

static void fill_render_row(const M3Slot *s, FxZ63Menu3RenderRow *out) {
    memset(out, 0, sizeof(*out));
    out->handle = s->handle;
    out->kind = s->kind;
    out->owner = s->owner;
    out->generation = s->generation;
    out->token = s->token;
    out->group = s->group;
    out->page_id = s->page_id;
    out->anchor_row_id = s->key0;
    out->position = s->key1;
    out->control = s->control;
    out->order = s->order;
    out->value = s->value;
    out->min_val = s->min_val;
    out->max_val = s->max_val;
    out->step = s->step;
    out->visible = s->visible;
    out->enabled = s->enabled;
    out->flags = s->flags;
    out->active = s->active;
    out->splice_anchor = s->splice_anchor;
    memcpy(out->id, s->id, sizeof(out->id));
    memcpy(out->badge, s->badge, sizeof(out->badge));
    memcpy(out->title, s->title, sizeof(out->title));
    memcpy(out->help, s->help, sizeof(out->help));
    memcpy(out->unit, s->unit, sizeof(out->unit));
    if (s->kind == FX_Z63_MENU3_INSERT_ROW && s->extra_idx < M3_MAX_EXTRAS) {
        const M3InsertExtra *ex = &fxi_m3_tab.extras[s->extra_idx];
        out->option_count = ex->option_count;
        memcpy(out->options, ex->options, sizeof(out->options));
    } else if (s->kind == FX_Z63_MENU3_LIST_EXTEND && s->list_idx < M3_MAX_LISTS) {
        out->option_count = fxi_m3_tab.lists[s->list_idx].total;
    }
}

static int conds_mention_parent(const FxZ63Menu3Cond c[FX_Z63_MENU3_COND_MAX], uint32_t parent_id) {
    for (uint32_t i = 0u; i < FX_Z63_MENU3_COND_MAX; ++i) {
        if (c[i].kind == FX_Z63_M3_COND_PARENT_ROW_EQ && !(c[i].flags & FX_Z63_M3_COND_NOT) &&
            c[i].value == parent_id)
            return 1;
    }
    return 0;
}

static int conds_have_any_parent(const FxZ63Menu3Cond c[FX_Z63_MENU3_COND_MAX]) {
    for (uint32_t i = 0u; i < FX_Z63_MENU3_COND_MAX; ++i) {
        if (c[i].kind == FX_Z63_M3_COND_PARENT_ROW_EQ) return 1;
    }
    return 0;
}

static void insert_sorted_row(const M3Slot *s, FxZ63Menu3RenderRow *out, uint32_t *n, uint32_t cap) {
    uint32_t pos = *n;
    while (pos > 0u && s->order < out[pos - 1u].order) {
        if (pos < cap) out[pos] = out[pos - 1u];
        --pos;
    }
    if (pos < cap) fill_render_row(s, &out[pos]);
    if (*n < cap) ++(*n);
}

uint32_t fx_z63_menu3_collect_inserted(uint32_t g, uint32_t p,
                                       FxZ63Menu3RenderRow *out, uint32_t cap) {
    if (!out || !cap || !fxi_m3_lock()) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p) continue;
        if (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER) continue;
        if (!fxi_m3_eval_conds_locked(s->cond)) continue;
        insert_sorted_row(s, out, &n, cap);
    }
    fxi_m3_unlock();
    return n;
}

/* Mount all possible links once. Visibility and click admission use the current parent. */
uint32_t fx_z63_menu3_page_links(uint32_t g, uint32_t p, FxZ63Menu3Link *out, uint32_t cap) {
    if (!out || !cap || !fxi_m3_lock()) return 0;
    uint32_t n = 0;
    for (uint32_t i = 0; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p ||
            (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER)) continue;
        uint32_t pos = n;
        while (pos && s->order < out[pos - 1].order) {
            if (pos < cap) out[pos] = out[pos - 1];
            --pos;
        }
        if (pos < cap) out[pos] = (FxZ63Menu3Link){s->handle,
            s->kind == FX_Z63_MENU3_INSERT_ROW && s->control == 5u, s->order};
        if (n < cap) ++n;
    }
    fxi_m3_unlock();
    return n;
}

uint32_t fx_z63_menu3_projection_rows(uint32_t g, uint32_t p, FxZ63Menu3ProjectionRow *out, uint32_t cap) {
    if (!cap || !fxi_m3_lock()) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p) continue;
        if (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER &&
            s->kind != FX_Z63_MENU3_MUTEX_OPTION && s->kind != FX_Z63_MENU3_LIST_EXTEND) continue;
        if (out) {
            uint32_t pos = n;
            while (pos && s->order < out[pos - 1u].order) {
                if (pos < cap) out[pos] = out[pos - 1u];
                --pos;
            }
            if (pos < cap) out[pos] = (FxZ63Menu3ProjectionRow){
                s->handle, s->kind, s->key0, s->key1, s->control, s->flags,
                s->splice_anchor, s->order, s->value};
        }
        if (n < cap) ++n;
    }
    fxi_m3_unlock();
    return n;
}

uint32_t fx_z63_menu3_collect_page_slots(uint32_t g, uint32_t p,
                                         FxZ63Menu3RenderRow *out, uint32_t cap) {
    if (!out || !cap || !fxi_m3_lock()) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p) continue;
        if (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER &&
            s->kind != FX_Z63_MENU3_MUTEX_OPTION && s->kind != FX_Z63_MENU3_LIST_EXTEND) continue;
        insert_sorted_row(s, out, &n, cap);
    }
    fxi_m3_unlock();
    return n;
}

uint32_t fx_z63_menu3_collect_for_parent(uint32_t g, uint32_t p, uint32_t parent_row_id,
                                         FxZ63Menu3RenderRow *out, uint32_t cap) {
    if (!out || !cap || !parent_row_id) return 0u;
    if (!fxi_m3_lock()) return UINT32_MAX; /* Retry, do not replace retained rows. */
    uint32_t saved = fxi_m3_tab.parent_row_id;
    fxi_m3_tab.parent_row_id = parent_row_id;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p) continue;
        if (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER) continue;
        if (!conds_have_any_parent(s->cond)) continue;
        if (!fxi_m3_eval_conds_locked(s->cond)) continue;
        insert_sorted_row(s, out, &n, cap);
    }
    fxi_m3_tab.parent_row_id = saved;
    fxi_m3_unlock();
    return n;
}

uint32_t fx_z63_menu3_collect_mutex(uint32_t g, uint32_t p, uint32_t group_key,
                                    FxZ63Menu3RenderRow *out, uint32_t cap) {
    if (!out || !cap || !fxi_m3_lock()) return 0u;
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->kind != FX_Z63_MENU3_MUTEX_OPTION ||
            s->group != g || s->page_id != p || s->key0 != group_key) continue;
        if (!fxi_m3_eval_conds_locked(s->cond)) continue;
        insert_sorted_row(s, out, &n, cap);
    }
    fxi_m3_unlock();
    return n;
}

int fx_z63_menu3_lookup_mutex_by_option(uint32_t g, uint32_t p, uint32_t group_key,
                                        uint32_t option_id, FxZ63Menu3MutexLabel *out) {
    if (!fxi_m3_lock()) return 0;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, group_key, option_id);
    int ok = (s && fxi_m3_eval_conds_locked(s->cond)) ? 1 : 0;
    if (ok && out) *out = (FxZ63Menu3MutexLabel){s->token, s->handle,
        s->visible && s->enabled && s->title[0][0], s->help[0][0] != 0u};
    fxi_m3_unlock();
    return ok;
}

int fx_z63_menu3_handle_retired(uint32_t handle) {
    if (!handle || !fxi_m3_lock()) return 0;
    int retired = 1;
    for (uint32_t i = 0; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->handle == handle) { retired = 0; break; }
    }
    fxi_m3_unlock();
    return retired;
}

int fx_z63_menu3_get_row(uint32_t handle, FxZ63Menu3RenderRow *out) {
    if (!handle || !out || !fxi_m3_lock()) return 0;
    int found = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->handle == handle) {
            fill_render_row(s, out);
            found = 1;
            break;
        }
    }
    fxi_m3_unlock();
    return found;
}

int fx_z63_menu3_is_row_active(uint32_t handle, int *visible, int *enabled) {
    if (!handle || !fxi_m3_lock()) return 0;
    int active = 0;
    if (visible) *visible = 0;
    if (enabled) *enabled = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->handle == handle) {
            int ok = fxi_m3_eval_conds_locked(s->cond);
            if (s->kind == FX_Z63_MENU3_MUTEX_OPTION) {
                active = ok && s->visible;
                if (visible) *visible = active;
                if (enabled) *enabled = active && s->enabled;
            } else if (s->kind == FX_Z63_MENU3_LIST_EXTEND) {
                active = ok && s->visible;
                if (visible) *visible = active;
                if (enabled) *enabled = active && s->enabled && s->list_idx < M3_MAX_LISTS &&
                                        fxi_m3_tab.lists[s->list_idx].total > 0u;
            } else {
                active = ok && s->visible;
                if (visible) *visible = active;
                if (enabled) *enabled = active && s->enabled &&
                    (s->kind == FX_Z63_MENU3_VALUE_SLIDER || s->control != 4u);
            }
            break;
        }
    }
    fxi_m3_unlock();
    return active;
}

static int dispatch_row_action(uint32_t handle, int defer_refresh) {
    if (!handle || !fxi_m3_lock()) return 0;
    int sent = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->handle != handle) continue;
        if (!fxi_m3_eval_conds_locked(s->cond) || !s->enabled || !s->visible) break;
        if (s->kind == FX_Z63_MENU3_MUTEX_OPTION) {
            int committed = nraw_confirm_option(s);
            if (!committed) break;
            for (uint32_t j = 0u; j < M3_MAX_BINDINGS; ++j) {
                M3Slot *sib = &fxi_m3_tab.slots[j];
                if (sib->in_use && sib->kind == FX_Z63_MENU3_MUTEX_OPTION &&
                    sib->group == s->group && sib->page_id == s->page_id && sib->key0 == s->key0) {
                    sib->active = 0u;
                    if (committed == FX_VIDEO_MENU_COMMITTED) sib->native_confirmed = 1u;
                }
            }
            s->active = 1u;
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_MUTEX_SELECT,
                           s->group, s->page_id, s->key1, 1u);
            sent = 1;
            break;
        }
        if (s->kind == FX_Z63_MENU3_VALUE_SLIDER) {
            int32_t next = s->value + s->step;
            if (next > s->max_val) next = s->min_val;
            s->value = next;
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_SLIDER_CHANGE,
                           s->group, s->page_id, 0u, (uint32_t)next);
            sent = 1;
            break;
        }
        if (s->kind != FX_Z63_MENU3_INSERT_ROW) break;
        if (s->control == 4u) break; /* STATUS is read-only */
        if (s->control == 1u) {
            s->value = s->value ? 0 : 1;
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_TOGGLE,
                           s->group, s->page_id, s->key0, (uint32_t)s->value);
        } else if (s->control == 2u) {
            uint32_t cnt = s->extra_idx < M3_MAX_EXTRAS ? fxi_m3_tab.extras[s->extra_idx].option_count : 0u;
            if (cnt > 1u) s->value = (int32_t)(((uint32_t)s->value + 1u) % cnt);
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_CHOICE,
                           s->group, s->page_id, s->key0, (uint32_t)s->value);
        } else if (s->control == 5u) {
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_SUBPAGE_ENTER,
                           s->group, s->page_id, s->key0, (uint32_t)s->value);
        } else {
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_ROW_CLICK,
                           s->group, s->page_id, s->key0, (uint32_t)s->value);
        }
        sent = 1;
        break;
    }
    if (sent && defer_refresh) fxi_m3_tab.dirty = 1u;
    fxi_m3_unlock();
    return sent;
}

int fx_z63_menu3_dispatch_row_action(uint32_t handle) {
    return dispatch_row_action(handle, 1);
}

int fx_z63_menu3_dispatch_own_action(uint32_t handle) {
    return dispatch_row_action(handle, 0);
}

int fx_z63_menu3_has_page_content(uint32_t g, uint32_t p) {
    if (!fxi_m3_lock()) return 0;
    int hit = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p) continue;
        if (s->kind == FX_Z63_MENU3_INSERT_ROW || s->kind == FX_Z63_MENU3_VALUE_SLIDER ||
            s->kind == FX_Z63_MENU3_MUTEX_OPTION || s->kind == FX_Z63_MENU3_ATTACH_SUBPAGE ||
            s->kind == FX_Z63_MENU3_OVERRIDE_TEXT || s->kind == FX_Z63_MENU3_ROW_STATE ||
            s->kind == FX_Z63_MENU3_BADGE_BIND || s->kind == FX_Z63_MENU3_LIST_EXTEND) {
            hit = 1;
            break;
        }
    }
    fxi_m3_unlock();
    return hit;
}

uint32_t fx_z63_menu3_has_child_for_row(uint32_t g, uint32_t p, uint32_t stock_row_id) {
    if (!stock_row_id || !fxi_m3_lock()) return 0u;
    uint32_t mask = 0u;
    M3Slot *sub = fxi_m3_find_excl(FX_Z63_MENU3_ATTACH_SUBPAGE, g, p, stock_row_id, 0u);
    if (sub && fxi_m3_eval_conds_locked(sub->cond)) mask |= 1u;
    uint32_t saved = fxi_m3_tab.parent_row_id;
    fxi_m3_tab.parent_row_id = stock_row_id;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->group != g || s->page_id != p) continue;
        if (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER) continue;
        if (conds_mention_parent(s->cond, stock_row_id) && fxi_m3_eval_conds_locked(s->cond)) {
            mask |= 2u;
            break;
        }
    }
    fxi_m3_tab.parent_row_id = saved;
    fxi_m3_unlock();
    return mask;
}

int fx_z63_menu3_lookup_imenu(uint32_t imenu_page, uint32_t slot_index,
                              uint32_t *target_kind, uint32_t *target_handle,
                              uint64_t *owner_token) {
    if (!fxi_m3_lock()) return 0;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_IMENU_BIND, imenu_page, slot_index, 0u, 0u);
    int ok = (s && fxi_m3_eval_conds_locked(s->cond)) ? 1 : 0;
    if (ok) {
        if (target_kind) *target_kind = (uint32_t)s->value;
        if (target_handle) *target_handle = (uint32_t)s->order;
        if (owner_token) *owner_token = s->token;
    }
    fxi_m3_unlock();
    return ok;
}

int fx_z63_menu3_dispatch_imenu(uint32_t imenu_page, uint32_t slot_index) {
    if (!fxi_m3_lock()) return 0;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_IMENU_BIND, imenu_page, slot_index, 0u, 0u);
    int ok = (s && fxi_m3_eval_conds_locked(s->cond)) ? 1 : 0;
    if (ok) {
        fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_ROW_CLICK,
                       imenu_page, slot_index, (uint32_t)s->value, (uint32_t)s->order);
        fxi_m3_tab.dirty = 1u;
    }
    fxi_m3_unlock();
    return ok;
}

void fx_z63_menu3_set_parent_row(uint32_t row_id) {
    if (!fxi_m3_lock()) return;
    fxi_m3_tab.parent_row_id = row_id;
    fxi_m3_unlock();
}

uint32_t fx_z63_menu3_get_parent_row(void) {
    if (!fxi_m3_lock()) return 0u;
    uint32_t r = fxi_m3_tab.parent_row_id;
    fxi_m3_unlock();
    return r;
}

uint32_t fx_z63_menu3_take_dirty(void) {
    if (!fxi_m3_lock()) return 0u;
    uint32_t d = fxi_m3_tab.dirty;
    fxi_m3_tab.dirty = 0u;
    fxi_m3_unlock();
    return d;
}

int fx_z63_menu3_has_mutex_on_page(uint32_t g, uint32_t p) {
    if (!fxi_m3_lock()) return 0;
    int hit = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->kind == FX_Z63_MENU3_MUTEX_OPTION && s->group == g && s->page_id == p) {
            hit = 1; break;
        }
    }
    fxi_m3_unlock();
    return hit;
}

int fx_z63_menu3_notify_stock_pick(uint32_t g, uint32_t p, uint32_t stock_row_id) {
    if (!fxi_m3_lock()) return 0;
    int committed = nraw_confirm_stock(g, p, stock_row_id);
    if (!committed) { fxi_m3_unlock(); return -1; }
    int sent = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->kind != FX_Z63_MENU3_MUTEX_OPTION || s->group != g || s->page_id != p)
            continue;
        if (committed == FX_VIDEO_MENU_COMMITTED && s->key0 == Z63_NRAW_MENU_KEY)
            s->native_confirmed = 1u;
        if (s->active) {
            s->active = 0u;
            fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_STOCK_SELECT, g, p, stock_row_id,
                           (s->flags & FX_Z63_M3_FLAG_KEEP_GATE) ? 1u : 0u);
            fxi_m3_tab.dirty = 1u;
            ++sent;
        }
    }
    fxi_m3_unlock();
    return sent;
}

int fx_z63_menu3_has_parent_cond(uint32_t g, uint32_t p) {
    if (!fxi_m3_lock()) return 0;
    int hit = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->group == g && s->page_id == p && conds_have_any_parent(s->cond)) {
            hit = 1; break;
        }
    }
    fxi_m3_unlock();
    return hit;
}

int fx_z63_menu3_row_targets_own_page(uint32_t handle, const uint32_t *page_row_ids, uint32_t count) {
    if (!handle || !page_row_ids || !count || !fxi_m3_lock()) return 0;
    int own = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->handle != handle) continue;
        if (s->kind != FX_Z63_MENU3_INSERT_ROW && s->kind != FX_Z63_MENU3_VALUE_SLIDER) break;
        int saw = 0, all_local = 1;
        for (uint32_t k = 0u; k < FX_Z63_MENU3_COND_MAX; ++k) {
            if (s->cond[k].kind != FX_Z63_M3_COND_PARENT_ROW_EQ ||
                (s->cond[k].flags & FX_Z63_M3_COND_NOT)) continue;
            saw = 1;
            int found = 0;
            for (uint32_t r = 0u; r < count; ++r)
                if (page_row_ids[r] == s->cond[k].value) { found = 1; break; }
            if (!found) { all_local = 0; break; }
        }
        own = saw && all_local;
        break;
    }
    fxi_m3_unlock();
    return own;
}

int fx_z63_menu3_get_list_meta(uint32_t handle, uint32_t *total, uint32_t *selected) {
    if (!handle) return 0;
    if (!fxi_m3_lock()) { if (total) *total = UINT32_MAX; return 0; }
    int ok = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->handle == handle && s->kind == FX_Z63_MENU3_LIST_EXTEND &&
            s->list_idx < M3_MAX_LISTS) {
            if (total) *total = fxi_m3_tab.lists[s->list_idx].total;
            if (selected) *selected = (uint32_t)s->value;
            ok = 1; break;
        }
    }
    fxi_m3_unlock();
    return ok;
}

const uint16_t *fx_z63_menu3_list_label_at(uint32_t handle, uint32_t idx) {
    if (!handle || idx >= M3_LIST_CAP || !fxi_m3_lock()) return u"";
    const uint16_t *res = u"";
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->handle == handle && s->kind == FX_Z63_MENU3_LIST_EXTEND &&
            s->list_idx < M3_MAX_LISTS && idx < fxi_m3_tab.lists[s->list_idx].total) {
            res = fxi_m3_tab.lists[s->list_idx].labels[idx];
            break;
        }
    }
    fxi_m3_unlock();
    return res;
}

int fx_z63_menu3_pick_list_item(uint32_t handle, uint32_t idx) {
    if (!handle || !fxi_m3_lock()) return 0;
    int sent = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->handle != handle || s->kind != FX_Z63_MENU3_LIST_EXTEND ||
            s->list_idx >= M3_MAX_LISTS) continue;
        M3List *L = &fxi_m3_tab.lists[s->list_idx];
        if (idx >= L->total || !fxi_m3_eval_conds_locked(s->cond)) break;
        s->value = (int32_t)idx;
        fxi_m3_push_ev(s->token, s->handle, FX_Z63_M3_EV_LIST_PICK,
                       s->group, s->page_id, s->key0, L->values[idx]);
        /* The list callback repaints synchronously. Preserve unrelated notifications. */
        sent = 1; break;
    }
    fxi_m3_unlock();
    return sent;
}
