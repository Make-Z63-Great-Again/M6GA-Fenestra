/* Per-primitive registration validators & writers for z63.menu v3. */
#include "menu3_internal.h"
#include "imenu_strip_addrs.h"
#include "video_native_pages_addrs.h"

/* Registry-only builds have no GUI. Never try to open a page to probe it. */
extern void fx_z63_m3_proj_target(const FxZ63Menu3TargetQuery *, FxZ63Menu3TargetInfo *) __attribute__((weak));

int fxi_m3_valid_native(uint32_t group, uint32_t page_id) {
    /* Reject Extensions category pages (AGENTS.md §0: switches/status only). */
    if (!group || group > 15u || !page_id || page_id > 0xffffu) return 0;
    if (group == 2u && page_id >= 0x7000u && page_id < 0x7080u) return 0;
    return 1;
}

int fxi_m3_valid_conds(const FxZ63Menu3Cond c[FX_Z63_MENU3_COND_MAX]) {
    for (uint32_t i = 0u; i < FX_Z63_MENU3_COND_MAX; ++i)
        if (c[i].kind >= FX_Z63_M3_COND_KIND_COUNT || (c[i].flags & ~3u)) return 0;
    return 1;
}

M3Slot *fxi_m3_alloc_slot(FxPlatformOwner *owner, uint64_t token, uint32_t kind) {
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        if (fxi_m3_tab.slots[i].in_use) continue;
        M3Slot *sl = &fxi_m3_tab.slots[i];
        memset(sl, 0, sizeof(*sl));
        if (!fxi_m3_tab.next_handle) fxi_m3_tab.next_handle = 1u;
        sl->in_use = 1u; sl->kind = kind; sl->handle = fxi_m3_tab.next_handle++;
        sl->owner = owner ? owner->owner : 0u;
        sl->generation = owner ? owner->generation : 0u;
        sl->token = token; sl->visible = sl->enabled = 1u;
        sl->list_idx = M3_NO_INDEX; sl->extra_idx = M3_NO_INDEX;
        return sl;
    }
    return 0;
}

static int ok_hdr(const void *data, uint32_t bytes, uint32_t expect,
                  uint32_t group, uint32_t page_id, int need_native,
                  const FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX]) {
    if (bytes != expect) return 0;
    const uint32_t *h = (const uint32_t *)data;
    if (h[0] != expect || h[1] != FX_Z63_MENU3_VERSION) return 0;
    if (need_native && !fxi_m3_valid_native(group, page_id)) return 0;
    return !cond || fxi_m3_valid_conds(cond);
}

static uint32_t fixed_native_ops(const FxZ63Menu3TargetQuery *r) {
    if (r->group != Z63_VN_MENU_GROUP) return 0u;
    const uint32_t row = r->row_or_slot;
    if (r->page_id == Z63_VN_PAGE_FILE) {
        if (!row) return FX_Z63_M3_CAP_PAGE_HOOK | FX_Z63_M3_CAP_MUTEX_OPTION;
        if (row >= Z63_VN_FILE_EXTRA_BASE && row < Z63_VN_FILE_EXTRA_BASE + 3u)
            return FX_Z63_M3_CAP_MUTEX_OPTION | FX_Z63_M3_CAP_ROW_STATE;
        if (row >= Z63_VN_RATE_BASE && row < Z63_VN_RATE_BASE + Z63_VN_RATE_COUNT)
            return FX_Z63_M3_CAP_MUTEX_OPTION;
        if (row == Z63_VN_FILE_SINGLE_ID) return FX_Z63_M3_CAP_MUTEX_OPTION;
    } else if (r->page_id == Z63_VN_PAGE_TONE) {
        if (!row) return FX_Z63_M3_CAP_PAGE_HOOK | FX_Z63_M3_CAP_MUTEX_OPTION;
        if (row == Z63_VN_TONE_EXTRA_A || row == Z63_VN_TONE_EXTRA_A + 1u ||
            row == Z63_VN_TONE_EXTRA_B || row == Z63_VN_TONE_EXTRA_B2) return FX_Z63_M3_CAP_MUTEX_OPTION;
    }
    return 0u;
}

FxResult fxi_m3_query_target(const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3TargetQuery r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), 0u, 0u, 0, 0)) return FX_ARGUMENT;
    FxZ63Menu3TargetInfo info = {sizeof(info), FX_Z63_MENU3_VERSION, 0u, 0u};
    if (r.scope == FX_Z63_M3_NATIVE_PAGE || r.scope == FX_Z63_M3_NATIVE_ROW) {
        if (!fxi_m3_valid_native(r.group, r.page_id) || (r.scope == FX_Z63_M3_NATIVE_ROW) != (r.row_or_slot != 0u))
            return FX_ARGUMENT;
        info.ops_mask = fixed_native_ops(&r);
        if (info.ops_mask) info.evidence = FX_Z63_M3_EVIDENCE_FIXED;
        if (fx_z63_m3_proj_target) fx_z63_m3_proj_target(&r, &info);
    } else if (r.scope == FX_Z63_M3_IMENU_PAGE || r.scope == FX_Z63_M3_IMENU_SLOT) {
        if (r.group || r.page_id < FX_Z63_M3_IMENU_PHOTO || r.page_id > FX_Z63_M3_IMENU_PLAYBACK ||
            (r.scope == FX_Z63_M3_IMENU_PAGE && r.row_or_slot)) return FX_ARGUMENT;
        /* imenu_strip.c calls dispatch only for a successfully applied extended slot. */
        if (r.page_id == FX_Z63_M3_IMENU_VIDEO && (r.scope == FX_Z63_M3_IMENU_PAGE ||
            (r.row_or_slot >= Z63_IMENU_STOCK_COUNT && r.row_or_slot < Z63_IMENU_MAX_COUNT))) {
            info.evidence = FX_Z63_M3_EVIDENCE_FIXED;
            info.ops_mask = FX_Z63_M3_CAP_IMENU_BIND;
        }
    } else return FX_ARGUMENT;
    memcpy(a->data, &info, sizeof(info));
    a->bytes = sizeof(info);
    return FX_OK;
}

static M3Slot *claim_excl(FxPlatformOwner *own, uint64_t tok, uint32_t op,
                          uint32_t g, uint32_t p, uint32_t k0, uint32_t k1,
                          FxResult *err) {
    M3Slot *dup = fxi_m3_find_excl(op, g, p, k0, k1);
    if (dup && dup->token != tok) { *err = FX_BUSY; return 0; }
    M3Slot *sl = dup ? dup : fxi_m3_alloc_slot(own, tok, op);
    if (!sl) { *err = FX_BUDGET; return 0; }
    sl->group = g; sl->page_id = p; sl->key0 = k0; sl->key1 = k1;
    return sl;
}

static FxResult reg_subpage(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Subpage r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond) || !r.stock_row_id)
        return FX_ARGUMENT;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_ATTACH_SUBPAGE, r.group, r.page_id, r.stock_row_id, 0u, &err);
    if (!sl) return err;
    sl->value = (int32_t)r.target_kind; sl->order = (int32_t)r.target_handle;
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_mutex(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Mutex r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond) || !r.option_id)
        return FX_ARGUMENT;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_MUTEX_OPTION, r.group, r.page_id, r.group_key, r.option_id, &err);
    if (!sl) return err;
    sl->flags = r.flags; sl->order = r.order; sl->value = (int32_t)r.right_subpage_handle;
    sl->splice_anchor = r.anchor_row_id;
    memcpy(sl->id, r.id, sizeof(sl->id)); memcpy(sl->badge, r.badge, sizeof(sl->badge));
    memcpy(sl->title[0], r.title_zh, sizeof(r.title_zh)); memcpy(sl->title[1], r.title_en, sizeof(r.title_en));
    memcpy(sl->help[0], r.help_zh, sizeof(r.help_zh)); memcpy(sl->help[1], r.help_en, sizeof(r.help_en));
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_insert(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Insert r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond) ||
        r.position > FX_Z63_M3_POS_AFTER || r.option_count > FX_Z63_MENU3_OPTIONS)
        return FX_ARGUMENT;
    if (r.control > 7u) return FX_ARGUMENT;
    if ((r.control == 2u || r.control == 6u) && r.option_count && r.value >= r.option_count)
        return FX_ARGUMENT;
    M3Slot *sl = fxi_m3_find_by_id(tok, FX_Z63_MENU3_INSERT_ROW, r.id);
    if (!sl) {
        sl = fxi_m3_alloc_slot(own, tok, FX_Z63_MENU3_INSERT_ROW);
        if (!sl) return FX_BUDGET;
    }
    uint32_t ei = sl->extra_idx;
    if (ei >= M3_MAX_EXTRAS) {
        for (ei = 0u; ei < M3_MAX_EXTRAS && fxi_m3_tab.extras[ei].in_use; ++ei) {}
        if (ei == M3_MAX_EXTRAS) {
            if (!sl->id[0]) fxi_m3_free_slot(sl);
            return FX_BUDGET;
        }
        sl->extra_idx = ei;
    }
    M3InsertExtra *ex = &fxi_m3_tab.extras[ei];
    ex->in_use = 1u;
    ex->option_count = r.option_count;
    memcpy(ex->options, r.options, sizeof(ex->options));
    sl->group = r.group; sl->page_id = r.page_id;
    sl->key0 = r.anchor_row_id; sl->key1 = r.position;
    sl->control = r.control;
    sl->order = r.order; sl->value = (int32_t)r.value; sl->flags = r.flags;
    sl->visible = 1u; sl->enabled = 1u;
    memcpy(sl->id, r.id, sizeof(sl->id));
    memcpy(sl->title[0], r.title_zh, sizeof(r.title_zh)); memcpy(sl->title[1], r.title_en, sizeof(r.title_en));
    memcpy(sl->help[0], r.help_zh, sizeof(r.help_zh)); memcpy(sl->help[1], r.help_en, sizeof(r.help_en));
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_list(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3ListExtend r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id,
                r.target_kind == FX_Z63_M3_LIST_GENERIC, r.cond) ||
        r.target_kind >= FX_Z63_M3_LIST_TARGET_COUNT || r.total > M3_LIST_CAP ||
        r.count > FX_Z63_MENU3_LIST_CHUNK || r.offset + r.count > r.total)
        return FX_ARGUMENT;
    M3Slot *sl = fxi_m3_find_excl(FX_Z63_MENU3_LIST_EXTEND, r.group, r.page_id, r.target_kind, r.stock_row_id);
    if (sl && sl->token != tok) return FX_BUSY;
    if (!sl) {
        uint32_t li = 0u;
        while (li < M3_MAX_LISTS && fxi_m3_tab.lists[li].in_use) ++li;
        if (li == M3_MAX_LISTS) return FX_BUDGET;
        sl = fxi_m3_alloc_slot(own, tok, FX_Z63_MENU3_LIST_EXTEND);
        if (!sl) return FX_BUDGET;
        sl->list_idx = li; fxi_m3_tab.lists[li].in_use = 1u;
        sl->group = r.group; sl->page_id = r.page_id;
        sl->key0 = r.target_kind; sl->key1 = r.stock_row_id;
    }
    M3List *L = &fxi_m3_tab.lists[sl->list_idx];
    if (r.flags & FX_Z63_M3_FLAG_CLEAR) memset(L->labels, 0, sizeof(L->labels));
    L->total = r.total;
    for (uint32_t i = 0u; i < r.count; ++i) {
        L->values[r.offset + i] = r.values[i];
        memcpy(L->labels[r.offset + i], r.labels[i], sizeof(L->labels[0]));
    }
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_badge(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Badge r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond)) return FX_ARGUMENT;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_BADGE_BIND, r.group, r.page_id, r.row_id, 0u, &err);
    if (!sl) return err;
    sl->order = (int32_t)r.handle; sl->flags = r.flags;
    memcpy(sl->title[0], r.label, sizeof(r.label));
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_text(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3TextOverride r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond) || !r.stock_row_id)
        return FX_ARGUMENT;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_OVERRIDE_TEXT, r.group, r.page_id, r.stock_row_id, 0u, &err);
    if (!sl) return err;
    memcpy(sl->title[0], r.title_zh, sizeof(r.title_zh)); memcpy(sl->title[1], r.title_en, sizeof(r.title_en));
    memcpy(sl->help[0], r.help_zh, sizeof(r.help_zh)); memcpy(sl->help[1], r.help_en, sizeof(r.help_en));
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_row_state(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3RowState r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond) ||
        !r.stock_row_id || r.visible > 1u || r.enabled > 1u)
        return FX_ARGUMENT;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_ROW_STATE, r.group, r.page_id, r.stock_row_id, 0u, &err);
    if (!sl) return err;
    sl->visible = r.visible; sl->enabled = r.enabled;
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_shortcut(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Shortcut r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), 0u, 0u, 0, r.cond) || !r.key_role ||
        r.key_role > FX_Z63_M3_KEY_DISP || r.context > FX_Z63_M3_CTX_PLAYBACK) return FX_ARGUMENT;
    if (!(M3_CONTEXTS & (1u << r.context)) || !(M3_KEYS & (1u << r.key_role))) return FX_CAPABILITY;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_KEY_SHORTCUT, r.context, r.key_role, 0u, 0u, &err);
    if (!sl) return err;
    sl->value = (int32_t)r.target_kind; sl->order = (int32_t)r.target_handle;
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_slider(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Slider r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, r.cond) ||
        r.step <= 0 || r.min_val >= r.max_val || r.value < r.min_val || r.value > r.max_val)
        return FX_ARGUMENT;
    M3Slot *sl = fxi_m3_find_by_id(tok, FX_Z63_MENU3_VALUE_SLIDER, r.id);
    if (!sl) {
        sl = fxi_m3_alloc_slot(own, tok, FX_Z63_MENU3_VALUE_SLIDER);
        if (!sl) return FX_BUDGET;
    }
    sl->group = r.group; sl->page_id = r.page_id;
    sl->key0 = r.anchor_row_id; sl->key1 = r.position; sl->order = r.order;
    sl->min_val = r.min_val; sl->max_val = r.max_val; sl->step = r.step; sl->value = r.value;
    memcpy(sl->id, r.id, sizeof(sl->id)); memcpy(sl->unit, r.unit, sizeof(sl->unit));
    memcpy(sl->title[0], r.title_zh, sizeof(r.title_zh)); memcpy(sl->title[1], r.title_en, sizeof(r.title_en));
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    fxi_m3_tab.dirty = 1u;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_page_hook(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3PageHook r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), r.group, r.page_id, 1, 0) || !(r.event_mask & 3u))
        return FX_ARGUMENT;
    M3Slot *sl = fxi_m3_alloc_slot(own, tok, FX_Z63_MENU3_PAGE_HOOK);
    if (!sl) return FX_BUDGET;
    sl->group = r.group; sl->page_id = r.page_id; sl->flags = r.event_mask;
    a->value[0] = sl->handle;
    return FX_OK;
}

static FxResult reg_imenu(FxPlatformOwner *own, uint64_t tok, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3ImenuBind r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!ok_hdr(&r, q->bytes, sizeof(r), 0u, 0u, 0, r.cond) ||
        r.imenu_page < FX_Z63_M3_IMENU_PHOTO || r.imenu_page > FX_Z63_M3_IMENU_PLAYBACK)
        return FX_ARGUMENT;
    if (!(M3_IMENU_PAGES & (1u << r.imenu_page))) return FX_CAPABILITY;
    FxResult err = FX_OK;
    M3Slot *sl = claim_excl(own, tok, FX_Z63_MENU3_IMENU_BIND, r.imenu_page, r.slot_index, 0u, 0u, &err);
    if (!sl) return err;
    sl->value = (int32_t)r.target_kind; sl->order = (int32_t)r.target_handle;
    memcpy(sl->cond, r.cond, sizeof(sl->cond));
    a->value[0] = sl->handle;
    return FX_OK;
}

FxResult fxi_m3_register_op(FxPlatformOwner *owner, uint64_t token, uint32_t op,
                            const FxServiceRequest *q, FxServiceReply *a) {
    switch (op) {
    case FX_Z63_MENU3_INSERT_ROW:     return reg_insert(owner, token, q, a);
    case FX_Z63_MENU3_ATTACH_SUBPAGE: return reg_subpage(owner, token, q, a);
    case FX_Z63_MENU3_MUTEX_OPTION:   return reg_mutex(owner, token, q, a);
    case FX_Z63_MENU3_LIST_EXTEND:    return reg_list(owner, token, q, a);
    case FX_Z63_MENU3_BADGE_BIND:     return reg_badge(owner, token, q, a);
    case FX_Z63_MENU3_OVERRIDE_TEXT:  return reg_text(owner, token, q, a);
    case FX_Z63_MENU3_ROW_STATE:      return reg_row_state(owner, token, q, a);
    case FX_Z63_MENU3_KEY_SHORTCUT:   return reg_shortcut(owner, token, q, a);
    case FX_Z63_MENU3_VALUE_SLIDER:   return reg_slider(owner, token, q, a);
    case FX_Z63_MENU3_PAGE_HOOK:      return reg_page_hook(owner, token, q, a);
    case FX_Z63_MENU3_IMENU_BIND:     return reg_imenu(owner, token, q, a);
    default:                          return FX_ARGUMENT;
    }
}
