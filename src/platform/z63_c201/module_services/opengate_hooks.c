/* z63.opengate v2 stock NOR wrappers and route hooks. */
#include "opengate_internal.h"

#if defined(__aarch64__) && defined(FX_FREESTANDING)
#define OG_CALL_STOCK(addr, a0, a1, a2, a3, a4, a5, a6, a7) \
    (((OgStockFn)(uintptr_t)(addr))(a0, a1, a2, a3, a4, a5, a6, a7))
#define OG_DEF_STOCK(name, addr)                                               \
    static uint64_t name(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,   \
                         uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) { \
        return OG_CALL_STOCK(addr, a0, a1, a2, a3, a4, a5, a6, a7);            \
    }
OG_DEF_STOCK(stock_row_state,      Z63_OG_STOCK_ROW_STATE)
OG_DEF_STOCK(stock_cursor,         Z63_OG_STOCK_CURSOR)
OG_DEF_STOCK(stock_mark,           Z63_OG_STOCK_MARK)
OG_DEF_STOCK(stock_lookup,         Z63_OG_STOCK_LOOKUP)
OG_DEF_STOCK(stock_plan,           Z63_OG_STOCK_PLAN)
OG_DEF_STOCK(stock_nraw_header,    Z63_OG_STOCK_NRAW_HEADER)
OG_DEF_STOCK(stock_prores_cont,    Z63_OG_STOCK_PRORES_CONT)
OG_DEF_STOCK(stock_prores_raw_cont, Z63_OG_STOCK_PRORES_RAW_CONT)
OG_DEF_STOCK(stock_applier,        Z63_OG_STOCK_APPLIER)
OG_DEF_STOCK(stock_dims,           Z63_OG_STOCK_DIMS)
OG_DEF_STOCK(stock_memcpy,         Z63_OG_STOCK_MEMCPY)
OG_DEF_STOCK(stock_leaf_eb40,      Z63_OG_STOCK_LEAF_EB40)
OG_DEF_STOCK(stock_leaf_ebc0,      Z63_OG_STOCK_LEAF_EBC0)
OG_DEF_STOCK(stock_leaf_ec38,      Z63_OG_STOCK_LEAF_EC38)
OG_DEF_STOCK(stock_leaf_ee00,      Z63_OG_STOCK_LEAF_EE00)
OG_DEF_STOCK(stock_classify,       Z63_OG_STOCK_CLASSIFY)
#define OG_A3_RANGE(a) ((a) >= Z63_OG_A3_MIN && (a) < Z63_OG_A3_MAX)
#else
#define OG_DECL_STOCK(sym) \
    extern uint64_t sym(uint64_t, uint64_t, uint64_t, uint64_t, \
                        uint64_t, uint64_t, uint64_t, uint64_t);
OG_DECL_STOCK(fx_z63_og_stock_row_state)
OG_DECL_STOCK(fx_z63_og_stock_cursor)
OG_DECL_STOCK(fx_z63_og_stock_mark)
OG_DECL_STOCK(fx_z63_og_stock_lookup)
OG_DECL_STOCK(fx_z63_og_stock_plan)
OG_DECL_STOCK(fx_z63_og_stock_nraw_header)
OG_DECL_STOCK(fx_z63_og_stock_prores_container)
OG_DECL_STOCK(fx_z63_og_stock_prores_raw_container)
OG_DECL_STOCK(fx_z63_og_stock_applier)
OG_DECL_STOCK(fx_z63_og_stock_dims)
OG_DECL_STOCK(fx_z63_og_stock_memcpy)
OG_DECL_STOCK(fx_z63_og_stock_leaf_eb40)
OG_DECL_STOCK(fx_z63_og_stock_leaf_ebc0)
OG_DECL_STOCK(fx_z63_og_stock_leaf_ec38)
OG_DECL_STOCK(fx_z63_og_stock_leaf_ee00)
OG_DECL_STOCK(fx_z63_og_stock_classify)
#define stock_row_state       fx_z63_og_stock_row_state
#define stock_cursor          fx_z63_og_stock_cursor
#define stock_mark            fx_z63_og_stock_mark
#define stock_lookup          fx_z63_og_stock_lookup
#define stock_plan            fx_z63_og_stock_plan
#define stock_nraw_header     fx_z63_og_stock_nraw_header
#define stock_prores_cont     fx_z63_og_stock_prores_container
#define stock_prores_raw_cont fx_z63_og_stock_prores_raw_container
#define stock_applier         fx_z63_og_stock_applier
#define stock_dims            fx_z63_og_stock_dims
#define stock_memcpy          fx_z63_og_stock_memcpy
#define stock_leaf_eb40       fx_z63_og_stock_leaf_eb40
#define stock_leaf_ebc0       fx_z63_og_stock_leaf_ebc0
#define stock_leaf_ec38       fx_z63_og_stock_leaf_ec38
#define stock_leaf_ee00       fx_z63_og_stock_leaf_ee00
#define stock_classify        fx_z63_og_stock_classify
#define OG_A3_RANGE(a)        ((a) != 0u)
#endif

static uint32_t og_plan_selects(uintptr_t spec, uint32_t flags,
                                const FxZ63OpenGatePolicy *p) {
    if (!spec)
        return 0u;
    uint32_t type = og_i_ld32(spec), area = og_i_ld32(spec + 4u);
    uint32_t bit = type < 32u ? (1u << type) : 0u;
    if (bit & p->select_always_mask)
        return 1u;
    if (bit & p->select_ext_mask) {
        if (og_i_ld32(spec + 8u) >= p->select_ext_min)
            return area < 32u && ((p->select_ext_areas_mask >> area) & 1u) ? 1u : 0u;
        if (bit & p->select_noext_area4_mask)
            return area == p->plan_area ? 1u : 0u;
    } else if (bit & p->select_area4_mask) {
        return area == p->plan_area ? 1u : 0u;
    } else if (bit & p->select_area45_mask) {
        return (area == p->plan_area || area == p->plan_area + 1u) ? 1u : 0u;
    }
    return ((flags & p->select_flags_mask) != 0u &&
            area <= p->select_fallback_max_area) ? 1u : 0u;
}

uint64_t fx_z63_frame_row_state(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if ((uint32_t)a2 == 1u && og_i_frame_row_allowed((void *)(uintptr_t)a0, (uint32_t)a1))
        a2 = 0u;
    return stock_row_state(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_cursor(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    a1 = og_i_frame_map_id((void *)(uintptr_t)a0, (uint32_t)a1);
    return stock_cursor(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_mark(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    a1 = og_i_frame_map_id((void *)(uintptr_t)a0, (uint32_t)a1);
    return stock_mark(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_frame_select(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint32_t type = og_i_menu_file_type(), row = (uint32_t)a3;
    FxZ63OpenGatePolicy p;
    if (type == FX_Z63_OG_FILE_NRAW) {
        uint64_t index = stock_lookup(a0, a1, a2, a3, a4, a5, a6, a7);
        /* The stock lookup returns an index into its a1 records, or -1 on a miss. */
        if (a2 == 24u && (uint32_t)index < (uint32_t)a1 && !og_i_nraw_lookup_accepted(row))
            return UINT32_MAX;
        return index;
    }
    if (og_i_choose_row(type, row) && og_i_policy_load(&p) &&
        ((type == p.file_h265_8 && row >= p.frame8_first && row <= p.frame8_last) ||
         (type == p.file_h265_10 && row >= p.frame10_first && row <= p.frame10_last)))
        a3 = (uint64_t)(row + p.frame_add);
    return stock_lookup(a0, a1, a2, a3, a4, a5, a6, a7);
}

static void og_refresh_idle_latch(void) {
    uint32_t want = 0u;
    (void)og_i_chosen(og_i_ld32(Z63_OG_SLOT_FILE_TYPE), &want, 0);
    if (want && !fx_z63_opengate_slots_allow(want))
        want = 0u;
    if (!fx_z63_opengate_sync(want)) {
        (void)fx_z63_opengate_sync(0u);
        want = 0u;
    }
    uint32_t latched = atomic_load_explicit(&og_i_state.latch, memory_order_acquire);
    uint32_t mode = atomic_load_explicit(&og_i_state.plan_mode, memory_order_acquire);
    if (latched != want || !mode)
        og_i_latch(want, 1u);
}

/* These hooks run inside Nikon's live-view tasks even with no Open Gate
 * owner. Keep the policy snapshot off their stacks on that path. A detached
 * owner still needs the original restore path before invoking Nikon. */
static __attribute__((noinline)) void og_prepare_replan(void) {
    if (atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire))
        (void)og_i_policy_restore();
    FxZ63OpenGatePolicy p;
    if (og_i_policy_load(&p) && !og_i_record_busy() && !og_i_h265_active() &&
        !og_i_ld32(Z63_OG_MOVIE_WORK) && !og_i_ld32(Z63_OG_MOVIE_OUT) && og_i_fix_enter()) {
        uint32_t mode = atomic_load_explicit(&og_i_state.plan_mode, memory_order_acquire);
        if (og_i_ld32(Z63_OG_MOVIE_WORD) == p.movie_ready) {
            og_refresh_idle_latch();
        } else if (mode) {
            og_i_latch(0u, 0u);
            atomic_thread_fence(memory_order_seq_cst);
            (void)fx_z63_opengate_sync(0u);
        }
        og_i_fix_leave();
    }
}

uint64_t fx_z63_opengate_replan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire) ||
        atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire))
        og_prepare_replan();
    return stock_applier(a0, a1, a2, a3, a4, a5, a6, a7);
}

static __attribute__((noinline)) uint64_t og_configured_plan(
    uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire))
        (void)og_i_policy_restore();
    FxZ63OpenGatePolicy p;
    if (!og_i_policy_load(&p))
        return stock_plan(a0, a1, a2, a3, a4, a5, a6, a7);
    uintptr_t spec = (uintptr_t)a2;
    uint32_t selects = og_plan_selects(spec, (uint32_t)a1, &p);
    uint64_t result = stock_plan(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!selects || !og_i_fix_enter())
        return result;
    uint32_t path = og_i_plan_path(spec, &p);
    if (og_i_h265_active()) {
        if (path == FX_Z63_OG_KIND_6K && result == (uint64_t)Z63_OG_REC6)
            (void)fx_z63_opengate_fix_plan_record(Z63_OG_REC6, Z63_OG_BLOCK_STOCK,
                                                  Z63_OG_BLOCK_OPEN, FX_Z63_OG_KIND_6K);
        og_i_fix_leave();
        return result;
    }
    /* Menu exit and quality changes can skip the single stock replan site; align
     * the latch with committed slots before the recording plan is consumed. */
    if (og_i_ld32(Z63_OG_MOVIE_WORD) == p.movie_ready &&
        !og_i_ld32(Z63_OG_MOVIE_WORK) && !og_i_ld32(Z63_OG_MOVIE_OUT) &&
        !og_i_record_busy())
        og_refresh_idle_latch();
    uint32_t kind = atomic_load_explicit(&og_i_state.latch, memory_order_acquire);
    uint32_t mode = atomic_load_explicit(&og_i_state.plan_mode, memory_order_acquire);
    if (og_i_ld32(Z63_OG_MOVIE_WORD) != p.movie_ready && !(mode && og_i_running_movie(&p))) {
        if (!path) {
            if (mode)
                og_i_latch(0u, 0u);
            atomic_thread_fence(memory_order_seq_cst);
            (void)fx_z63_opengate_sync(0u);
        }
        og_i_fix_leave();
        return result;
    }
    if ((kind != FX_Z63_OG_KIND_4K && kind != FX_Z63_OG_KIND_6K) ||
        path != kind || !fx_z63_opengate_slots_allow(kind)) {
        og_i_fix_leave();
        return result;
    }
    if (!fx_z63_opengate_sync(kind)) {
        og_i_latch(0u, 0u);
        og_i_fix_leave();
        return result;
    }
    uintptr_t record = (kind == FX_Z63_OG_KIND_6K) ? Z63_OG_REC6 : Z63_OG_REC4;
    if (result == (uint64_t)record)
        (void)fx_z63_opengate_fix_plan_record(record, Z63_OG_BLOCK_STOCK, Z63_OG_BLOCK_OPEN, kind);
    og_i_fix_leave();
    return result;
}

uint64_t fx_z63_opengate_plan(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (!atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire) &&
        !atomic_load_explicit(&og_i_state.hook.detached, memory_order_acquire))
        return stock_plan(a0, a1, a2, a3, a4, a5, a6, a7);
    return og_configured_plan(a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_opengate_nraw_header(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_nraw_header(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t kind = fx_z63_opengate_plan_kind();
    if (kind && (uint32_t)a0 == 4u && OG_A3_RANGE(a3)) {
        uintptr_t out = (uintptr_t)a3;
        uintptr_t buffer = *(const volatile uint64_t *)(out + 0x18u);
        uint32_t bytes = *(const volatile uint32_t *)(out + 0x20u);
        /* Stock stores payload + 0x48 in out+0x20 when the header exceeds 0x400. */
        if (buffer && bytes >= OG_NRAW_BUFFER_SIZE)
            (void)fx_z63_opengate_fix_nraw_header_bytes(buffer, bytes, kind);
    }
    return result;
}

static uint64_t og_prores_container(OgStockFn stock,
                                    uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t object = (uintptr_t)a0;
    uint32_t kind = fx_z63_opengate_plan_kind();
    uint32_t stock_h = 0u, open_h = 0u, stock_w = 0u;
    if (kind && object && fx_z63_opengate_slots_allow(kind)) {
        uint32_t file_type = fx_z63_opengate_latched_file_type();
        uint32_t width = og_i_ld32(object + 0x518u), height = og_i_ld32(object + 0x51cu);
        if (!fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open_h) ||
            width != stock_w || height != stock_h)
            stock_h = 0u;
        if (stock_h) {
            *(volatile uint32_t *)(uintptr_t)(object + 0x51cu) = open_h;
            (void)atomic_fetch_add_explicit(&og_i_state.prores_container_hits, 1u, memory_order_relaxed);
        }
    }
    uint64_t result = stock(a0, a1, a2, a3, a4, a5, a6, a7);
    if (stock_h)
        *(volatile uint32_t *)(uintptr_t)(object + 0x51cu) = stock_h;
    return result;
}

uint64_t fx_z63_opengate_prores_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                          uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return og_prores_container(stock_prores_cont, a0, a1, a2, a3, a4, a5, a6, a7);
}

uint64_t fx_z63_opengate_prores_raw_container(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    return og_prores_container(stock_prores_raw_cont, a0, a1, a2, a3, a4, a5, a6, a7);
}

static __attribute__((noinline)) uint64_t og_configured_dims(
    uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63OpenGatePolicy p;
    int have = og_i_policy_load(&p);
    uint32_t path = have ? og_i_plan_path((uintptr_t)a0, &p) : 0u;
    uint64_t result = stock_dims(a0, a1, a2, a3, a4, a5, a6, a7);
    uintptr_t out = (uintptr_t)a1;
    if (!have || path != FX_Z63_OG_KIND_6K || !(uint32_t)result || !out || !og_i_fix_enter())
        return result;
    if ((og_i_h265_active() || (fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K &&
                                fx_z63_opengate_slots_allow(FX_Z63_OG_KIND_6K))) &&
        og_i_ld16(out) == 6064u && og_i_ld16(out + 2u) == 3432u)
        og_i_st16(out + 2u, 4040u);
    og_i_fix_leave();
    return result;
}

uint64_t fx_z63_opengate_dims(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    if (!atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire))
        return stock_dims(a0, a1, a2, a3, a4, a5, a6, a7);
    return og_configured_dims(a0, a1, a2, a3, a4, a5, a6, a7);
}

static void og_sens_apply_6k(void) {
    if (og_i_ld16(Z63_OG_SENS_COPY1 + 6u) == 6064u &&
        og_i_row_mixed(Z63_OG_SENS_COPY1 + 2u) &&
        og_i_row_mixed(Z63_OG_SENS_COPY2 + 2u) &&
        og_i_row_mixed(Z63_OG_SENS_COPY2 + 0x58u) &&
        og_i_block_known(Z63_OG_SENS_COPY2 + 0x66u, Z63_OG_BLOCK_STOCK, Z63_OG_BLOCK_OPEN)) {
        og_i_st16(Z63_OG_SENS_COPY1 + 2u, 4040u);
        og_i_st16(Z63_OG_SENS_COPY2 + 2u, 4040u);
        og_i_st16(Z63_OG_SENS_COPY2 + 0x58u, 4040u);
        og_i_put_block(Z63_OG_SENS_COPY2 + 0x66u, Z63_OG_BLOCK_OPEN);
    }
}

uint64_t fx_z63_opengate_sens(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                              uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uint64_t result = stock_memcpy(a0, a1, a2, a3, a4, a5, a6, a7);
    if ((uintptr_t)a0 != Z63_OG_SENS_COPY2 || a2 != 0x78u ||
        !og_i_policy_ready() || !og_i_fix_enter())
        return result;
    int h265 = og_i_h265_active();
    uint32_t kind = fx_z63_opengate_plan_kind();
    if ((h265 || (kind == FX_Z63_OG_KIND_6K && fx_z63_opengate_slots_allow(kind))) &&
        (uintptr_t)a1 == Z63_OG_REC6 + 0x19cu) {
        og_sens_apply_6k();
    } else if (!h265 && kind == FX_Z63_OG_KIND_4K && fx_z63_opengate_slots_allow(kind) &&
               (uintptr_t)a1 == Z63_OG_REC4 + 0x19cu &&
               og_i_block_known(Z63_OG_SENS_COPY2 + 0x66u, Z63_OG_BLOCK_STOCK, Z63_OG_BLOCK_OPEN)) {
        og_i_put_block(Z63_OG_SENS_COPY2 + 0x66u, Z63_OG_BLOCK_OPEN);
    }
    og_i_fix_leave();
    return result;
}

static int og_apart(uintptr_t in, uintptr_t out) {
    return in && out && (out + 4u <= in || out >= in + 0x30u);
}

static int og_leaf_base(uintptr_t in) {
    return !og_i_in8(in) && og_i_ld32(in + 0x14u) == 1u &&
           og_i_ld32(in + 0x24u) - 3u <= 1u && og_i_ld32(in + 4u) == 3u;
}

uint64_t fx_z63_opengate_leaf_eb40(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = stock_leaf_eb40(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!og_i_policy_ready() || !og_apart(in, out))
        return result;
    if (og_i_h265_active() && !og_i_in8(in) && og_i_ld32(in + 4u) == 3u &&
        !(og_leaf_base(in) && og_i_ld32(in + 0x20u) == 4u) &&
        og_i_ld16(out) == 6064u && og_i_ld16(out + 2u) == 3432u) {
        og_i_st16(out + 2u, 4040u);
        return result;
    }
    if (fx_z63_opengate_plan_kind() != FX_Z63_OG_KIND_4K ||
        !og_leaf_base(in) || og_i_ld32(in + 0x20u) != 4u)
        return result;
    if (og_i_ld16(out) == 4040u && og_i_ld16(out + 2u) == 2288u)
        og_i_st16(out + 2u, 2692u);
    return result;
}

uint64_t fx_z63_opengate_leaf_ebc0(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = stock_leaf_ebc0(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!og_i_policy_ready() || !og_apart(in, out))
        return result;
    if (og_i_h265_active() && !og_i_in8(in) && og_i_ld32(in + 4u) == 3u &&
        og_i_ld16(out) == 6064u && og_i_ld16(out + 2u) == 3432u) {
        og_i_st16(out + 2u, 4040u);
        return result;
    }
    uint32_t kind = fx_z63_opengate_plan_kind();
    if ((kind != FX_Z63_OG_KIND_4K && kind != FX_Z63_OG_KIND_6K) || !og_leaf_base(in))
        return result;
    if (kind == FX_Z63_OG_KIND_4K && og_i_ld32(in + 0x20u) == 4u &&
        og_i_ld16(out) == 4040u && og_i_ld16(out + 2u) == 2276u)
        og_i_st16(out + 2u, 2692u);
    else if (kind == FX_Z63_OG_KIND_6K && og_i_ld32(in + 0x20u) != 4u &&
             og_i_ld16(out) == 6060u && og_i_ld16(out + 2u) == 3410u)
        og_i_st16(out + 2u, 4040u);
    return result;
}

uint64_t fx_z63_opengate_leaf_ec38(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = stock_leaf_ec38(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!og_i_policy_ready() || !og_apart(in, out) ||
        fx_z63_opengate_plan_kind() != FX_Z63_OG_KIND_4K ||
        !og_leaf_base(in) || og_i_ld32(in + 0x20u) != 4u)
        return result;
    if (og_i_ld16(out + 2u) == 2268u &&
        og_i_ld16(out) == (og_i_ld32(in + 0x1cu) == 1u ? 3466u : 4032u))
        og_i_st16(out + 2u, 2688u);
    return result;
}

static uint32_t og_ee00_selector(uintptr_t in) {
    uint32_t a = og_i_ld32(in + 0x2cu), b = og_i_ld32(in + 0x20u);
    if (a)
        return b == 2u ? 7u : b == 1u ? 2u : b;
    return og_i_in8(in + 0x28u) ? 1u : b;
}

static int og_ee00_base(uintptr_t in) {
    return !og_i_in8(in) && og_i_ld32(in + 0x14u) == 1u &&
           og_i_ld32(in + 0x24u) - 3u > 1u && og_i_ld32(in + 0x0cu) == 4u;
}

uint64_t fx_z63_opengate_leaf_ee00(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0, out = (uintptr_t)a1;
    uint64_t result = stock_leaf_ee00(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!og_i_policy_ready() || !og_apart(in, out) || !og_ee00_base(in))
        return result;
    uint32_t sel = og_ee00_selector(in);
    if (og_i_h265_active() && og_i_ld32(in + 0x1cu) != 1u && sel == 2u &&
        og_i_ld16(out) == 5760u && og_i_ld16(out + 2u) == 3240u) {
        og_i_st16(out + 2u, 3840u);
        return result;
    }
    if (fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K && sel == 7u &&
        og_i_ld16(out) == 6048u && og_i_ld16(out + 2u) == 3402u)
        og_i_st16(out + 2u, 4032u);
    return result;
}

static __attribute__((noinline)) uint64_t og_classify_policy(uintptr_t in, uint32_t in0, uint64_t result) {
    uint64_t mapped = result;
    FxZ63OpenGatePolicy p;
    if (og_i_policy_load(&p)) {
        uint32_t kind = fx_z63_opengate_plan_kind();
        if (((kind == FX_Z63_OG_KIND_4K || kind == FX_Z63_OG_KIND_6K) || og_i_h265_active()) &&
            in && in0 == p.classify_in0 &&
            (uint32_t)result >= p.classify_first &&
            (uint32_t)result <= p.classify_last) {
            mapped = p.classify_mode;
            (void)atomic_fetch_add_explicit(&og_i_cls_hits, 1u, memory_order_relaxed);
        }
    }
    return mapped;
}

uint64_t fx_z63_opengate_classify(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    uintptr_t in = (uintptr_t)a0;
    uint64_t result = stock_classify(a0, a1, a2, a3, a4, a5, a6, a7);
    uint64_t mapped = result;
    uint32_t in0 = in ? og_i_ld32(in) : 0u;
    uint32_t in4 = in ? og_i_ld32(in + 4u) : 0u;
    if (atomic_load_explicit(&og_i_state.hook.valid, memory_order_acquire))
        mapped = og_classify_policy(in, in0, result);
    atomic_store_explicit(&og_i_cls_in0, in0, memory_order_relaxed);
    atomic_store_explicit(&og_i_cls_in4, in4, memory_order_relaxed);
    atomic_store_explicit(&og_i_cls_stock, (uint32_t)result, memory_order_relaxed);
    atomic_store_explicit(&og_i_cls_out, (uint32_t)mapped, memory_order_relaxed);
    return mapped;
}
