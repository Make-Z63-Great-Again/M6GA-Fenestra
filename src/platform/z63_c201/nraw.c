/* C2.01 N-RAW extended-tier budget route.
 *
 * Stock 0x40E67D0C reads a request: type at +0, a primary buffer pointer at
 * +0x30 (dims at +0x1A), or a secondary pointer at +0x80 (dims at +0x78),
 * and the factor index at +0xB8. The observed extended tier reuses the stock
 * factor table (10,20,30,40,50,60,70,15,25); only +0xB8 is changed here.
 * The 6K open-gate safety cap uses the stock slot region: 0x767600 slot less
 * the 0x0F6800 header leaves 0x670E00 (6,753,792) usable bytes.
 */
#include "nraw.h"
#include "port.h"
#include "fenestra_memory.h"

#define NRAW_TYPE 10u
#define NRAW_INDEX_MAX 8u
#define NRAW_OPEN_USABLE UINT32_C(0x670E00)
#define NRAW_6K_WIDTH UINT32_C(6060)
#define NRAW_6K_ROWS UINT32_C(4040)
/* Every field stock 0x40E67D0C reads lies below +0xBC (the last is the factor
 * index at +0xB8), so a 0xC0-byte copy is complete. */
#define NRAW_REQUEST_SPAN UINT32_C(0xC0)
#define NRAW_REQUEST_BUDGET UINT32_C(0x88)
#define NRAW_REQUEST_FACTOR UINT32_C(0xB8)
#define NRAW_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define NRAW_FILE_TYPE UINT32_C(6)
#define NRAW_ROW_TABLE_VA UINT64_C(0x42b723b0)
#define NRAW_ROW_BYTES 24u
#define NRAW_ROW_COUNT 46u
#define NRAW_ROW_PAIR 23u

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);

/* ISO C view of the request copy: the union keeps the buffer 8-byte aligned
 * (stock reads `x8`, `u32`, `u16` and `s0` at their natural offsets) and every
 * field is touched as bytes, so nothing aliases a `uint64_t` array. */
typedef union {
    uint64_t align;
    uint8_t bytes[NRAW_REQUEST_SPAN];
} NrawRequestCopy;

#ifdef FX_Z63_NRAW_HOST
extern uint64_t fx_z63_nraw_host_stock(uint64_t,uint64_t,uint64_t,uint64_t,
                                       uint64_t,uint64_t,uint64_t,uint64_t);
#define NRAW_STOCK fx_z63_nraw_host_stock
#define NRAW_REQUEST_OK(p) ((p) != 0u)
#else
extern uint64_t fx_z63_nraw_stock_budget(uint64_t,uint64_t,uint64_t,uint64_t,
                                          uint64_t,uint64_t,uint64_t,uint64_t);
#define NRAW_STOCK fx_z63_nraw_stock_budget
#define NRAW_REQUEST_OK(p) ((p) >= UINT64_C(0xa00000000) && (p) <= UINT64_C(0xa40000000) - 0xc0)
#endif

static const uint32_t nraw_factor[NRAW_INDEX_MAX+1u] = {
    10u,20u,30u,40u,50u,60u,70u,15u,25u
};

static uint32_t nraw_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)address;
}

static int nraw_open_6k(uint32_t dims) {
    uint32_t width = dims & UINT32_C(0xffff);
    uint32_t rows = dims >> 16;
    return rows == NRAW_6K_ROWS && width >= 4000u && width <= 6064u;
}

uint32_t fx_z63_nraw_bytes(uint32_t index, uint32_t dims) {
    if (index > NRAW_INDEX_MAX) return 0u;
    uint64_t bytes = (uint64_t)nraw_factor[index] * (dims & UINT32_C(0xffff)) *
                     (dims >> 16) / 80u;
    bytes = (bytes + 511u) & ~(uint64_t)511u;
    return bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
}

uint32_t fx_z63_nraw_plan(uint32_t type, uint32_t dims, uint32_t index, uint32_t tier,
                          int *capped) {
    if (capped) *capped = 0;
    if (tier > FX_Z63_NRAW_HIGH || type != NRAW_TYPE) return index;
    uint32_t next = index;
    if (tier == FX_Z63_NRAW_FINE && index == 2u) next = 1u;
    else if (tier == FX_Z63_NRAW_BASIC && index == 7u) next = 0u;
    else if (tier == FX_Z63_NRAW_HIGH && index == 2u && nraw_open_6k(dims)) next = 8u;
    if (nraw_open_6k(dims) && next <= NRAW_INDEX_MAX &&
        fx_z63_nraw_bytes(next, dims) > NRAW_OPEN_USABLE) {
        next = 1u;
        if (capped) *capped = 1;
    }
    return next;
}

uint32_t fx_z63_nraw_menu_plan(uint32_t type, uint32_t dims, uint32_t tier, int *capped) {
    if (capped) *capped = 0;
    if (tier > FX_Z63_NRAW_HIGH || type != NRAW_TYPE || !dims) return UINT32_MAX;
    uint32_t next = tier == FX_Z63_NRAW_BASIC ? 0u :
                    tier == FX_Z63_NRAW_FINE ? 1u :
                    tier == FX_Z63_NRAW_NORMAL ? 7u : 2u;
    if (tier == FX_Z63_NRAW_HIGH && nraw_open_6k(dims)) next = 8u;
    if (nraw_open_6k(dims) && fx_z63_nraw_bytes(next, dims) > NRAW_OPEN_USABLE) {
        next = 1u;
        if (capped) *capped = 1;
    }
    return next;
}

static FxZ63Nraw *nraw_state(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port ? &port->nraw : 0;
}

static int nraw_feature_allowed(const FxZ63PortState *port) {
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return port->fenestra_allowed_fn &&
        port->fenestra_allowed_fn(&port->fenestra_adapter, "nraw_tier");
}

static int nraw_owner_ok(const FxZ63Nraw *n, const FxPlatformOwner *owner, uint64_t token) {
    return n && owner && token && atomic_load_explicit(&n->bound, memory_order_acquire) &&
           atomic_load_explicit(&n->lease, memory_order_acquire) == token &&
           atomic_load_explicit(&n->owner, memory_order_acquire) == owner->owner &&
           atomic_load_explicit(&n->generation, memory_order_acquire) == owner->generation;
}

void fx_z63_nraw_init(FxZ63Nraw *n) {
    if (!n) return;
    memset(n, 0, sizeof(*n));
    atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
    atomic_store_explicit(&n->lock, 0u, memory_order_release);
}

static int nraw_take(FxZ63Nraw *n) {
    if (!n) return 0;
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&n->lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void nraw_give(FxZ63Nraw *n) {
    atomic_store_explicit(&n->lock, 0u, memory_order_release);
}

static FxResult nraw_attach_locked(FxZ63Nraw *n, const FxPlatformOwner *owner, uint64_t token) {
    if (!n || !owner || !token || !(owner->capabilities & FX_SDK_BINDING)) return FX_ARGUMENT;
    if (atomic_load_explicit(&n->bound, memory_order_acquire)) return FX_BUSY;
    atomic_store_explicit(&n->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&n->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&n->lease, token, memory_order_release);
    atomic_store_explicit(&n->token, (uint32_t)token, memory_order_release);
    atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
    atomic_store_explicit(&n->last_type, 0u, memory_order_release);
    atomic_store_explicit(&n->last_dims, 0u, memory_order_release);
    atomic_store_explicit(&n->last_index, 0u, memory_order_release);
    atomic_store_explicit(&n->last_bytes, 0u, memory_order_release);
    atomic_store_explicit(&n->last_result, 0u, memory_order_release);
    atomic_store_explicit(&n->capped, 0u, memory_order_release);
    atomic_store_explicit(&n->source_index, 0u, memory_order_release);
    atomic_store_explicit(&n->bound, 1u, memory_order_release);
    atomic_store_explicit(&n->phase, FX_Z63_NRAW_ACTIVE, memory_order_release);
    return FX_OK;
}

static FxResult nraw_clear_locked(FxZ63Nraw *n) {
    if (!n) return FX_STATE;
    atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
    atomic_store_explicit(&n->bound, 0u, memory_order_release);
    atomic_store_explicit(&n->owner, 0u, memory_order_release);
    atomic_store_explicit(&n->generation, 0u, memory_order_release);
    atomic_store_explicit(&n->lease, 0u, memory_order_release);
    atomic_store_explicit(&n->token, 0u, memory_order_release);
    atomic_store_explicit(&n->phase, FX_Z63_NRAW_IDLE, memory_order_release);
    return FX_OK;
}

static void nraw_status(const FxZ63Nraw *n, Z63NrawStatus *status) {
    status->phase = atomic_load_explicit(&n->phase, memory_order_acquire);
    status->tier = atomic_load_explicit(&n->tier, memory_order_acquire);
    status->owner = atomic_load_explicit(&n->owner, memory_order_acquire);
    status->generation = atomic_load_explicit(&n->generation, memory_order_acquire);
    status->bound = atomic_load_explicit(&n->bound, memory_order_acquire);
    status->last_type = atomic_load_explicit(&n->last_type, memory_order_acquire);
    status->last_dims = atomic_load_explicit(&n->last_dims, memory_order_acquire);
    status->last_index = atomic_load_explicit(&n->last_index, memory_order_acquire);
    status->last_bytes = atomic_load_explicit(&n->last_bytes, memory_order_acquire);
    status->last_result = atomic_load_explicit(&n->last_result, memory_order_acquire);
    status->capped = atomic_load_explicit(&n->capped, memory_order_acquire);
    status->source_index = atomic_load_explicit(&n->source_index, memory_order_acquire);
}

FxResult fx_z63_nraw_resource(uint32_t resource_op, FxPlatformOwner *owner, uint64_t token,
                              uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63Nraw *n = nraw_state();
    if (!n || !owner || !cookie) return FX_STATE;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (*cookie) return FX_BUSY;
        if (!nraw_take(n)) return FX_BUSY;
        FxResult result = nraw_attach_locked(n, owner, token);
        if (result == FX_OK)
            atomic_fetch_add_explicit(&n->attach_ok, 1u, memory_order_release);
        else if (result == FX_BUSY)
            atomic_fetch_add_explicit(&n->attach_busy, 1u, memory_order_release);
        nraw_give(n);
        if (result == FX_OK) *cookie = token;
        return result;
    }
    if (resource_op == FX_RESOURCE_DETACH) {
        if (*cookie != token) return FX_STALE;
        if (!nraw_take(n)) return FX_BUSY;
        FxResult result = FX_OK;
        if (atomic_load_explicit(&n->bound, memory_order_acquire) &&
            !nraw_owner_ok(n, owner, token)) result = FX_STALE;
        else (void)nraw_clear_locked(n);
        nraw_give(n);
        if (result == FX_OK) *cookie = 0u;
        return result;
    }
    if (resource_op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_STALE;
        if (!nraw_take(n)) return FX_BUSY;
        FxResult result = FX_OK;
        if (atomic_load_explicit(&n->bound, memory_order_acquire) &&
            !nraw_owner_ok(n, owner, token)) result = FX_STALE;
        else (void)nraw_clear_locked(n);
        nraw_give(n);
        return result; /* Panic is not a detach acknowledgement: keep the cookie. */
    }
    if (resource_op != FX_RESOURCE_CALL) return FX_ARGUMENT;
    if (*cookie != token) return FX_STALE;
    if (!q || !a || q->arg[2] > UINT64_C(0xffffffff)) return FX_ARGUMENT;
    uint32_t op = (uint32_t)q->arg[2];
    if (op == Z63_NRAW_STATUS) {
        if (q->bytes) return FX_ARGUMENT;
        Z63NrawStatus status;
        nraw_status(n, &status);
        memcpy(a->data, &status, sizeof(status));
        a->bytes = sizeof(status);
        return FX_OK;
    }
    if (op != Z63_NRAW_SET && op != Z63_NRAW_CLEAR) return FX_ARGUMENT;
    if (q->bytes) return FX_ARGUMENT;
    if (!fx_z63_item51_master(&fx_z63_port_state()->item51)) return FX_BUSY;
    if (!nraw_feature_allowed(fx_z63_port_state())) return FX_CAPABILITY;
    if (!nraw_take(n)) return FX_BUSY;
    if (!nraw_owner_ok(n, owner, token)) {
        nraw_give(n);
        return FX_STALE;
    }
    if (op == Z63_NRAW_SET) {
        if (q->arg[3] > FX_Z63_NRAW_HIGH) {
            nraw_give(n);
            return FX_ARGUMENT;
        }
        atomic_store_explicit(&n->tier, (uint32_t)q->arg[3], memory_order_release);
        if (atomic_load_explicit(&fx_z63_port_state()->item51.nraw_selected,
                                 memory_order_acquire))
            atomic_store_explicit(&fx_z63_port_state()->item51.nraw_tier,
                                  (uint32_t)q->arg[3], memory_order_release);
    } else {
        atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
        atomic_store_explicit(&fx_z63_port_state()->item51.nraw_selected, 0u,
                              memory_order_release);
    }
    nraw_give(n);
    return FX_OK;
}

uint64_t fx_z63_nraw_budget(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Nraw *n = port ? &port->nraw : 0;
    uintptr_t request = (uintptr_t)a0;
    if (!port || !n || !fx_z63_item51_master(&port->item51))
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    if (!NRAW_REQUEST_OK(request))
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t type = nraw_ld32(request);
    if (type != NRAW_TYPE)
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t menu_tier = 0u;
    const int menu = fx_z63_item51_nraw_tier(port, &menu_tier);
    const int bound = atomic_load_explicit(&n->bound, memory_order_acquire) != 0u;
    uint32_t tier = atomic_load_explicit(&n->tier, memory_order_acquire);
    const int tier_active = nraw_feature_allowed(port) &&
        (menu || (bound && tier != (uint32_t)FX_Z63_NRAW_NONE));
    /* Open gate records 4040 rows: the stock High factor (2.5 bit/px,
     * 7,638,000 B) would write past the 6,753,792 usable bytes of a stock
     * 0x9F3400 slot. Cap it whenever open gate is the active mode, even if
     * the user never selected an N-RAW tier. */
    const int open_gate = fx_z63_item51_opengate(port, 6u, 0, 0);
    if (!tier_active && !open_gate)
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t primary = nraw_ld32(request + 0x30u) | nraw_ld32(request + 0x34u);
    uint32_t secondary = nraw_ld32(request + 0x80u) | nraw_ld32(request + 0x84u);
    if (menu && !primary && !secondary)
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t dims = primary ? nraw_ld32(request + 0x1au) :
                    secondary ? nraw_ld32(request + 0x78u) : 0u;
    uint32_t index = nraw_ld32(request + NRAW_REQUEST_FACTOR);
    int capped = 0;
    uint32_t next = index;
    if (tier_active) {
        next = menu ? fx_z63_nraw_menu_plan(type, dims, menu_tier, &capped) :
                      fx_z63_nraw_plan(type, dims, index, tier, &capped);
    }
    if (next == UINT32_MAX)
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    if (open_gate && nraw_open_6k(dims) && next <= NRAW_INDEX_MAX &&
        fx_z63_nraw_bytes(next, dims) > NRAW_OPEN_USABLE) {
        next = 1u;
        capped = 1;
    }
    uint64_t result;
    if (next == index) {
        /* Nothing to lower: stock sees the caller's own request unchanged. */
        result = NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    } else {
        /* Stock 0x40E67D0C reads the request up to +0xB8, writes
         * exactly one 32-bit field at +0x88 and returns x0 unchanged; its other
         * outputs go through x2/x3. Hand it a per-call copy so two calls never
         * share the lowered index, copy +0x88 back, and map the returned copy
         * pointer to the caller's request. */
        NrawRequestCopy copy;
        const uint32_t sentinel = UINT32_MAX;
        uint32_t written;
        const uint32_t after_budget = NRAW_REQUEST_BUDGET + sizeof(written);
        memcpy(copy.bytes, (const void *)request, NRAW_REQUEST_BUDGET);
        memcpy(copy.bytes + after_budget, (const void *)(request + after_budget),
               sizeof(copy.bytes) - after_budget);
        memcpy(copy.bytes + NRAW_REQUEST_FACTOR, &next, sizeof(next));
        /* Stock is the only writer of +0x88, so park a sentinel there and
         * write back only a value stock actually produced: a snapshot taken
         * while another call updated the caller's +0x88 is never replayed. */
        memcpy(copy.bytes + NRAW_REQUEST_BUDGET, &sentinel, sizeof(sentinel));
        result = NRAW_STOCK((uint64_t)(uintptr_t)copy.bytes, a1, a2, a3, a4, a5, a6, a7);
        memcpy(&written, copy.bytes + NRAW_REQUEST_BUDGET, sizeof(written));
        if (written != sentinel)
            __atomic_store_n((uint32_t *)(request + NRAW_REQUEST_BUDGET), written, __ATOMIC_RELAXED);
        if (result == (uint64_t)(uintptr_t)copy.bytes) result = (uint64_t)request;
        atomic_fetch_add_explicit(&n->gate_copies, 1u, memory_order_relaxed);
    }
    if (tier_active || next != index) {
        atomic_store_explicit(&n->last_type, type, memory_order_release);
        atomic_store_explicit(&n->last_dims, dims, memory_order_release);
        atomic_store_explicit(&n->last_index, next, memory_order_release);
        atomic_store_explicit(&n->last_bytes, fx_z63_nraw_bytes(next, dims), memory_order_release);
        atomic_store_explicit(&n->last_result, (uint32_t)result, memory_order_release);
        atomic_store_explicit(&n->capped, (uint32_t)(capped != 0), memory_order_release);
        atomic_store_explicit(&n->source_index, index, memory_order_release);
    }
    return result;
}

static uint32_t nraw_row_word(uint32_t row, uint32_t word_index) {
#if defined(__aarch64__)
    const volatile uint32_t *table =
        (const volatile uint32_t *)(uintptr_t)NRAW_ROW_TABLE_VA;
    return table[row * (NRAW_ROW_BYTES / 4u) + word_index];
#else
    extern uint32_t fx_test_z63_r3d_table_word(uint32_t, uint32_t)
        __attribute__((weak));
    return fx_test_z63_r3d_table_word ?
        fx_test_z63_r3d_table_word(row, word_index) : 0u;
#endif
}

static uint64_t nraw_row_qword(uint32_t row, uint32_t index) {
    return (uint64_t)nraw_row_word(row, index * 2u) |
           ((uint64_t)nraw_row_word(row, index * 2u + 1u) << 32);
}

static uint32_t nraw_factor10_for_index(uint32_t index) {
    switch (index) {
    case 8u: return 25u;
    case 2u: return 30u;
    case 1u: return 20u;
    case 7u: return 15u;
    case 0u: return 10u;
    default: return 0u;
    }
}

static uint64_t nraw_scale_row_bps(uint64_t stock_bps, uint64_t high_bps,
                                   uint64_t norm_bps, uint32_t factor) {
    if (!stock_bps || !high_bps || !norm_bps || high_bps <= norm_bps || !factor)
        return stock_bps;
    int64_t delta = (int64_t)high_bps - (int64_t)norm_bps;
    int64_t scaled = delta * ((int64_t)factor - 15) / 15;
    int64_t result = (int64_t)norm_bps + scaled;
    return result > 0 ? (uint64_t)result : stock_bps;
}

uint64_t fx_z63_r3d_nraw_row_bps(uint32_t row_index, uint64_t stock_bps) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || row_index >= NRAW_ROW_COUNT ||
        !fx_z63_item51_master(&port->item51) || !nraw_feature_allowed(port))
        return stock_bps;
    uint32_t file_type = 0u;
    if (fx_z63_video_native_get(NRAW_FILE_TYPE_KEY, &file_type) != 1u ||
        file_type != NRAW_FILE_TYPE)
        return stock_bps;
    uint32_t menu_tier = 0u;
    const int menu = fx_z63_item51_nraw_tier(port, &menu_tier);
    FxZ63Nraw *n = &port->nraw;
    const int bound = atomic_load_explicit(&n->bound, memory_order_acquire) != 0u;
    const uint32_t lease = atomic_load_explicit(&n->tier, memory_order_acquire);
    if (!menu && (!bound || lease > FX_Z63_NRAW_HIGH)) return stock_bps;
    uint32_t base = row_index < NRAW_ROW_PAIR ? row_index : row_index - NRAW_ROW_PAIR;
    uint64_t hdr0 = nraw_row_qword(row_index, 0u);
    uint64_t high_bps = nraw_row_qword(base, 2u);
    uint64_t norm_bps = nraw_row_qword(base + NRAW_ROW_PAIR, 2u);
    uint32_t dims = (uint32_t)(hdr0 & UINT64_C(0xffffffff));
    if ((dims & 0xffffu) == 0u || (dims >> 16) == 0u) return stock_bps;
    int capped = 0;
    uint32_t next;
    if (menu) {
        next = fx_z63_nraw_menu_plan(NRAW_TYPE, dims, menu_tier, &capped);
    } else {
        uint32_t base_index = row_index < NRAW_ROW_PAIR ? 2u : 7u;
        next = fx_z63_nraw_plan(NRAW_TYPE, dims, base_index, lease, &capped);
    }
    (void)capped;
    if (next == UINT32_MAX) return stock_bps;
    uint32_t factor = nraw_factor10_for_index(next);
    if (!factor) return stock_bps;
    return nraw_scale_row_bps(stock_bps, high_bps, norm_bps, factor);
}
