/* z63.opengate v2 menu row selection, frame page override, service ABI ops,
 * and diagnostics. */
#include "opengate_internal.h"

static OgFramePage *s_og_frame_page;

void og_i_frame_page_invalidate(void) {
    if (s_og_frame_page)
        s_og_frame_page->installed = 0u;
}

/* --- Menu row selection state (decoupled from legacy item51) --- */
static uint32_t og_row_rate(uint32_t row) {
    if (row >= 0x3190u && row <= 0x3194u) return FX_Z63_OG_RATE_59_94 + row - 0x3190u;
    if (row >= 0x3197u && row <= 0x319bu) return FX_Z63_OG_RATE_59_94 + row - 0x3197u;
    if (row >= 0x3109u && row <= 0x310bu) return FX_Z63_OG_RATE_30 + row - 0x3109u;
    if (row >= 0x311au && row <= 0x311cu) return FX_Z63_OG_RATE_30 + row - 0x311au;
    return 0u;
}

static uint32_t og_row_kind(uint32_t row) {
    if (row >= 0x3190u && row <= 0x3194u) return FX_Z63_OG_KIND_6K;
    if (row >= 0x3197u && row <= 0x319bu) return FX_Z63_OG_KIND_4K;
    if ((row >= 0x3109u && row <= 0x310bu) || (row >= 0x311au && row <= 0x311cu))
        return FX_Z63_OG_KIND_H265;
    return 0u;
}

static int og_row_matches_type(uint32_t file_type, uint32_t row) {
    if (row >= 0x3109u && row <= 0x310bu) return file_type == FX_Z63_OG_FILE_H265_8BIT;
    if (row >= 0x311au && row <= 0x311cu) return file_type == FX_Z63_OG_FILE_H265_10BIT;
    return file_type == FX_Z63_OG_FILE_NRAW;
}

static uint32_t og_row_id(uint32_t kind, uint32_t rate) {
    if (rate < FX_Z63_OG_RATE_59_94 || rate > FX_Z63_OG_RATE_24)
        return 0u;
    if (kind == FX_Z63_OG_KIND_6K) return 0x3190u + rate - FX_Z63_OG_RATE_59_94;
    if (kind == FX_Z63_OG_KIND_4K) return 0x3197u + rate - FX_Z63_OG_RATE_59_94;
    return 0u;
}

void og_i_clear_selection(void) {
    atomic_store_explicit(&og_i_state.kind, FX_Z63_OG_KIND_OFF, memory_order_release);
    atomic_store_explicit(&og_i_state.rate, 0u, memory_order_release);
    atomic_store_explicit(&og_i_state.file_type, FX_Z63_OG_FILE_NRAW, memory_order_release);
}

int og_i_select_for_file(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (!og_i_available(file_type) || og_i_record_busy() ||
        !og_i_kind_allowed(file_type, kind) ||
        !fx_z63_opengate_policy_rate_allowed(file_type, kind, rate))
        return 0;
    atomic_store_explicit(&og_i_state.kind, FX_Z63_OG_KIND_OFF, memory_order_release);
    atomic_store_explicit(&og_i_state.rate, rate, memory_order_release);
    atomic_store_explicit(&og_i_state.file_type, file_type, memory_order_release);
    atomic_store_explicit(&og_i_state.kind, kind, memory_order_release);
    return 1;
}

int og_i_chosen(uint32_t file_type, uint32_t *kind, uint32_t *rate) {
    if (!og_i_available(file_type))
        return 0;
    uint32_t k = atomic_load_explicit(&og_i_state.kind, memory_order_acquire);
    if (!k)
        return 0;
    uint32_t r = atomic_load_explicit(&og_i_state.rate, memory_order_acquire);
    uint32_t f = atomic_load_explicit(&og_i_state.file_type, memory_order_acquire);
    if (!og_i_kind_allowed(file_type, k) || f != file_type ||
        !fx_z63_opengate_policy_rate_allowed(file_type, k, r))
        return 0;
    if (kind) *kind = k;
    if (rate) *rate = r;
    return 1;
}

static int og_row_allowed(uint32_t file_type, uint32_t row) {
    if (!og_i_available(file_type) || !og_row_matches_type(file_type, row))
        return 0;
    uint32_t k = og_row_kind(row), r = og_row_rate(row);
    return k && fx_z63_opengate_policy_rate_allowed(file_type, k, r);
}

int og_i_choose_row(uint32_t file_type, uint32_t row) {
    if (og_i_cbs.register_page_override && (!s_og_frame_page || !s_og_frame_page->installed))
        return 0;
    if (!og_i_available(file_type) || og_i_record_busy())
        return 0;
    uint32_t k = og_row_kind(row), r = og_row_rate(row);
    if (!k || !og_row_matches_type(file_type, row) ||
        !fx_z63_opengate_policy_rate_allowed(file_type, k, r)) {
        og_i_clear_selection();
        return 0;
    }
    return og_i_select_for_file(file_type, k, r);
}

/* A menu can still submit a projected row after its budget was revoked. */
int og_i_nraw_lookup_accepted(uint32_t row) {
    if (og_i_choose_row(FX_Z63_OG_FILE_NRAW, row)) return 1;
    uint32_t text = og_i_frame_text(og_row_kind(row), og_row_rate(row));
    if (text && s_og_frame_page && s_og_frame_page->page.descriptor) {
        for (uint32_t i = 0; i < FX_Z63_OG_FRAME_ROWS; ++i) {
            const FxNativeRow *r = &s_og_frame_page->rows[i];
            if (r->word[6] == row && r->word[0] == text) return 0;
        }
    }
    return 1;
}

/* --- Native frame size page override (optional callbacks) --- */
static FxResult og_remap_rows(FxNativeRow *rows, uint32_t row_count,
                              const FxZ63OpenGateRowMap *maps, uint32_t map_count) {
    if (!rows || (map_count && !maps))
        return FX_ARGUMENT;
    for (uint32_t i = 0u; i < map_count; ++i) {
        const FxZ63OpenGateRowMap *m = &maps[i];
        if (m->index >= row_count || m->twin_index >= row_count ||
            rows[m->index].word[6] != m->expected_id ||
            rows[m->twin_index].word[6] != m->twin_id)
            return FX_INTEGRITY;
    }
    for (uint32_t i = 0u; i < map_count; ++i) {
        const FxZ63OpenGateRowMap *m = &maps[i];
        /* v2 WLM text IDs overlap system strings. Resolve only qualified N-RAW pairs locally. */
        uint32_t kind = og_row_kind(m->expected_id), rate = og_row_rate(m->expected_id);
        uint32_t text = og_i_frame_text(kind, rate);
        if (!text || !og_row_allowed(FX_Z63_OG_FILE_NRAW, m->expected_id)) continue;
        uint32_t twin = (kind == FX_Z63_OG_KIND_6K ? 0x3201u : 0x3206u) + rate - FX_Z63_OG_RATE_59_94;
        if (m->twin_id != twin) return FX_INTEGRITY;
        rows[m->index].word[0] = text;
        rows[m->index].word[5] = rows[m->twin_index].word[5];
    }
    return FX_OK;
}

static OgFramePage *og_frame_owned(void *context) {
    if (!s_og_frame_page || !s_og_frame_page->installed || !context)
        return 0;
    if (*(const volatile uintptr_t *)((const uint8_t *)context + 0x50u) !=
        (uintptr_t)&s_og_frame_page->descriptor)
        return 0;
    return s_og_frame_page;
}

int og_i_frame_row_allowed(void *context, uint32_t index) {
    OgFramePage *fp = og_frame_owned(context);
    if (!fp || index >= FX_Z63_OG_FRAME_ROWS)
        return 0;
    return og_row_allowed(og_i_menu_file_type(), fp->rows[index].word[6]);
}

uint32_t og_i_frame_map_id(void *context, uint32_t id) {
    OgFramePage *fp = og_frame_owned(context);
    FxZ63OpenGatePolicy p;
    if (!fp || !og_i_policy_load(&p))
        return id;
    uint32_t file_type = og_i_menu_file_type();
    uint32_t kind = 0u, rate = 0u;
    if (!og_i_chosen(file_type, &kind, &rate))
        return id;
    if (kind == FX_Z63_OG_KIND_H265) {
        if (file_type == p.file_h265_8 && id >= p.frame8_first + p.frame_add &&
            id <= p.frame8_last + p.frame_add &&
            rate == FX_Z63_OG_RATE_30 + id - (p.frame8_first + p.frame_add))
            return p.frame8_first + rate - FX_Z63_OG_RATE_30;
        if (file_type == p.file_h265_10 && id >= p.frame10_first + p.frame_add &&
            id <= p.frame10_last + p.frame_add &&
            rate == FX_Z63_OG_RATE_30 + id - (p.frame10_first + p.frame_add))
            return p.frame10_first + rate - FX_Z63_OG_RATE_30;
        return id;
    }
    if (id >= 0x3201u && id <= 0x3205u) {
        if (kind == FX_Z63_OG_KIND_6K && rate == FX_Z63_OG_RATE_59_94 + id - 0x3201u)
            return og_row_id(kind, rate);
    } else if (id >= 0x3206u && id <= 0x320au) {
        if (kind == FX_Z63_OG_KIND_4K && rate == FX_Z63_OG_RATE_59_94 + id - 0x3206u)
            return og_row_id(kind, rate);
    }
    return id;
}

static FxNativePage *og_frame_page_override(uint32_t page_id) {
    if (page_id != Z63_OG_FRAME_PAGE_ID || !og_i_cbs.page_original)
        return 0;
    if (!og_i_available(og_i_menu_file_type()))
        return 0;
    FxZ63OpenGatePolicy p;
    if (!og_i_policy_load(&p) || !p.frame_map_count)
        return 0;
    if (s_og_frame_page && s_og_frame_page->installed)
        return &s_og_frame_page->page;
    FxNativePage *stock = og_i_cbs.page_original(2u, Z63_OG_FRAME_PAGE_ID);
    if (!stock || stock->identity != Z63_OG_FRAME_PAGE_IDENTITY)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if ((uintptr_t)stock != Z63_OG_FRAME_PAGE_ADDRESS ||
        stock->descriptor != Z63_OG_FRAME_DESCRIPTOR ||
        stock->callbacks != Z63_OG_FRAME_CALLBACKS)
        return 0;
#endif
    const FxNativeDescriptor *sd = (const FxNativeDescriptor *)(uintptr_t)stock->descriptor;
    if (!sd || sd->flags != Z63_OG_FRAME_DESC_FLAGS || sd->count != FX_Z63_OG_FRAME_ROWS ||
        !sd->rows || !sd->events)
        return 0;
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    if (sd->header != Z63_OG_FRAME_HEADER || sd->rows != Z63_OG_FRAME_ROWS_ADDRESS ||
        sd->events != Z63_OG_FRAME_EVENTS_ADDRESS)
        return 0;
#endif
    if (!s_og_frame_page) {
        if (!og_i_cbs.alloc)
            return 0;
        s_og_frame_page = (OgFramePage *)og_i_cbs.alloc((uint32_t)sizeof(OgFramePage));
        if (!s_og_frame_page)
            return 0;
        og_i_zero(s_og_frame_page, sizeof(*s_og_frame_page));
    }
    OgFramePage *fp = s_og_frame_page;
    og_i_copy(fp->rows, (const void *)(uintptr_t)sd->rows, sizeof(fp->rows));
    og_i_copy(fp->events, (const void *)(uintptr_t)sd->events, sizeof(fp->events));
    if (og_remap_rows(fp->rows, FX_Z63_OG_FRAME_ROWS, p.frame_maps, p.frame_map_count) != FX_OK)
        return 0;
    fp->page = *stock;
    fp->descriptor = *sd;
    fp->descriptor.rows = (uintptr_t)fp->rows;
    fp->descriptor.events = (uintptr_t)fp->events;
    fp->page.descriptor = (uintptr_t)&fp->descriptor;
    fp->installed = 1u;
    return &fp->page;
}

/* --- Service ABI helpers & handlers --- */
static int svc_file_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (!og_i_available(file_type))
        return 0;
    return kind ? fx_z63_opengate_policy_rate_allowed(file_type, kind, rate) : 1;
}

static int svc_plan_allowed(uint32_t file_type, uint32_t kind) {
    return og_i_available(file_type) && og_i_kind_allowed(file_type, kind);
}

static uint64_t og_scale_bps(uint64_t bps, uint64_t num, uint64_t den) {
    uint64_t scaled = bps / den * num + (bps % den) * num / den;
    return scaled ? scaled : bps;
}

uint64_t og_i_prores_row_bps(volatile uint64_t *row, uint64_t bps, uint32_t file_type) {
    uint64_t num, den;
    if (!bps || file_type != fx_z63_opengate_latched_file_type() ||
        !fx_z63_opengate_prores_row(row, &num, &den))
        return bps;
    return og_scale_bps(bps, num, den);
}

static uint64_t svc_prores_row_bps(uint32_t file_type, uint32_t kind, uint64_t stock_bps) {
    uint32_t stock_w = 0u, stock_h = 0u, open_h = 0u;
    if (!stock_bps || !svc_plan_allowed(file_type, kind) ||
        !fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open_h))
        return stock_bps;
    return og_scale_bps(stock_bps, open_h, stock_h);
}

static uint32_t svc_record_height(uint32_t file_type, uint32_t kind) {
    uint32_t stock_w = 0u, stock_h = 0u, open_h = 0u;
    if (!svc_plan_allowed(file_type, kind) ||
        !fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open_h))
        return 0u;
    return open_h;
}

static int policy_owner(const FxPlatformOwner *owner, uint64_t token) {
    const OgPolicyHook *hook = &og_i_state.hook;
    return owner && atomic_load_explicit(&hook->lease, memory_order_acquire) == token &&
           atomic_load_explicit(&hook->owner, memory_order_acquire) == owner->owner &&
           atomic_load_explicit(&hook->generation, memory_order_acquire) == owner->generation;
}

static FxResult og_policy_call(const FxPlatformOwner *owner, uint64_t token,
                               const FxServiceRequest *q, FxServiceReply *a) {
    if (!owner || !q || !a)
        return FX_ARGUMENT;
    FxZ63OpenGatePolicySet set;
    if (q->bytes != (uint32_t)sizeof(set))
        return FX_ARGUMENT;
    og_i_copy(&set, q->data, sizeof(set));
    if (set.expected_revision != fx_z63_opengate_policy_revision())
        return FX_STALE;
    if (!og_i_policy_valid(&set.p))
        return FX_ARGUMENT;
    OgPolicyHook *hook = &og_i_state.hook;
    if (og_i_record_busy() || (atomic_load_explicit(&hook->detached, memory_order_acquire) &&
                               !og_i_policy_restore()))
        return FX_BUSY;
    if (atomic_load_explicit(&hook->valid, memory_order_acquire) && !policy_owner(owner, token))
        return FX_STALE;
    if (fx_z63_opengate_routes_check(0) != FW_ROUTE_READY)
        return FX_INTEGRITY;
    if (og_i_cbs.register_page_override && og_i_cbs.register_page_override(
            Z63_OG_FRAME_PAGE_ID, set.p.frame_map_count ? og_frame_page_override : 0) != 0)
        return FX_BUSY;
    og_i_policy_store(&set.p);
    og_i_frame_page_invalidate();
    atomic_store_explicit(&hook->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&hook->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&hook->lease, token, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
    a->value[0] = og_i_revision_bump();
    return FX_OK;
}

static FxResult og_select_op(uint32_t op, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63OpenGateSelect req;
    if (q->bytes != (uint32_t)sizeof(req))
        return FX_ARGUMENT;
    og_i_copy(&req, q->data, sizeof(req));
    if (req.reserved)
        return FX_ARGUMENT;
    if (op == FX_Z63_OPENGATE_STATUS) {
        uint32_t kind = 0u, rate = 0u;
        int chosen = og_i_chosen(req.file_type, &kind, &rate);
        FxZ63OpenGateStatus st;
        st.file_type = req.file_type;
        st.allowed = (uint32_t)svc_file_allowed(req.file_type, 0u, 0u);
        st.kind = chosen ? kind : 0u;
        st.rate = chosen ? rate : 0u;
        st.plan_kind = fx_z63_opengate_plan_kind();
        st.latched_file_type = fx_z63_opengate_latched_file_type();
        st.reserved = 0u;
        st.revision = fx_z63_opengate_policy_revision();
        og_i_copy(a->data, &st, sizeof(st));
        a->bytes = (uint32_t)sizeof(st);
        return FX_OK;
    }
    if (op == FX_Z63_OPENGATE_SELECT) {
        if (!svc_file_allowed(req.file_type, req.kind, req.rate))
            return FX_CAPABILITY;
        if (og_i_record_busy())
            return FX_BUSY;
        return og_i_select_for_file(req.file_type, req.kind, req.rate) ? FX_OK : FX_CAPABILITY;
    }
    a->value[0] = (uint64_t)(uint32_t)svc_file_allowed(req.file_type, req.kind, req.rate);
    return FX_OK;
}

static FxResult og_dispatch_call(const FxPlatformOwner *owner, uint64_t token,
                                 uint32_t op, const FxServiceRequest *q,
                                 FxServiceReply *a) {
    if (!q || !a)
        return FX_ARGUMENT;
    a->bytes = 0u;
    if (op == FX_Z63_OPENGATE_POLICY)
        return og_policy_call(owner, token, q, a);
    if ((op == FX_Z63_OPENGATE_SELECT || op == FX_Z63_OPENGATE_CLEAR) &&
        (!og_i_policy_ready() || !policy_owner(owner, token)))
        return FX_STALE;
    if (op == FX_Z63_OPENGATE_STATUS || op == FX_Z63_OPENGATE_SELECT ||
        op == FX_Z63_OPENGATE_FILE_ALLOWED)
        return og_select_op(op, q, a);
    if (op == FX_Z63_OPENGATE_CLEAR) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (og_i_record_busy())
            return FX_BUSY;
        og_i_clear_selection();
        return FX_OK;
    }
    if (op == FX_Z63_OPENGATE_RECORD_HEIGHT) {
        FxZ63OpenGateHeight req;
        if (q->bytes != (uint32_t)sizeof(req))
            return FX_ARGUMENT;
        og_i_copy(&req, q->data, sizeof(req));
        if (req.reserved)
            return FX_ARGUMENT;
        a->value[0] = svc_record_height(req.file_type, req.kind);
        return FX_OK;
    }
    if (op == FX_Z63_OPENGATE_PRORES_ROW_BPS) {
        FxZ63OpenGateRowBps req;
        if (q->bytes != (uint32_t)sizeof(req))
            return FX_ARGUMENT;
        og_i_copy(&req, q->data, sizeof(req));
        const uint64_t stock_bps = (uint64_t)req.bps[0] | ((uint64_t)req.bps[1] << 32);
        a->value[0] = svc_prores_row_bps(req.file_type, req.kind, stock_bps);
        return FX_OK;
    }
    return FX_ARGUMENT;
}

FxResult og_i_svc_call(FxPlatformOwner *owner, uint32_t op,
                       const FxServiceRequest *q, FxServiceReply *a) {
    uint64_t token = atomic_load_explicit(&og_i_state.hook.lease, memory_order_acquire);
    return og_dispatch_call(owner, token, op, q, a);
}

void og_i_svc_stop(void) {
    OgPolicyHook *hook = &og_i_state.hook;
    if (atomic_load_explicit(&hook->valid, memory_order_acquire)) {
        atomic_store_explicit(&hook->detached, 1u, memory_order_release);
        (void)og_i_policy_restore();
    } else if (!og_i_record_busy()) {
        og_i_clear_selection();
    }
}

FxResult og_i_svc_shared(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                         const FxServiceRequest *q, FxServiceReply *a) {
    if (!owner)
        return FX_ARGUMENT;
    OgPolicyHook *hook = &og_i_state.hook;
    if (op == FX_RESOURCE_ATTACH)
        return FX_OK;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (atomic_load_explicit(&hook->valid, memory_order_acquire) && !policy_owner(owner, token))
            return FX_STALE;
        if (atomic_load_explicit(&hook->valid, memory_order_acquire)) {
            atomic_store_explicit(&hook->detached, 1u, memory_order_release);
            (void)og_i_policy_restore();
        }
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL)
        return FX_CAPABILITY;
    if (!q || !a || q->arg[3] || q->arg[2] > UINT32_MAX)
        return FX_ARGUMENT;
    return og_dispatch_call(owner, token, (uint32_t)q->arg[2], q, a);
}

void fx_z63_opengate_diag(FxZ63OpenGateDiag *out) {
    if (!out)
        return;
    out->prores_row_hits = atomic_load_explicit(&og_i_state.prores_row_hits, memory_order_relaxed);
    out->prores_container_hits = atomic_load_explicit(&og_i_state.prores_container_hits, memory_order_relaxed);
    out->revision = atomic_load_explicit(&og_i_state.hook.revision, memory_order_acquire);
    out->policy_valid = atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire);
    out->policy_detached = atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire);
    out->latched_kind = atomic_load_explicit(&og_i_state.latch, memory_order_acquire);
    out->latched_file_type = atomic_load_explicit(&og_i_state.file_type, memory_order_acquire);
    out->plan_mode = atomic_load_explicit(&og_i_state.plan_mode, memory_order_acquire);
}

void fx_z63_opengate_classify_diag(uint32_t out[5]) {
    if (!out)
        return;
    out[0] = atomic_load_explicit(&og_i_cls_in0, memory_order_relaxed);
    out[1] = atomic_load_explicit(&og_i_cls_in4, memory_order_relaxed);
    out[2] = atomic_load_explicit(&og_i_cls_stock, memory_order_relaxed);
    out[3] = atomic_load_explicit(&og_i_cls_out, memory_order_relaxed);
    out[4] = atomic_load_explicit(&og_i_cls_hits, memory_order_relaxed);
}
