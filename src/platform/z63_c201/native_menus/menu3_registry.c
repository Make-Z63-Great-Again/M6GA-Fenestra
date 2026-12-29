/* Declarative Native Menu Abstraction Layer registry (z63.menu v3).
 * PIE-safe, zero heap allocation, zero raw firmware addresses, lock-protected.
 * All bindings belong to (owner, generation, token) and auto-revert on detach. */
#include "menu3_internal.h"
#include "video_native_pages_addrs.h"
#include "video_menu_commit.h"
#include <stdatomic.h>

#define M3_SPINS 200000u

typedef struct {
    uint64_t token;
    FxZ63Menu3Event ev;
} M3Event;

M3Table fxi_m3_tab;
static _Atomic uint32_t s_lock;
static M3Table s_snap;
static uint64_t s_batch_token;
static uint32_t s_batch_ops;
static M3Event s_events[M3_MAX_EVENTS];
static uint32_t s_ev_head, s_ev_count;
static FxZ63Menu3FactsFn s_facts_fn;
static FxZ63Menu3GateFn s_gate_fn;

int fxi_m3_lock(void) {
    for (uint32_t i = 0u; i < M3_SPINS; ++i) {
        if (!atomic_exchange_explicit(&s_lock, 1u, memory_order_acquire)) return 1;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 0;
}
void fxi_m3_unlock(void) { atomic_store_explicit(&s_lock, 0u, memory_order_release); }
static int m3_lock(void) { return fxi_m3_lock(); }
static void m3_unlock(void) { fxi_m3_unlock(); }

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

M3Slot *fxi_m3_find_excl(uint32_t kind, uint32_t group, uint32_t page_id,
                         uint32_t key0, uint32_t key1) {
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->kind == kind && s->group == group &&
            s->page_id == page_id && s->key0 == key0 && s->key1 == key1)
            return s;
    }
    return 0;
}

M3Slot *fxi_m3_find_by_id(uint64_t token, uint32_t kind, const char id[FX_Z63_MENU3_ID_BYTES]) {
    if (!id || !id[0]) return 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->token == token && s->kind == kind &&
            memcmp(s->id, id, FX_Z63_MENU3_ID_BYTES) == 0)
            return s;
    }
    return 0;
}

void fxi_m3_free_slot(M3Slot *sl) {
    if (sl->kind == FX_Z63_MENU3_LIST_EXTEND && sl->list_idx < M3_MAX_LISTS)
        memset(&fxi_m3_tab.lists[sl->list_idx], 0, sizeof(fxi_m3_tab.lists[sl->list_idx]));
    if (sl->kind == FX_Z63_MENU3_INSERT_ROW && sl->extra_idx < M3_MAX_EXTRAS)
        memset(&fxi_m3_tab.extras[sl->extra_idx], 0, sizeof(fxi_m3_tab.extras[sl->extra_idx]));
    memset(sl, 0, sizeof(*sl));
    fxi_m3_tab.dirty = 1u;
}
static void free_slot(M3Slot *sl) { fxi_m3_free_slot(sl); }

enum {
    M3_LOCAL_CONDS = M3_COND_BIT(FX_Z63_M3_COND_ALWAYS) | M3_COND_BIT(FX_Z63_M3_COND_FEATURE_GATE_ON) |
                     M3_COND_BIT(FX_Z63_M3_COND_PARENT_ROW_EQ) | M3_COND_BIT(FX_Z63_M3_COND_ROW_VALUE_EQ)
};

static int eval_one(const FxZ63Menu3Cond *c, const FxZ63Menu3Facts *f, uint64_t requester) {
    /* Unknown facts never become a match through NOT. */
    if (!(M3_COND_BIT(c->kind) & M3_CONDS_SUPPORTED & (M3_LOCAL_CONDS | f->valid_mask))) return -1;
    int ok = 1;
    switch (c->kind) {
    case FX_Z63_M3_COND_ALWAYS: ok = 1; break;
    case FX_Z63_M3_COND_MASTER_ON: ok = f->master_on != 0u; break;
    case FX_Z63_M3_COND_FEATURE_GATE_ON:
        if (!s_gate_fn) return -1;
        ok = s_gate_fn(c->target);
        if (ok != 0 && ok != 1) return -1;
        break;
    case FX_Z63_M3_COND_RECORDING_IDLE: ok = f->recording_active == 0u; break;
    case FX_Z63_M3_COND_RECORDING_ACTIVE: ok = f->recording_active != 0u; break;
    case FX_Z63_M3_COND_PARENT_ROW_EQ:
        if (!fxi_m3_tab.parent_row_id) return -1;
        ok = fxi_m3_tab.parent_row_id == c->value;
        break;
    case FX_Z63_M3_COND_VIDEO_FILE_TYPE_EQ: ok = f->video_file_type == c->value; break;
    case FX_Z63_M3_COND_VIDEO_FILE_TYPE_MASK:
        if (f->video_file_type >= 32u) return -1;
        ok = (c->value & (1u << f->video_file_type)) != 0u; break;
    case FX_Z63_M3_COND_VIDEO_TONE_EQ: ok = f->video_tone == c->value; break;
    case FX_Z63_M3_COND_VIDEO_TONE_MASK:
        if (f->video_tone >= 32u) return -1;
        ok = (c->value & (1u << f->video_tone)) != 0u; break;
    case FX_Z63_M3_COND_PHOTO_AREA_EQ: ok = f->photo_area == c->value; break;
    case FX_Z63_M3_COND_PHOTO_AREA_MASK:
        if (f->photo_area >= 32u) return -1;
        ok = (c->value & (1u << f->photo_area)) != 0u; break;
    case FX_Z63_M3_COND_PHOTO_QUALITY_EQ: ok = f->photo_quality == c->value; break;
    case FX_Z63_M3_COND_AF_MODE_EQ: ok = f->af_mode == c->value; break;
    case FX_Z63_M3_COND_AF_SUBJECT_EQ: ok = f->af_subject == c->value; break;
    case FX_Z63_M3_COND_PLAYBACK_MODE: ok = f->playback_mode != 0u; break;
    case FX_Z63_M3_COND_LOCALE_EQ: ok = f->locale == c->value; break;
    case FX_Z63_M3_COND_ROW_VALUE_EQ:
        ok = -1;
        for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i)
            if (fxi_m3_tab.slots[i].in_use && fxi_m3_tab.slots[i].handle == c->target) {
                if (requester && fxi_m3_tab.slots[i].token != requester) return -1;
                ok = ((uint32_t)fxi_m3_tab.slots[i].value == c->value);
                break;
            }
        if (ok < 0) return -1;
        break;
    default: return -1;
    }
    return (c->flags & FX_Z63_M3_COND_NOT) ? !ok : ok;
}

static FxZ63Menu3Facts read_facts(uint32_t requested) {
    FxZ63Menu3Facts f = {0};
    requested &= M3_CONDS_SUPPORTED & ~(uint32_t)M3_LOCAL_CONDS;
    if (requested && s_facts_fn && s_facts_fn(&f, requested) != 1) f.valid_mask = 0u;
    return f;
}

static FxResult query_condition(uint64_t token, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Menu3Cond c;
    if (!token || q->bytes != sizeof(c)) return FX_ARGUMENT;
    memcpy(&c, q->data, sizeof(c));
    if (c.kind >= FX_Z63_M3_COND_KIND_COUNT || (c.flags & ~FX_Z63_M3_COND_NOT)) return FX_ARGUMENT;
    const FxZ63Menu3Facts f = read_facts(M3_COND_BIT(c.kind));
    int result = eval_one(&c, &f, token);
    const FxZ63Menu3ConditionInfo info = {sizeof(info), FX_Z63_MENU3_VERSION, result >= 0, result > 0};
    memcpy(a->data, &info, sizeof(info));
    a->bytes = sizeof(info);
    return FX_OK;
}

int fxi_m3_eval_conds_locked(const FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX]) {
    uint32_t requested = 0u;
    for (uint32_t i = 0u; i < FX_Z63_MENU3_COND_MAX; ++i) {
        if (cond[i].kind >= FX_Z63_M3_COND_KIND_COUNT || (cond[i].flags & ~3u)) return 0;
        requested |= M3_COND_BIT(cond[i].kind);
    }
    const FxZ63Menu3Facts f = read_facts(requested);
    int acc = 1, seen = 0;
    for (uint32_t i = 0u; i < FX_Z63_MENU3_COND_MAX; ++i) {
        if (cond[i].kind == FX_Z63_M3_COND_ALWAYS && !cond[i].flags) continue;
        int cur = eval_one(&cond[i], &f, 0u) > 0;
        if (!seen) { acc = cur; seen = 1; }
        else acc = (cond[i].flags & FX_Z63_M3_COND_OR) ? (acc || cur) : (acc && cur);
    }
    return acc;
}
static int eval_conds_locked(const FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX]) {
    return fxi_m3_eval_conds_locked(cond);
}

void fxi_m3_push_ev(uint64_t token, uint32_t handle, uint32_t kind, uint32_t group,
                    uint32_t page_id, uint32_t row_or_opt, uint32_t value) {
    if (s_ev_count == M3_MAX_EVENTS) { s_ev_head = (s_ev_head + 1u) % M3_MAX_EVENTS; --s_ev_count; }
    uint32_t pos = (s_ev_head + s_ev_count) % M3_MAX_EVENTS;
    s_events[pos].token = token;
    s_events[pos].ev = (FxZ63Menu3Event){handle, kind, group, page_id, row_or_opt, value, 0u, 0u};
    ++s_ev_count;
}
static void push_ev(uint64_t token, uint32_t handle, uint32_t kind, uint32_t group,
                    uint32_t page_id, uint32_t row_or_opt, uint32_t value) {
    fxi_m3_push_ev(token, handle, kind, group, page_id, row_or_opt, value);
}

static FxResult pop_ev(uint64_t token, FxServiceReply *a) {
    for (uint32_t i = 0u; i < s_ev_count; ++i) {
        uint32_t pos = (s_ev_head + i) % M3_MAX_EVENTS;
        if (s_events[pos].token != token) continue;
        memcpy(a->data, &s_events[pos].ev, sizeof(FxZ63Menu3Event));
        a->bytes = sizeof(FxZ63Menu3Event);
        for (uint32_t j = i; j + 1u < s_ev_count; ++j)
            s_events[(s_ev_head + j) % M3_MAX_EVENTS] = s_events[(s_ev_head + j + 1u) % M3_MAX_EVENTS];
        --s_ev_count;
        return FX_OK;
    }
    return FX_EMPTY;
}

static FxResult op_set_val(uint64_t token, const FxServiceRequest *q) {
    FxZ63Menu3SetValue sv;
    if (q->bytes != sizeof(sv)) return FX_ARGUMENT;
    memcpy(&sv, q->data, sizeof(sv));
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *sl = &fxi_m3_tab.slots[i];
        if (!sl->in_use || sl->handle != sv.handle) continue;
        if (sl->token != token) return FX_CAPABILITY;
        if (sl->kind == FX_Z63_MENU3_MUTEX_OPTION) {
            /* SET_VALUE reflects the confirmed choice, including CFG restore.
             * sl->value is the right-arrow target, not the selected state. */
            if ((uint32_t)sv.value > 1u) return FX_ARGUMENT;
            /* An older WLM restore cannot overwrite a confirmed native
             * selection, including the stock row which clears all siblings. */
            if (sl->native_confirmed) return FX_OK;
            int changed = (sl->active != (uint32_t)sv.value);
            if (sv.value) {
                if (!eval_conds_locked(sl->cond)) return FX_STATE;
                for (uint32_t j = 0; j < M3_MAX_BINDINGS; ++j) {
                    M3Slot *other = &fxi_m3_tab.slots[j];
                    if (other->in_use && other->kind == sl->kind && other->group == sl->group &&
                        other->page_id == sl->page_id && other->key0 == sl->key0 &&
                        other != sl && other->active) {
                        other->active = 0u;
                        changed = 1;
                    }
                }
            }
            sl->active = (uint32_t)sv.value;
            if (changed) fxi_m3_tab.dirty = 1u;
        } else if (sl->kind == FX_Z63_MENU3_VALUE_SLIDER) {
            int32_t v = sv.value < sl->min_val ? sl->min_val : (sv.value > sl->max_val ? sl->max_val : sv.value);
            if (sl->value != v) {
                sl->value = v;
                push_ev(token, sl->handle, FX_Z63_M3_EV_SLIDER_CHANGE, sl->group, sl->page_id, 0u, (uint32_t)v);
                fxi_m3_tab.dirty = 1u;
            }
        } else {
            if (sl->value != sv.value) {
                sl->value = sv.value;
                fxi_m3_tab.dirty = 1u;
            }
        }
        return FX_OK;
    }
    return FX_EMPTY;
}

void fx_z63_menu3_reset(void) {
    atomic_store_explicit(&s_lock, 0u, memory_order_release);
    memset(&fxi_m3_tab, 0, sizeof(fxi_m3_tab));
    memset(&s_snap, 0, sizeof(s_snap));
    memset(s_events, 0, sizeof(s_events));
    s_batch_token = 0u; s_batch_ops = 0u; s_ev_head = s_ev_count = 0u;
    fxi_m3_tab.next_handle = 1u;
}

void fx_z63_menu3_set_providers(FxZ63Menu3FactsFn facts_fn, FxZ63Menu3GateFn gate_fn) {
    if (!m3_lock()) return;
    s_facts_fn = facts_fn; s_gate_fn = gate_fn;
    m3_unlock();
}

FxResult fx_z63_menu3_call(FxPlatformOwner *owner, uint64_t token, uint32_t op,
                           const FxServiceRequest *q, FxServiceReply *a) {
    if (!q || !a || op >= FX_Z63_MENU3_OP_COUNT) return FX_ARGUMENT;
    a->bytes = 0u;
    if (op == FX_Z63_MENU3_QUERY_CAPS) {
        static const FxZ63Menu3Caps c __asm__("fx_z63_menu3_caps") __attribute__((used)) = {
            FX_Z63_MENU3_VERSION, sizeof(c), FX_Z63_M3_CAP_ALL,
            M3_CONDS_SUPPORTED, 1u << FX_Z63_M3_LIST_GENERIC,
            M3_MAX_BINDINGS, M3_LIST_CAP, M3_MAX_EVENTS, M3_MAX_BATCH,
            .context_mask = M3_CONTEXTS, .key_mask = M3_KEYS, .imenu_page_mask = M3_IMENU_PAGES
        };
        memcpy(a->data, &c, sizeof(c)); a->bytes = sizeof(c);
        return FX_OK;
    }
    if (op == FX_Z63_MENU3_QUERY_TARGET) return fxi_m3_query_target(q, a);
    if (!m3_lock()) return FX_BUSY;
    FxResult rc = FX_OK;
    if (op == FX_Z63_MENU3_QUERY_CONDITION) {
        rc = query_condition(token, q, a);
    } else if (op == FX_Z63_MENU3_BATCH_BEGIN) {
        if (s_batch_token) rc = FX_BUSY;
        else { s_snap = fxi_m3_tab; s_batch_token = token; s_batch_ops = 0u; }
    } else if (op == FX_Z63_MENU3_BATCH_COMMIT) {
        if (s_batch_token != token) rc = FX_STATE;
        else { s_batch_token = 0u; s_batch_ops = 0u; fxi_m3_tab.dirty = 1u; }
    } else if (op == FX_Z63_MENU3_BATCH_ABORT) {
        if (s_batch_token != token) rc = FX_STATE;
        else { fxi_m3_tab = s_snap; s_batch_token = 0u; s_batch_ops = 0u; fxi_m3_tab.dirty = 1u; }
    } else if (op == FX_Z63_MENU3_UNREGISTER) {
        uint32_t h = 0u;
        if (q->bytes != 4u) rc = FX_ARGUMENT;
        else {
            memcpy(&h, q->data, 4u); rc = FX_EMPTY;
            for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i)
                if (fxi_m3_tab.slots[i].in_use && fxi_m3_tab.slots[i].handle == h) {
                    if (fxi_m3_tab.slots[i].token != token) { rc = FX_CAPABILITY; break; }
                    free_slot(&fxi_m3_tab.slots[i]); rc = FX_OK; break;
                }
        }
    } else if (op == FX_Z63_MENU3_SET_VALUE) {
        rc = op_set_val(token, q);
    } else if (op == FX_Z63_MENU3_POLL_EVENT) {
        rc = pop_ev(token, a);
    } else if (s_batch_token && (s_batch_token != token || s_batch_ops >= M3_MAX_BATCH)) {
        rc = FX_BUSY;
    } else {
        rc = fxi_m3_register_op(owner, token, op, q, a);
        if (rc == FX_OK && s_batch_token == token) ++s_batch_ops;
    }
    m3_unlock();
    return rc;
}

void fx_z63_menu3_detach_token(uint64_t token) {
    if (!m3_lock()) return;
    if (s_batch_token == token) { fxi_m3_tab = s_snap; s_batch_token = 0u; s_batch_ops = 0u; }
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i)
        if (fxi_m3_tab.slots[i].in_use && fxi_m3_tab.slots[i].token == token) free_slot(&fxi_m3_tab.slots[i]);
    uint32_t keep = 0u;
    for (uint32_t i = 0u; i < s_ev_count; ++i) {
        uint32_t pos = (s_ev_head + i) % M3_MAX_EVENTS;
        if (s_events[pos].token != token) s_events[(s_ev_head + keep++) % M3_MAX_EVENTS] = s_events[pos];
    }
    s_ev_count = keep;
    m3_unlock();
}

int fx_z63_menu3_eval_conds(const FxZ63Menu3Cond cond[FX_Z63_MENU3_COND_MAX]) {
    if (!cond || !m3_lock()) return 0;
    int ok = eval_conds_locked(cond);
    m3_unlock();
    return ok;
}

static M3Slot *match_row(uint32_t kind, uint32_t g, uint32_t p, uint32_t k0) {
    M3Slot *s = fxi_m3_find_excl(kind, g, p, k0, 0u);
    return (s && eval_conds_locked(s->cond)) ? s : 0;
}

int fx_z63_menu3_lookup_subpage(uint32_t g, uint32_t p, uint32_t row,
                                uint32_t *tk, uint32_t *th, uint64_t *tok) {
    if (!m3_lock()) return 0;
    M3Slot *s = match_row(FX_Z63_MENU3_ATTACH_SUBPAGE, g, p, row);
    if (s) { if (tk) *tk = (uint32_t)s->value; if (th) *th = (uint32_t)s->order; if (tok) *tok = s->token; }
    m3_unlock();
    return s != 0;
}

int fx_z63_menu3_lookup_text_override(uint32_t g, uint32_t p, uint32_t row, uint32_t lang,
                                      const uint16_t **title, const uint16_t **help) {
    if (!m3_lock()) return 0;
    M3Slot *s = match_row(FX_Z63_MENU3_OVERRIDE_TEXT, g, p, row);
    if (s) { uint32_t li = lang ? 1u : 0u; if (title) *title = s->title[li]; if (help) *help = s->help[li]; }
    m3_unlock();
    return s != 0;
}

int fx_z63_menu3_lookup_row_state(uint32_t g, uint32_t p, uint32_t row, int *vis, int *en) {
    if (!m3_lock()) return 0;
    M3Slot *s = match_row(FX_Z63_MENU3_ROW_STATE, g, p, row);
    if (s) { if (vis) *vis = s->visible != 0u; if (en) *en = s->enabled != 0u; }
    m3_unlock();
    return s != 0;
}

static int lookup_mutex_badge_locked(uint32_t ref_handle,
                                     uint16_t out[FX_Z63_MENU3_LIST_LABEL_UTF16]) {
    const M3Slot *ref = 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *m = &fxi_m3_tab.slots[i];
        if (m->in_use && m->kind == FX_Z63_MENU3_MUTEX_OPTION && m->handle == ref_handle) {
            ref = m; break;
        }
    }
    if (!ref) return 0;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        const M3Slot *m = &fxi_m3_tab.slots[i];
        if (!m->in_use || m->kind != FX_Z63_MENU3_MUTEX_OPTION || m->group != ref->group ||
            m->page_id != ref->page_id || m->key0 != ref->key0) continue;
        if (!m->active || !m->visible || !m->badge[0] || !eval_conds_locked(m->cond)) continue;
        uint32_t n = 0u;
        while (n < FX_Z63_MENU3_BADGE_BYTES && n + 1u < FX_Z63_MENU3_LIST_LABEL_UTF16 && m->badge[n]) {
            out[n] = (uint16_t)(uint8_t)m->badge[n];
            ++n;
        }
        out[n] = 0u;
        return 1;
    }
    return 0;
}

int fx_z63_menu3_lookup_badge(uint32_t g, uint32_t p, uint32_t row,
                              uint16_t out[FX_Z63_MENU3_LIST_LABEL_UTF16]) {
    if (!out || !m3_lock()) return 0;
    M3Slot *s = match_row(FX_Z63_MENU3_BADGE_BIND, g, p, row);
    if (s && (s->order <= 0 || !lookup_mutex_badge_locked((uint32_t)s->order, out)))
        memcpy(out, s->title[0], FX_Z63_MENU3_LIST_LABEL_UTF16 * sizeof(uint16_t));
    m3_unlock();
    return s != 0;
}

static int dispatch_mutex_pick(uint32_t g, uint32_t p, uint32_t gkey, uint32_t oid, int is_stock,
                               const FxZ63Menu3GradePick *ticket) {
    int sent = 0;
    if (!m3_lock()) return 0;
    /* The video format pick supersedes a saved preference before it is restored. */
    M3Slot *fallback = 0;
    uint32_t first = is_stock ? video_first_option(g, p, gkey, oid) : 0u;
    if (!is_stock) {
        M3Slot *pick = fxi_m3_find_excl(FX_Z63_MENU3_MUTEX_OPTION, g, p, gkey, oid);
        if (!pick || !pick->visible || !pick->enabled || !eval_conds_locked(pick->cond)) {
            m3_unlock();
            return 0;
        }
    }
    int committed = commit_video_grade(g, p, gkey, oid, is_stock, first, ticket);
    if (!committed) {
        m3_unlock();
        return 0;
    }
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (!s->in_use || s->kind != FX_Z63_MENU3_MUTEX_OPTION ||
            s->group != g || s->page_id != p || s->key0 != gkey) continue;
        if (committed == FX_VIDEO_MENU_COMMITTED) s->native_confirmed = 1u;
        if (is_stock) {
            if (first && s->key1 == first && s->visible && s->enabled && eval_conds_locked(s->cond))
                fallback = s;
            if (s->active) {
                s->active = 0u;
                push_ev(s->token, s->handle, FX_Z63_M3_EV_STOCK_SELECT, g, p, oid,
                        (s->flags & FX_Z63_M3_FLAG_KEEP_GATE) ? 1u : 0u);
                ++sent;
            }
        } else if (s->key1 == oid) {
            s->active = 1u;
            push_ev(s->token, s->handle, FX_Z63_M3_EV_MUTEX_SELECT, g, p, oid, 1u);
            ++sent;
        } else s->active = 0u;
    }
    if (!sent && fallback) {
        push_ev(fallback->token, fallback->handle, FX_Z63_M3_EV_STOCK_SELECT, g, p, oid,
                (fallback->flags & FX_Z63_M3_FLAG_KEEP_GATE) ? 1u : 0u);
        sent = 1;
    }
    m3_unlock();
    return sent;
}

int fx_z63_menu3_dispatch_mutex_pick(uint32_t g, uint32_t p, uint32_t gkey, uint32_t oid, int is_stock) {
    return dispatch_mutex_pick(g, p, gkey, oid, is_stock, 0);
}

int fx_z63_menu3_dispatch_grade(uint32_t oid, int is_stock, const FxZ63Menu3GradePick *ticket) {
    return dispatch_mutex_pick(Z63_VN_MENU_GROUP, Z63_VN_PAGE_FILE, Z63_VN_M3_GROUP_GRADES, oid, is_stock, ticket);
}

int fx_z63_menu3_dispatch_shortcut(uint32_t ctx, uint32_t key_role) {
    if (ctx > FX_Z63_M3_CTX_PLAYBACK || !(M3_CONTEXTS & (1u << ctx)) ||
        key_role > FX_Z63_M3_KEY_DISP || !(M3_KEYS & (1u << key_role))) return 0;
    if (!m3_lock()) return 0;
    M3Slot *s = match_row(FX_Z63_MENU3_KEY_SHORTCUT, ctx, key_role, 0u);
    if (!s && ctx != FX_Z63_M3_CTX_ANY)
        s = match_row(FX_Z63_MENU3_KEY_SHORTCUT, FX_Z63_M3_CTX_ANY, key_role, 0u);
    if (s)
        push_ev(s->token, s->handle, FX_Z63_M3_EV_KEY_SHORTCUT, ctx, key_role,
                (uint32_t)s->value, (uint32_t)s->order);
    m3_unlock();
    return s != 0;
}

int fx_z63_menu3_dispatch_list_pick(uint32_t tk, uint32_t g, uint32_t p, uint32_t row, uint32_t val) {
    if (!m3_lock()) return 0;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_LIST_EXTEND, g, p, tk, row);
    int sent = (s && eval_conds_locked(s->cond)) ? 1 : 0;
    if (sent) push_ev(s->token, s->handle, FX_Z63_M3_EV_LIST_PICK, g, p, tk, val);
    m3_unlock();
    return sent;
}

void fx_z63_menu3_notify_page(uint32_t g, uint32_t p, int enter) {
    uint32_t bit = enter ? FX_Z63_M3_HOOK_ENTER : FX_Z63_M3_HOOK_EXIT;
    uint32_t evk = enter ? FX_Z63_M3_EV_PAGE_ENTER : FX_Z63_M3_EV_PAGE_EXIT;
    if (!m3_lock()) return;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->kind == FX_Z63_MENU3_PAGE_HOOK &&
            s->group == g && s->page_id == p && (s->flags & bit))
            push_ev(s->token, s->handle, evk, g, p, 0u, 0u);
    }
    m3_unlock();
}

uint32_t fx_z63_menu3_active_mutex(uint32_t g, uint32_t p, uint32_t gkey) {
    uint32_t active = 0u;
    if (!m3_lock()) return 0u;
    for (uint32_t i = 0u; i < M3_MAX_BINDINGS; ++i) {
        M3Slot *s = &fxi_m3_tab.slots[i];
        if (s->in_use && s->kind == FX_Z63_MENU3_MUTEX_OPTION &&
            s->group == g && s->page_id == p && s->key0 == gkey && s->active && eval_conds_locked(s->cond)) {
            active = s->key1; break;
        }
    }
    m3_unlock();
    return active;
}

uint32_t fx_z63_menu3_list_items(uint32_t tk, uint32_t g, uint32_t p, uint32_t row,
                                 uint32_t *out_values,
                                 uint16_t out_labels[][FX_Z63_MENU3_LIST_LABEL_UTF16],
                                 uint32_t cap) {
    uint32_t n = 0u;
    if (!m3_lock()) return 0u;
    M3Slot *s = fxi_m3_find_excl(FX_Z63_MENU3_LIST_EXTEND, g, p, tk, row);
    if (s && s->list_idx < M3_MAX_LISTS && eval_conds_locked(s->cond)) {
        M3List *L = &fxi_m3_tab.lists[s->list_idx];
        n = L->total < cap ? L->total : cap;
        if (out_values) memcpy(out_values, L->values, n * sizeof(uint32_t));
        if (out_labels) memcpy(out_labels, L->labels, n * sizeof(L->labels[0]));
    }
    m3_unlock();
    return n;
}
