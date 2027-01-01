/* z63.opengate v2 PIE-safe FxZ63ModuleService for Nikon Z6III C2.01.
 * Core state, policy seqlock, sync table, callbacks, and service registration.
 * Split companions: opengate_ops.c, opengate_nraw.c, opengate_hooks.c.
 *
 * - All firmware hex addresses live solely in opengate_addrs.h (R-ARCH-11).
 * - Exports: extern const FxZ63ModuleService fx_z63_opengate_service; */
#include "services.h"
#include "opengate_internal.h"

static const OgSyncWord k_og_sync[] = {
    {Z63_OG_SYNC_0_ADDR, 3432u, 4040u, 0u},
    {Z63_OG_SYNC_1_ADDR, 3432u, 4040u, 0u},
    {Z63_OG_SYNC_2_ADDR, 3432u, 4038u, 4u},
    {Z63_OG_SYNC_3_ADDR, 3432u, 4038u, 4u},
    {Z63_OG_SYNC_4_ADDR, 2288u, 2692u, 4u},
    {Z63_OG_SYNC_5_ADDR, 3432u, 4040u, 0u},
    {Z63_OG_SYNC_6_ADDR, 3402u, 4032u, 6u},
    {Z63_OG_SYNC_7_ADDR, 14u,   4u,    6u},
    {Z63_OG_SYNC_8_ADDR, 2268u, 2688u, 4u},
    {Z63_OG_SYNC_9_ADDR, 10u,   2u,    4u},
};

uintptr_t fx_z63_opengate_host_base;

OgState og_i_state;
FxZ63OpenGateCallbacks og_i_cbs;
_Atomic uint32_t og_i_cls_in0, og_i_cls_in4, og_i_cls_stock, og_i_cls_out, og_i_cls_hits;
static atomic_flag s_og_fix_lock = ATOMIC_FLAG_INIT;

/* --- Low-level byte/memory helpers --- */
void og_i_copy(void *dst, const void *src, size_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < bytes; ++i)
        d[i] = s[i];
}

void og_i_zero(void *dst, size_t bytes) {
    uint8_t *d = (uint8_t *)dst;
    for (size_t i = 0u; i < bytes; ++i)
        d[i] = 0u;
}

uintptr_t og_i_addr(uintptr_t address) {
    return fx_z63_opengate_host_base && address >= Z63_OG_HOST_SPAN_BEGIN &&
                   address < Z63_OG_HOST_SPAN_END
               ? fx_z63_opengate_host_base + (address - Z63_OG_HOST_SPAN_BEGIN)
               : address;
}

uint8_t og_i_in8(uintptr_t address) {
    return *(const volatile uint8_t *)og_i_addr(address);
}

uint16_t og_i_ld16(uintptr_t address) {
    return *(const volatile uint16_t *)og_i_addr(address);
}

uint32_t og_i_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)og_i_addr(address);
}

void og_i_st16(uintptr_t address, uint16_t value) {
    *(volatile uint16_t *)og_i_addr(address) = value;
}

/* --- Optional callback adapters (safe defaults when unregistered) --- */
void fx_z63_opengate_set_callbacks(const FxZ63OpenGateCallbacks *cbs) {
    if (!cbs) {
        og_i_zero(&og_i_cbs, sizeof(og_i_cbs));
        return;
    }
    og_i_cbs = *cbs;
}

int og_i_h265_active(void) {
    return og_i_cbs.record_h265_active ? og_i_cbs.record_h265_active() : 0;
}

int og_i_record_busy(void) {
    return fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE ||
           (og_i_cbs.record_busy && og_i_cbs.record_busy());
}

uint32_t og_i_menu_file_type(void) {
    return og_i_cbs.menu_file_type ? og_i_cbs.menu_file_type() : 0u;
}

static int og_file_supported(uint32_t file_type) {
    return file_type == FX_Z63_OG_FILE_NRAW ||
           file_type == FX_Z63_OG_FILE_PRORES_422 ||
           file_type == FX_Z63_OG_FILE_PRORES_RAW ||
           file_type == FX_Z63_OG_FILE_H265_8BIT ||
           file_type == FX_Z63_OG_FILE_H265_10BIT;
}

int og_i_kind_allowed(uint32_t file_type, uint32_t kind) {
    if (file_type == FX_Z63_OG_FILE_H265_8BIT ||
        file_type == FX_Z63_OG_FILE_H265_10BIT)
        return kind == FX_Z63_OG_KIND_H265;
    return kind == FX_Z63_OG_KIND_4K || kind == FX_Z63_OG_KIND_6K;
}

int og_i_available(uint32_t file_type) {
    if (!og_file_supported(file_type) || !fx_z63_service_master_allowed() || !og_i_policy_ready())
        return 0;
    return og_i_cbs.feature_allowed && og_i_cbs.feature_allowed(file_type);
}

/* --- Policy seqlock --- */
void og_i_policy_store(const FxZ63OpenGatePolicy *p) {
    OgPolicyHook *hook = &og_i_state.hook;
    const uint32_t *src = (const uint32_t *)p;
    const uint32_t count = (uint32_t)(sizeof(*p) / sizeof(uint32_t));
    uint32_t seq = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (seq >= UINT32_MAX - 2u)
        seq = 0u;
    atomic_store_explicit(&hook->sequence, seq + 1u, memory_order_release);
    for (uint32_t i = 0u; i < count; ++i)
        atomic_store_explicit(&hook->words[i], src[i], memory_order_relaxed);
    atomic_store_explicit(&hook->valid, 1u, memory_order_relaxed);
    atomic_store_explicit(&hook->sequence, seq + 2u, memory_order_release);
}

void og_i_policy_clear(void) {
    OgPolicyHook *hook = &og_i_state.hook;
    uint32_t seq = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (seq >= UINT32_MAX - 2u)
        seq = 0u;
    atomic_store_explicit(&hook->sequence, seq + 1u, memory_order_release);
    atomic_store_explicit(&hook->valid, 0u, memory_order_relaxed);
    atomic_store_explicit(&hook->owner, 0u, memory_order_release);
    atomic_store_explicit(&hook->generation, 0u, memory_order_release);
    atomic_store_explicit(&hook->detached, 0u, memory_order_release);
    atomic_store_explicit(&hook->lease, 0u, memory_order_release);
    atomic_store_explicit(&hook->sequence, seq + 2u, memory_order_release);
}

int og_i_policy_load(FxZ63OpenGatePolicy *out) {
    if (!out)
        return 0;
    const OgPolicyHook *hook = &og_i_state.hook;
    uint32_t seq = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!seq || (seq & 1u) ||
        !atomic_load_explicit(&hook->valid, memory_order_acquire) ||
        atomic_load_explicit(&hook->detached, memory_order_acquire))
        return 0;
    uint32_t *dst = (uint32_t *)out;
    const uint32_t count = (uint32_t)(sizeof(*out) / sizeof(uint32_t));
    for (uint32_t i = 0u; i < count; ++i)
        dst[i] = atomic_load_explicit(&hook->words[i], memory_order_relaxed);
    atomic_thread_fence(memory_order_acquire);
    return atomic_load_explicit(&hook->sequence, memory_order_acquire) == seq &&
           !atomic_load_explicit(&hook->detached, memory_order_acquire);
}

int og_i_policy_ready(void) {
    const OgPolicyHook *hook = &og_i_state.hook;
    uint32_t seq = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!seq || (seq & 1u) ||
        !atomic_load_explicit(&hook->valid, memory_order_acquire) ||
        atomic_load_explicit(&hook->detached, memory_order_acquire))
        return 0;
    atomic_thread_fence(memory_order_acquire);
    return atomic_load_explicit(&hook->sequence, memory_order_acquire) == seq &&
           !atomic_load_explicit(&hook->detached, memory_order_acquire);
}

int og_i_policy_valid(const FxZ63OpenGatePolicy *p) {
    if (!p)
        return 0;
    if (p->reserved[0] || p->reserved[1] || p->reserved[2] || p->reserved[3])
        return 0;
    if (p->classify_first > p->classify_last || p->frame_map_count > 14u)
        return 0;
    for (uint32_t i = 0u; i < p->frame_map_count; ++i) {
        const FxZ63OpenGateRowMap *m = &p->frame_maps[i];
        if (m->pad || m->index >= FX_Z63_OG_FRAME_ROWS ||
            m->twin_index >= FX_Z63_OG_FRAME_ROWS)
            return 0;
    }
    return p->frame_add && p->frame_add <= 0x100u &&
           p->frame8_first <= p->frame8_last &&
           p->frame10_first <= p->frame10_last &&
           p->frame8_last <= UINT32_MAX - p->frame_add &&
           p->frame10_last <= UINT32_MAX - p->frame_add;
}

uint32_t fx_z63_opengate_policy_revision(void) {
    return atomic_load_explicit(&og_i_state.hook.revision, memory_order_acquire);
}

uint32_t og_i_revision_bump(void) {
    uint32_t rev = fx_z63_opengate_policy_revision();
    if (rev != UINT32_MAX)
        rev += 1u;
    atomic_store_explicit(&og_i_state.hook.revision, rev, memory_order_release);
    return rev;
}

int fx_z63_opengate_policy_snapshot(FxZ63OpenGatePolicy *out) {
    return og_i_policy_load(out);
}

static int og_rate_allowed_policy(const FxZ63OpenGatePolicy *p, uint32_t file_type,
                                  uint32_t kind, uint32_t rate) {
    if (!p || rate >= 32u)
        return 0;
    uint32_t bit = 1u << rate;
    if (file_type == p->file_nraw) {
        if (kind == FX_Z63_OG_KIND_6K) return (p->rate_nraw_6k_mask & bit) != 0u;
        if (kind == FX_Z63_OG_KIND_4K) return (p->rate_nraw_4k_mask & bit) != 0u;
        return 0;
    }
    if (file_type == p->file_prores_422) {
        if (kind == FX_Z63_OG_KIND_6K) return (p->rate_p422_6k_mask & bit) != 0u;
        if (kind == FX_Z63_OG_KIND_4K) return (p->rate_p422_4k_mask & bit) != 0u;
        return 0;
    }
    if (file_type == p->file_prores_raw) {
        if (kind == FX_Z63_OG_KIND_6K) return (p->rate_praw_6k_mask & bit) != 0u;
        if (kind == FX_Z63_OG_KIND_4K) return (p->rate_praw_4k_mask & bit) != 0u;
        return 0;
    }
    if ((file_type == p->file_h265_8 || file_type == p->file_h265_10) &&
        kind == FX_Z63_OG_KIND_H265)
        return (p->rate_h265_mask & bit) != 0u;
    return 0;
}

int fx_z63_opengate_policy_rate_allowed(uint32_t file_type, uint32_t kind, uint32_t rate) {
    if (!og_file_supported(file_type) || !og_i_kind_allowed(file_type, kind))
        return 0;
    FxZ63OpenGatePolicy p;
    if (!og_i_policy_load(&p))
        return 0;
    return og_rate_allowed_policy(&p, file_type, kind, rate);
}

/* --- Sync, latch, plan state & ProRes geometry --- */
int og_i_fix_enter(void) {
    uint32_t spins = 0u;
    while (atomic_flag_test_and_set_explicit(&s_og_fix_lock, memory_order_acquire)) {
        if (++spins > 64u)
            return 0;
    }
    return 1;
}

void og_i_fix_leave(void) {
    atomic_flag_clear_explicit(&s_og_fix_lock, memory_order_release);
}

int og_i_running_movie(const FxZ63OpenGatePolicy *p) {
    uint32_t c = og_i_ld32(Z63_OG_PIPE_CLASS);
    return og_i_ld32(Z63_OG_PIPE_STATE) == p->pipe_running &&
           c >= p->pipe_class_first && c <= p->pipe_class_last;
}

static int slots_allow(const FxZ63OpenGatePolicy *p, uint32_t kind);

static __attribute__((noinline)) uint32_t configured_plan_kind(void) {
    FxZ63OpenGatePolicy p;
    if (!og_i_policy_load(&p))
        return 0u;
    uint32_t kind = atomic_load_explicit(&og_i_state.latch, memory_order_acquire);
    if (kind != FX_Z63_OG_KIND_4K && kind != FX_Z63_OG_KIND_6K)
        return 0u;
    if (!slots_allow(&p, kind))
        return 0u;
    uint32_t mode = atomic_load_explicit(&og_i_state.plan_mode, memory_order_acquire);
    if (og_i_ld32(Z63_OG_MOVIE_WORD) != p.movie_ready && !(mode && og_i_running_movie(&p)))
        return 0u;
    return kind;
}

uint32_t fx_z63_opengate_plan_kind(void) {
    /* Geometry tail hooks run on a firmware stack with live vector data. */
    if (!atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire))
        return 0u;
    return configured_plan_kind();
}

uint64_t fx_z63_opengate_value(uint32_t stock, uint32_t open, uint32_t size) {
    uint32_t kind = fx_z63_opengate_plan_kind();
    return kind && (!size || size == kind) ? open : stock;
}

static int slots_allow(const FxZ63OpenGatePolicy *p, uint32_t kind) {
    uint32_t file_type = atomic_load_explicit(&og_i_state.file_type, memory_order_acquire);
    if (!og_i_available(file_type) || og_i_ld32(Z63_OG_SLOT_FILE_TYPE) != file_type ||
        kind != atomic_load_explicit(&og_i_state.kind, memory_order_acquire))
        return 0;
    uint32_t rate = atomic_load_explicit(&og_i_state.rate, memory_order_acquire);
    if (file_type == p->file_nraw) {
        if (og_i_ld32(Z63_OG_SLOT_KEY_0F4E) != kind || og_i_ld32(Z63_OG_SLOT_KEY_0F50) != rate)
            return 0;
    } else {
        uint32_t base = (file_type == p->file_prores_422) ? p->prores_422_base
                                                          : p->prores_raw_base;
        if (og_i_ld32(Z63_OG_PRORES_SIZE) - base > p->prores_request_span ||
            og_i_ld32(Z63_OG_PRORES_RATE) - base > p->prores_request_span)
            return 0;
    }
    return og_rate_allowed_policy(p, file_type, kind, rate);
}

int fx_z63_opengate_slots_allow(uint32_t kind) {
    FxZ63OpenGatePolicy p;
    return og_i_policy_load(&p) && slots_allow(&p, kind);
}

uint32_t fx_z63_opengate_latched_file_type(void) {
    return atomic_load_explicit(&og_i_state.file_type, memory_order_acquire);
}

int fx_z63_opengate_prores_geometry(uint32_t file_type, uint32_t kind,
                                    uint32_t *stock_width, uint32_t *stock_height,
                                    uint32_t *open_height) {
    FxZ63OpenGatePolicy p;
    if (!stock_width || !stock_height || !open_height || !og_i_policy_load(&p))
        return 0;
    uint32_t idx = 4u;
    if (file_type == p.file_prores_422) {
        if (kind == FX_Z63_OG_KIND_6K) idx = 0u;
        else if (kind == FX_Z63_OG_KIND_4K) idx = 1u;
    } else if (file_type == p.file_prores_raw) {
        if (kind == FX_Z63_OG_KIND_6K) idx = 2u;
        else if (kind == FX_Z63_OG_KIND_4K) idx = 3u;
    }
    if (idx >= 4u || !p.prores_geom[idx][0] || !p.prores_geom[idx][1] ||
        !p.prores_geom[idx][2] || p.prores_geom[idx][2] > UINT16_MAX)
        return 0;
    *stock_width = p.prores_geom[idx][0];
    *stock_height = p.prores_geom[idx][1];
    *open_height = p.prores_geom[idx][2];
    return 1;
}

int fx_z63_opengate_prores_row(const volatile uint64_t *row, uint64_t *num,
                               uint64_t *den) {
    uint32_t kind = fx_z63_opengate_plan_kind();
    if (!kind || !row || !num || !den || !fx_z63_opengate_slots_allow(kind))
        return 0;
    uint32_t file_type = fx_z63_opengate_latched_file_type();
    uint16_t width = (uint16_t)row[0], height = (uint16_t)(row[0] >> 16);
    uint32_t stock_w = 0u, stock_h = 0u, open = 0u;
    if (!fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open) ||
        width != stock_w || height != stock_h)
        return 0;
    /* The high word of the copied row is the frame-rate numerator. */
    *(volatile uint64_t *)row = (row[0] & ~UINT64_C(0xffff0000)) | ((uint64_t)open << 16);
    (void)atomic_fetch_add_explicit(&og_i_state.prores_row_hits, 1u, memory_order_relaxed);
    *num = open;
    *den = stock_h;
    if (og_i_cbs.prores_row_notify)
        og_i_cbs.prores_row_notify(file_type, kind, *num, *den);
    return 1;
}

int fx_z63_opengate_sync(uint32_t kind) {
    int clean = 1;
    const size_t n = sizeof(k_og_sync) / sizeof(k_og_sync[0]);
    for (size_t i = 0u; i < n; ++i) {
        const OgSyncWord *word = &k_og_sync[i];
        uint16_t want = (kind && (!word->kind || word->kind == kind)) ? word->open : word->stock;
        uint16_t other = (want == word->open) ? word->stock : word->open;
        uint16_t value = og_i_ld16(word->address);
        if (value == want)
            continue;
        if (value == other)
            og_i_st16(word->address, want);
        if (og_i_ld16(word->address) != want)
            clean = 0;
    }
    if (!clean) {
        for (size_t i = 0u; i < n; ++i) {
            const OgSyncWord *word = &k_og_sync[i];
            if (og_i_ld16(word->address) == word->open)
                og_i_st16(word->address, word->stock);
        }
    }
    og_i_restore_plans(clean ? kind : 0u);
    return clean;
}

void og_i_latch(uint32_t kind, uint32_t mode) {
    if (!mode)
        atomic_store_explicit(&og_i_state.plan_mode, 0u, memory_order_release);
    atomic_store_explicit(&og_i_state.latch, kind, memory_order_release);
    if (mode)
        atomic_store_explicit(&og_i_state.plan_mode, 1u, memory_order_release);
}

void og_i_reset_geometry(void) {
    og_i_latch(0u, 0u);
    og_i_clear_selection();
    atomic_thread_fence(memory_order_seq_cst);
    (void)fx_z63_opengate_sync(0u);
}

int og_i_policy_restore(void) {
    if (!atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire))
        return 0;
    if (og_i_record_busy() || og_i_ld32(Z63_OG_MOVIE_WORK) || og_i_ld32(Z63_OG_MOVIE_OUT))
        return 0;
    if (!og_i_fix_enter())
        return 0;
    og_i_reset_geometry();
    if (og_i_cbs.register_page_override &&
        og_i_cbs.register_page_override(Z63_OG_FRAME_PAGE_ID, 0) != 0) {
        og_i_fix_leave();
        return 0;
    }
    og_i_frame_page_invalidate();
    og_i_policy_clear();
    og_i_fix_leave();
    return 1;
}

const FxZ63ModuleService fx_z63_opengate_service = {
    .call = og_i_svc_call,
    .stop = og_i_svc_stop,
    .shared = og_i_svc_shared,
};
