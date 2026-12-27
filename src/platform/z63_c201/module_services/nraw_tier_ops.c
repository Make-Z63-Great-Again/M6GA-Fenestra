/* camera.video.codec_nraw v2 route checks and live hook operations. */
#include "nraw_tier_internal.h"
#include "port_opengate.h"

static const struct { uint64_t at; uint32_t stock; } k_nraw_sites[] = {
    {Z63_NRAW_BL1_SITE, Z63_NRAW_BL1_STOCK},
    {Z63_NRAW_BL2_SITE, Z63_NRAW_BL2_STOCK},
    {Z63_NRAW_ROW_STORE_SITE, Z63_NRAW_ROW_STORE_STOCK},
};

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static uint64_t stock_budget(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return ((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t,
                          uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_NRAW_STOCK_BUDGET)(
        a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint32_t stock_video_get(uint32_t key, uint32_t *value)
{
    return ((uint32_t (*)(uint32_t, uint32_t *))(uintptr_t)Z63_NRAW_VIDEO_GET)(key, value);
}
static int nraw_request_ok(uintptr_t p)
{
    return p >= Z63_NRAW_DRAM_MIN && p <= Z63_NRAW_DRAM_END - Z63_NRAW_REQUEST_SPAN;
}
static uint32_t nraw_row_word(uint32_t row, uint32_t word_index)
{
    if (row >= Z63_NRAW_ROW_TABLE_ROWS || word_index >= Z63_NRAW_ROW_TABLE_WORDS)
        return 0u;
    return fx_z63_nraw_stock_row_word(row, word_index);
}
#else
extern uint64_t fx_z63_nraw_host_stock(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
extern uint32_t fx_z63_nraw_video_get(uint32_t key, uint32_t *value);
extern uint32_t fx_test_z63_r3d_table_word(uint32_t row, uint32_t word);

static uint64_t stock_budget(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                             uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    return fx_z63_nraw_host_stock(a0, a1, a2, a3, a4, a5, a6, a7);
}
static uint32_t stock_video_get(uint32_t key, uint32_t *value)
{
    return fx_z63_nraw_video_get(key, value);
}
static int nraw_request_ok(uintptr_t p)
{
    return p != 0u;
}
static uint32_t nraw_row_word(uint32_t row, uint32_t word_index)
{
    if (row >= Z63_NRAW_ROW_TABLE_ROWS || word_index >= Z63_NRAW_ROW_TABLE_WORDS)
        return 0u;
    return fx_test_z63_r3d_table_word(row, word_index);
}
#endif

static uint32_t nraw_ld32(uintptr_t address)
{
    return *(const volatile uint32_t *)address;
}

static void nraw_st32(uintptr_t address, uint32_t value)
{
    *(volatile uint32_t *)address = value;
}

uint32_t fxi_nraw_bytes(const FxZ63NrawPolicySet *policy, uint32_t index, uint32_t dims)
{
    if (!policy || index >= policy->index_count || !policy->factor_den ||
        !policy->bytes_align)
        return 0u;
    uint64_t bytes = (uint64_t)policy->factor10[index] *
                     (dims & UINT32_C(0xffff)) * (dims >> 16) /
                     policy->factor_den;
    const uint64_t align = policy->bytes_align;
    bytes = (bytes + align - 1u) & ~(align - 1u);
    return bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
}

/* A request and the time table can still describe the stock 6K frame.
 * Use the live area for both index selection and the stock budget calculation. */
static uint32_t nraw_cost_dims(const FxZ63NrawPolicySet *policy, uint32_t dims)
{
    if (policy->open_rows && dims == (6060u | (3410u << 16)) &&
        fx_z63_opengate_plan_kind() == FX_Z63_OG_KIND_6K &&
        fx_z63_opengate_latched_file_type() == FX_Z63_OG_FILE_NRAW &&
        fx_z63_opengate_slots_allow(FX_Z63_OG_KIND_6K))
        return 6060u | (4040u << 16);
    return dims;
}

static uint32_t nraw_mapped_index(const FxZ63NrawPolicySet *p, uint32_t tier,
                                  uint32_t index, uint32_t dims, uint32_t *capped)
{
    const uint32_t width = dims & UINT16_MAX;
    if (!p->open_rows || (dims >> 16) != p->open_rows ||
        width < p->open_width_min || width > p->open_width_max)
        return p->lease_map[tier][index];
    const uint32_t mapped = p->open_lease_map[tier][index];
    if (fxi_nraw_bytes(p, mapped, dims) <= p->open_usable_bytes)
        return mapped;
    if (capped)
        *capped = 1u;
    return p->cap_index;
}

uint32_t fx_z63_nraw_routes_check(int32_t *detail)
{
    for (uint32_t i = 0u; i < (uint32_t)(sizeof k_nraw_sites / sizeof *k_nraw_sites); ++i) {
        const uint32_t r = fw_route(k_nraw_sites[i].at, k_nraw_sites[i].stock);
        if (r == FW_ROUTE_READY)
            continue;
        if (detail)
            *detail = (int32_t)i + 1;
        return r;
    }
    if (detail)
        *detail = 0;
    return FW_ROUTE_READY;
}

uint64_t fx_z63_nraw_budget(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    NrawState *st = fxi_nraw_state();
    FxZ63NrawPolicySet policy;
    const int have_policy = fxi_nraw_hook_load(&policy);
    const uintptr_t request = (uintptr_t)a0;
    if (!have_policy || !fx_z63_service_master_allowed() || !nraw_request_ok(request))
        return stock_budget(a0, a1, a2, a3, a4, a5, a6, a7);
    const uint32_t type = nraw_ld32(request);
    if (type != policy.type)
        return stock_budget(a0, a1, a2, a3, a4, a5, a6, a7);
    const uint32_t tier = atomic_load_explicit(&st->tier, memory_order_acquire);
    if (!atomic_load_explicit(&st->bound, memory_order_acquire) ||
        tier >= FX_Z63_NRAW_TIER_COUNT)
        return stock_budget(a0, a1, a2, a3, a4, a5, a6, a7);
    const uint32_t primary = nraw_ld32(request + 0x30u) | nraw_ld32(request + 0x34u);
    const uint32_t secondary = nraw_ld32(request + 0x80u) | nraw_ld32(request + 0x84u);
    if (!primary && !secondary)
        return stock_budget(a0, a1, a2, a3, a4, a5, a6, a7);
    /* The primary width/height pair is only halfword aligned. */
    uint32_t dims;
    const uint32_t dims_offset = primary ? 0x1au : 0x78u;
    memcpy(&dims, (const void *)(request + dims_offset), sizeof(dims));
    const uint32_t index = nraw_ld32(request + Z63_NRAW_REQUEST_FACTOR);
    if (index >= policy.index_count || !(dims & UINT16_MAX) || !(dims >> 16))
        return stock_budget(a0, a1, a2, a3, a4, a5, a6, a7);
    const uint32_t request_dims = dims;
    dims = nraw_cost_dims(&policy, dims);
    uint32_t capped = 0u;
    const uint32_t next = nraw_mapped_index(&policy, tier, index, dims, &capped);
    uint64_t result;
    if (next == index && request_dims == dims) {
        result = stock_budget(a0, a1, a2, a3, a4, a5, a6, a7);
    } else {
        NrawRequestCopy copy;
        const uint32_t sentinel = UINT32_MAX;
        uint32_t written = sentinel;
        const uint32_t after_budget = Z63_NRAW_REQUEST_BUDGET + (uint32_t)sizeof(written);
        memcpy(copy.bytes, (const void *)request, Z63_NRAW_REQUEST_BUDGET);
        memcpy(copy.bytes + after_budget, (const void *)(request + after_budget),
               sizeof(copy.bytes) - after_budget);
        memcpy(copy.bytes + dims_offset, &dims, sizeof(dims));
        memcpy(copy.bytes + Z63_NRAW_REQUEST_FACTOR, &next, sizeof(next));
        memcpy(copy.bytes + Z63_NRAW_REQUEST_BUDGET, &sentinel, sizeof(sentinel));
        result = stock_budget((uint64_t)(uintptr_t)copy.bytes,
                              a1, a2, a3, a4, a5, a6, a7);
        memcpy(&written, copy.bytes + Z63_NRAW_REQUEST_BUDGET, sizeof(written));
        if (written != sentinel)
            nraw_st32(request + Z63_NRAW_REQUEST_BUDGET, written);
        if (result == (uint64_t)(uintptr_t)copy.bytes)
            result = (uint64_t)request;
        (void)atomic_fetch_add_explicit(&st->gate_copies, 1u, memory_order_relaxed);
    }
    atomic_store_explicit(&st->last_type, type, memory_order_release);
    atomic_store_explicit(&st->last_dims, dims, memory_order_release);
    atomic_store_explicit(&st->last_index, next, memory_order_release);
    atomic_store_explicit(&st->last_bytes, fxi_nraw_bytes(&policy, next, dims),
                          memory_order_release);
    atomic_store_explicit(&st->last_result, (uint32_t)result, memory_order_release);
    atomic_store_explicit(&st->capped, capped, memory_order_release);
    atomic_store_explicit(&st->source_index, index, memory_order_release);
    return result;
}

static uint64_t nraw_row_qword(uint32_t row, uint32_t index)
{
    return (uint64_t)nraw_row_word(row, index * 2u) |
           ((uint64_t)nraw_row_word(row, index * 2u + 1u) << 32);
}

uint64_t fx_z63_r3d_nraw_row_bps(uint32_t row_index, uint64_t stock_bps)
{
    NrawState *st = fxi_nraw_state();
    FxZ63NrawPolicySet policy;
    if (!fx_z63_service_master_allowed() || !fxi_nraw_hook_load(&policy) ||
        row_index >= policy.row_count)
        return stock_bps;
    uint32_t file_type = 0u;
    if (stock_video_get(Z63_NRAW_FILE_TYPE_KEY, &file_type) != 1u ||
        file_type != Z63_NRAW_FILE_TYPE)
        return stock_bps;
    const uint32_t tier = atomic_load_explicit(&st->tier, memory_order_acquire);
    if (!atomic_load_explicit(&st->bound, memory_order_acquire) ||
        tier >= FX_Z63_NRAW_TIER_COUNT)
        return stock_bps;
    const uint32_t base = row_index < policy.row_pair ? row_index :
                          row_index - policy.row_pair;
    uint32_t dims = (uint32_t)nraw_row_qword(row_index, 0u);
    if ((dims & 0xffffu) == 0u || (dims >> 16) == 0u)
        return stock_bps;
    const uint32_t high_row = base;
    const uint32_t norm_row = base + policy.row_pair;
    if (norm_row >= policy.row_count)
        return stock_bps;
    const uint32_t base_index = row_index < policy.row_pair ?
        policy.row_high_index : policy.row_norm_index;
    if (base_index >= policy.index_count)
        return stock_bps;
    dims = nraw_cost_dims(&policy, dims);
    const uint32_t next = nraw_mapped_index(&policy, tier, base_index, dims, 0);
    if (next >= policy.index_count)
        return stock_bps;
    const uint64_t high = nraw_row_qword(high_row, 2u);
    const uint64_t norm = nraw_row_qword(norm_row, 2u);
    const uint32_t factor = policy.factor10[next];
    if (!stock_bps || !high || !norm || high <= norm || !factor || !policy.row_den)
        return stock_bps;
    const int64_t delta = (int64_t)high - (int64_t)norm;
    const int64_t scaled = delta * ((int64_t)factor - (int64_t)policy.row_bias) /
                           (int64_t)policy.row_den;
    const int64_t result = (int64_t)norm + scaled;
    return result > 0 ? (uint64_t)result : stock_bps;
}
