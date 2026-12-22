/* C2.01 N-RAW hook service. Tier/menu/formula policy arrives from the
 * nraw_tier WLM through camera.video.codec_nraw/v2. This privileged side
 * only validates/applies it and preserves the stock call contract. */
#include "nraw.h"
#include "port.h"
#include "item51.h"
#include "fenestra_memory.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_weak.h"

#define NRAW_REQUEST_SPAN UINT32_C(0xC0)
#define NRAW_REQUEST_BUDGET UINT32_C(0x88)
#define NRAW_REQUEST_FACTOR UINT32_C(0xB8)
#define NRAW_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define NRAW_FILE_TYPE UINT32_C(6)
/* Fail-closed Open Gate bound when no WLM policy is published. */
#define NRAW_SAFETY_OPEN_ROWS UINT32_C(4040)
#define NRAW_SAFETY_WIDTH_MIN UINT32_C(4000)
#define NRAW_SAFETY_WIDTH_MAX UINT32_C(6064)
#define NRAW_SAFETY_CAP_INDEX UINT32_C(1)

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);

typedef union {
    uint64_t align;
    uint8_t bytes[NRAW_REQUEST_SPAN];
} NrawRequestCopy;

#ifdef FX_Z63_NRAW_HOST
extern uint64_t fx_z63_nraw_host_stock(uint64_t, uint64_t, uint64_t, uint64_t,
                                       uint64_t, uint64_t, uint64_t, uint64_t);
#define NRAW_STOCK fx_z63_nraw_host_stock
#define NRAW_REQUEST_OK(p) ((p) != 0u)
#else
extern uint64_t fx_z63_nraw_stock_budget(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
#define NRAW_STOCK fx_z63_nraw_stock_budget
#define NRAW_REQUEST_OK(p) ((p) >= UINT64_C(0xa00000000) && \
                            (p) <= UINT64_C(0xa40000000) - 0xc0)
#endif

static uint32_t nraw_ld32(uintptr_t address) {
    return *(const volatile uint32_t *)address;
}

static void nraw_st32(uintptr_t address, uint32_t value) {
    *(volatile uint32_t *)address = value;
}

static int nraw_open_geometry(const FxZ63NrawPolicySet *policy, uint32_t dims) {
    uint32_t width = dims & UINT32_C(0xffff);
    uint32_t rows = dims >> 16;
    return policy && rows == policy->open_rows &&
        width >= policy->open_width_min && width <= policy->open_width_max;
}

static uint32_t nraw_bytes(const FxZ63NrawPolicySet *policy, uint32_t index,
                           uint32_t dims) {
    if (!policy || index >= policy->index_count || !policy->factor_den ||
        !policy->bytes_align)
        return 0u;
    uint64_t bytes = (uint64_t)policy->factor10[index] *
                     (dims & UINT32_C(0xffff)) * (dims >> 16) /
                     policy->factor_den;
    uint64_t align = policy->bytes_align;
    bytes = (bytes + align - 1u) & ~(align - 1u);
    return bytes > UINT32_MAX ? UINT32_MAX : (uint32_t)bytes;
}

static int nraw_policy_valid(const FxZ63NrawPolicySet *set) {
    if (!set || set->reserved || set->tier >= FX_Z63_NRAW_TIER_COUNT ||
        !set->type || !set->index_count ||
        set->index_count > FX_Z63_NRAW_MAP_INDICES || !set->factor_den ||
        !set->bytes_align || (set->bytes_align & (set->bytes_align - 1u)) ||
        set->open_width_max < set->open_width_min ||
        set->cap_index >= set->index_count || !set->row_count ||
        !set->row_pair || set->row_pair >= set->row_count ||
        set->row_high_index >= set->index_count ||
        set->row_norm_index >= set->index_count ||
        set->row_bias > set->row_den || !set->row_den)
        return 0;
    for (uint32_t i = 0u; i < set->index_count; ++i)
        if (!set->factor10[i])
            return 0;
    for (uint32_t tier = 0u; tier < FX_Z63_NRAW_TIER_COUNT; ++tier)
        for (uint32_t i = 0u; i < set->index_count; ++i)
            if (set->lease_map[tier][i] >= set->index_count ||
                set->open_lease_map[tier][i] >= set->index_count)
                return 0;
    return 1;
}

static uint32_t nraw_hook_begin(FxZ63PortState *port) {
    FxZ63NrawHook *hook = &port->nraw_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u)
        sequence = 0u;
    atomic_store_explicit(&hook->sequence, sequence + 1u, memory_order_release);
    return sequence + 1u;
}

static void nraw_hook_end(FxZ63PortState *port, uint32_t sequence, uint32_t valid) {
    atomic_store_explicit(&port->nraw_hook.valid, valid, memory_order_relaxed);
    atomic_store_explicit(&port->nraw_hook.sequence, sequence + 1u, memory_order_release);
}

static void nraw_hook_publish(FxZ63PortState *port, const FxZ63NrawPolicySet *set) {
    FxZ63NrawHook *hook = &port->nraw_hook;
    const uint8_t *src = (const uint8_t *)set;
    const uint32_t count = (uint32_t)(sizeof(*set) / sizeof(uint32_t));
    uint32_t sequence = nraw_hook_begin(port);
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t word;
        memcpy(&word, src + i * sizeof(word), sizeof(word));
        atomic_store_explicit(&hook->words[i], word, memory_order_relaxed);
    }
    nraw_hook_end(port, sequence, 1u);
}

void fx_z63_nraw_hook_reset(FxZ63PortState *port) {
    if (!port)
        return;
    uint32_t sequence = nraw_hook_begin(port);
    nraw_hook_end(port, sequence, 0u);
}

static int nraw_hook_load(const FxZ63PortState *port, FxZ63NrawPolicySet *policy) {
    if (!port || !policy)
        return 0;
    const FxZ63NrawHook *hook = &port->nraw_hook;
    const uint32_t count = (uint32_t)(sizeof(*policy) / sizeof(uint32_t));
    uint8_t *dst = (uint8_t *)policy;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!sequence)
        return 0;
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        if (sequence & 1u) {
            sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
            continue;
        }
        if (!atomic_load_explicit(&hook->valid, memory_order_relaxed))
            return 0;
        for (uint32_t i = 0u; i < count; ++i) {
            uint32_t word = atomic_load_explicit(&hook->words[i], memory_order_relaxed);
            memcpy(dst + i * sizeof(word), &word, sizeof(word));
        }
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&hook->sequence, memory_order_acquire) == sequence)
            return 1;
        sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    }
    return 0;
}

static int nraw_feature_allowed(const FxZ63PortState *port) {
    return port && (!atomic_load_explicit(&port->fenestra_gate_enforced,
                                          memory_order_acquire) ||
        (port->fenestra_allowed_fn &&
         port->fenestra_allowed_fn(&port->fenestra_adapter, "nraw_tier")));
}

static int nraw_owner_ok(const FxZ63Nraw *n, const FxPlatformOwner *owner, uint64_t token) {
    return n && owner && token &&
        atomic_load_explicit(&n->bound, memory_order_acquire) &&
        atomic_load_explicit(&n->lease, memory_order_acquire) == token &&
        atomic_load_explicit(&n->owner, memory_order_acquire) == owner->owner &&
        atomic_load_explicit(&n->generation, memory_order_acquire) == owner->generation;
}

static uint32_t nraw_service_revision(FxZ63PortState *port) {
    _Atomic uint32_t *slot = &port->nraw_hook.revision;
    uint32_t revision = atomic_load_explicit(slot, memory_order_acquire);
    if (!revision) {
        uint32_t expected = 0u;
        (void)atomic_compare_exchange_strong_explicit(
            slot, &expected, 1u, memory_order_acq_rel, memory_order_acquire);
        revision = atomic_load_explicit(slot, memory_order_acquire);
    }
    return revision;
}

static void nraw_revision_bump(FxZ63PortState *port) {
    uint32_t revision = nraw_service_revision(port);
    if (revision != UINT32_MAX)
        atomic_store_explicit(&port->nraw_hook.revision, revision + 1u,
                              memory_order_release);
}

void fx_z63_nraw_init(FxZ63Nraw *n) {
    if (!n)
        return;
    memset(n, 0, sizeof(*n));
    atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
}

static int nraw_take(FxZ63Nraw *n) {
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
    if (!n || !owner || !token || !(owner->capabilities & FX_SDK_BINDING))
        return FX_ARGUMENT;
    if (atomic_load_explicit(&n->bound, memory_order_acquire))
        return FX_BUSY;
    atomic_store_explicit(&n->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&n->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&n->lease, token, memory_order_release);
    atomic_store_explicit(&n->token, (uint32_t)token, memory_order_release);
    atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
    atomic_store_explicit(&n->bound, 1u, memory_order_release);
    atomic_store_explicit(&n->phase, FX_Z63_NRAW_ACTIVE, memory_order_release);
    return FX_OK;
}

static int nraw_writable(FxZ63PortState *port, FxZ63Nraw *n,
                         FxPlatformOwner *owner, uint64_t token) {
    return nraw_owner_ok(n, owner, token) && fx_z63_item51_master(&port->item51) &&
        nraw_feature_allowed(port) && !fx_z63_item51_record_busy();
}

static FxResult nraw_set_locked(FxZ63PortState *port, FxZ63Nraw *n,
                                FxPlatformOwner *owner, uint64_t token,
                                const FxZ63NrawPolicySet *set) {
    if (!nraw_owner_ok(n, owner, token))
        return FX_STALE;
    if (!nraw_writable(port, n, owner, token))
        return FX_BUSY;
    if (!nraw_policy_valid(set))
        return FX_ARGUMENT;
    if (set->expected_revision != nraw_service_revision(port))
        return FX_STALE;
    nraw_hook_publish(port, set);
    nraw_revision_bump(port);
    atomic_store_explicit(&n->tier, set->tier, memory_order_release);
    atomic_store_explicit(&port->item51.nraw_tier, set->tier, memory_order_release);
    atomic_store_explicit(&n->last_type, 0u, memory_order_release);
    atomic_store_explicit(&n->last_dims, 0u, memory_order_release);
    atomic_store_explicit(&n->last_index, 0u, memory_order_release);
    atomic_store_explicit(&n->last_bytes, 0u, memory_order_release);
    atomic_store_explicit(&n->last_result, 0u, memory_order_release);
    atomic_store_explicit(&n->capped, 0u, memory_order_release);
    atomic_store_explicit(&n->source_index, 0u, memory_order_release);
    return FX_OK;
}

static FxResult nraw_clear_locked(FxZ63PortState *port, FxZ63Nraw *n,
                                  FxPlatformOwner *owner, uint64_t token) {
    if (!nraw_owner_ok(n, owner, token))
        return FX_STALE;
    if (!nraw_writable(port, n, owner, token))
        return FX_BUSY;
    atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
    nraw_revision_bump(port);
    return FX_OK;
}

static void nraw_status(FxZ63PortState *port, FxZ63Nraw *n,
                        FxPlatformOwner *owner, uint64_t token,
                        FxServiceReply *reply) {
    FxZ63NrawPolicySet policy;
    const int loaded = nraw_hook_load(port, &policy);
    const uint32_t tier = atomic_load_explicit(&n->tier, memory_order_acquire);
    const int active = loaded && nraw_owner_ok(n, owner, token) &&
        nraw_feature_allowed(port) && tier < FX_Z63_NRAW_TIER_COUNT;
    FxZ63NrawStatus status = {
        .revision = nraw_service_revision(port), .readable = 1u,
        .writable = (uint32_t)(nraw_writable(port, n, owner, token) != 0),
        .tier = active ? tier : FX_Z63_NRAW_NONE,
        .phase = atomic_load_explicit(&n->phase, memory_order_acquire),
        .owner = atomic_load_explicit(&n->owner, memory_order_acquire),
        .generation = atomic_load_explicit(&n->generation, memory_order_acquire),
        .bound = atomic_load_explicit(&n->bound, memory_order_acquire),
        .last_type = atomic_load_explicit(&n->last_type, memory_order_acquire),
        .last_dims = atomic_load_explicit(&n->last_dims, memory_order_acquire),
        .last_index = atomic_load_explicit(&n->last_index, memory_order_acquire),
        .last_bytes = atomic_load_explicit(&n->last_bytes, memory_order_acquire),
        .last_result = atomic_load_explicit(&n->last_result, memory_order_acquire),
        .capped = atomic_load_explicit(&n->capped, memory_order_acquire),
        .source_index = atomic_load_explicit(&n->source_index, memory_order_acquire),
        .active = (uint32_t)(active != 0),
    };
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = sizeof(status);
}

FxResult fx_z63_nraw_resource(uint32_t resource_op, FxPlatformOwner *owner,
                              uint64_t token, uint64_t *cookie,
                              const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Nraw *n = port ? &port->nraw : 0;
    if (!n || !owner || !cookie)
        return FX_STATE;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (*cookie)
            return FX_BUSY;
        if (!nraw_take(n))
            return FX_BUSY;
        FxResult result = nraw_attach_locked(n, owner, token);
        if (result == FX_OK) {
            fx_z63_nraw_hook_reset(port);
            atomic_fetch_add_explicit(&n->attach_ok, 1u, memory_order_release);
        } else if (result == FX_BUSY) {
            atomic_fetch_add_explicit(&n->attach_busy, 1u, memory_order_release);
        }
        nraw_give(n);
        if (result == FX_OK)
            *cookie = token;
        return result;
    }
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC) {
        if (*cookie != token)
            return FX_STALE;
        if (!nraw_take(n))
            return FX_BUSY;
        FxResult result = FX_OK;
        if (atomic_load_explicit(&n->bound, memory_order_acquire) &&
            !nraw_owner_ok(n, owner, token))
            result = FX_STALE;
        else {
            atomic_store_explicit(&n->tier, FX_Z63_NRAW_NONE, memory_order_release);
            atomic_store_explicit(&n->bound, 0u, memory_order_release);
            atomic_store_explicit(&n->owner, 0u, memory_order_release);
            atomic_store_explicit(&n->generation, 0u, memory_order_release);
            atomic_store_explicit(&n->lease, 0u, memory_order_release);
            atomic_store_explicit(&n->token, 0u, memory_order_release);
            atomic_store_explicit(&n->phase, FX_Z63_NRAW_IDLE, memory_order_release);
            fx_z63_nraw_hook_reset(port);
        }
        nraw_give(n);
        if (result == FX_OK && resource_op == FX_RESOURCE_DETACH)
            *cookie = 0u;
        return result;
    }
    if (resource_op != FX_RESOURCE_CALL)
        return FX_ARGUMENT;
    if (*cookie != token || !q || !a || q->arg[2] > UINT32_MAX || q->arg[3])
        return FX_STALE;
    uint32_t op = (uint32_t)q->arg[2];
    if (op == Z63_NRAW_STATUS) {
        if (q->bytes)
            return FX_ARGUMENT;
        nraw_status(port, n, owner, token, a);
        return FX_OK;
    }
    if (!nraw_take(n))
        return FX_BUSY;
    FxResult result;
    if (op == Z63_NRAW_SET) {
        FxZ63NrawPolicySet set;
        if (q->bytes != (uint32_t)sizeof(set))
            result = FX_ARGUMENT;
        else {
            memcpy(&set, q->data, sizeof(set));
            result = nraw_set_locked(port, n, owner, token, &set);
        }
    } else if (op == Z63_NRAW_CLEAR) {
        result = q->bytes ? FX_ARGUMENT :
            nraw_clear_locked(port, n, owner, token);
    } else {
        result = FX_ARGUMENT;
    }
    nraw_give(n);
    return result;
}

static int nraw_policy_cap(const FxZ63NrawPolicySet *policy, uint32_t index,
                           uint32_t dims, int *capped) {
    if (capped)
        *capped = 0;
    if (nraw_open_geometry(policy, dims) && index < policy->index_count &&
        nraw_bytes(policy, index, dims) > policy->open_usable_bytes) {
        if (capped)
            *capped = policy->cap_index != index;
        return 1;
    }
    return 0;
}

uint64_t fx_z63_nraw_budget(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63Nraw *n = port ? &port->nraw : 0;
    FxZ63NrawPolicySet policy;
    const int have_policy = nraw_hook_load(port, &policy);
    const uintptr_t request = (uintptr_t)a0;
    if (!port || !n || !fx_z63_item51_master(&port->item51) ||
        !NRAW_REQUEST_OK(request))
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t type = nraw_ld32(request);
    if ((have_policy && type != policy.type) || (!have_policy && type != 10u))
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    const uint32_t tier = atomic_load_explicit(&n->tier, memory_order_acquire);
    const int tier_active = have_policy && nraw_feature_allowed(port) &&
        atomic_load_explicit(&n->bound, memory_order_acquire) &&
        tier < FX_Z63_NRAW_TIER_COUNT;
    const int open_gate = fx_z63_item51_opengate(port, 6u, 0, 0);
    if (!tier_active && !open_gate)
        return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t primary = nraw_ld32(request + 0x30u) | nraw_ld32(request + 0x34u);
    uint32_t secondary = nraw_ld32(request + 0x80u) | nraw_ld32(request + 0x84u);
    uint32_t dims = primary ? nraw_ld32(request + 0x1au) :
                    secondary ? nraw_ld32(request + 0x78u) : 0u;
    uint32_t index = nraw_ld32(request + NRAW_REQUEST_FACTOR);
    uint32_t next = index;
    int capped = 0;
    if (tier_active) {
        if (index >= policy.index_count)
            return NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
        next = nraw_open_geometry(&policy, dims) ?
            policy.open_lease_map[tier][index] : policy.lease_map[tier][index];
    }
    if (tier_active || open_gate) {
        if (have_policy) {
            if (nraw_policy_cap(&policy, next, dims, &capped))
                next = policy.cap_index;
        } else {
            uint32_t width = dims & UINT32_C(0xffff);
            uint32_t rows = dims >> 16;
            if (rows == NRAW_SAFETY_OPEN_ROWS &&
                width >= NRAW_SAFETY_WIDTH_MIN &&
                width <= NRAW_SAFETY_WIDTH_MAX &&
                index > NRAW_SAFETY_CAP_INDEX) {
                next = NRAW_SAFETY_CAP_INDEX;
                capped = 1;
            }
        }
    }
    uint64_t result;
    if (next == index) {
        result = NRAW_STOCK(a0, a1, a2, a3, a4, a5, a6, a7);
    } else {
        NrawRequestCopy copy;
        const uint32_t sentinel = UINT32_MAX;
        uint32_t written;
        const uint32_t after_budget = NRAW_REQUEST_BUDGET + sizeof(written);
        memcpy(copy.bytes, (const void *)request, NRAW_REQUEST_BUDGET);
        memcpy(copy.bytes + after_budget, (const void *)(request + after_budget),
               sizeof(copy.bytes) - after_budget);
        memcpy(copy.bytes + NRAW_REQUEST_FACTOR, &next, sizeof(next));
        memcpy(copy.bytes + NRAW_REQUEST_BUDGET, &sentinel, sizeof(sentinel));
        result = NRAW_STOCK((uint64_t)(uintptr_t)copy.bytes,
                            a1, a2, a3, a4, a5, a6, a7);
        memcpy(&written, copy.bytes + NRAW_REQUEST_BUDGET, sizeof(written));
        if (written != sentinel)
            nraw_st32(request + NRAW_REQUEST_BUDGET, written);
        if (result == (uint64_t)(uintptr_t)copy.bytes)
            result = (uint64_t)request;
        atomic_fetch_add_explicit(&n->gate_copies, 1u, memory_order_relaxed);
    }
    if (tier_active || next != index) {
        atomic_store_explicit(&n->last_type, type, memory_order_release);
        atomic_store_explicit(&n->last_dims, dims, memory_order_release);
        atomic_store_explicit(&n->last_index, next, memory_order_release);
        atomic_store_explicit(&n->last_bytes,
            have_policy ? nraw_bytes(&policy, next, dims) : 0u,
            memory_order_release);
        atomic_store_explicit(&n->last_result, (uint32_t)result, memory_order_release);
        atomic_store_explicit(&n->capped, (uint32_t)(capped != 0), memory_order_release);
        atomic_store_explicit(&n->source_index, index, memory_order_release);
    }
    return result;
}

static uint32_t nraw_row_word(uint32_t row, uint32_t word_index) {
#if defined(__aarch64__)
    return fx_z63_nraw_stock_row_word(row, word_index);
#else
    FX_WEAK_DECL(uint32_t, fx_test_z63_r3d_table_word, (uint32_t, uint32_t));
    return FX_WEAK_HOOK_PRESENT(fx_test_z63_r3d_table_word) ?
        fx_test_z63_r3d_table_word(row, word_index) : 0u;
#endif
}

static uint64_t nraw_row_qword(uint32_t row, uint32_t index) {
    return (uint64_t)nraw_row_word(row, index * 2u) |
           ((uint64_t)nraw_row_word(row, index * 2u + 1u) << 32);
}

uint64_t fx_z63_r3d_nraw_row_bps(uint32_t row_index, uint64_t stock_bps) {
    FxZ63PortState *port = fx_z63_port_state();
    FxZ63NrawPolicySet policy;
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !nraw_feature_allowed(port) || !nraw_hook_load(port, &policy) ||
        row_index >= policy.row_count)
        return stock_bps;
    uint32_t file_type = 0u;
    if (fx_z63_video_native_get(NRAW_FILE_TYPE_KEY, &file_type) != 1u ||
        file_type != NRAW_FILE_TYPE)
        return stock_bps;
    FxZ63Nraw *n = &port->nraw;
    const uint32_t tier = atomic_load_explicit(&n->tier, memory_order_acquire);
    if (!atomic_load_explicit(&n->bound, memory_order_acquire) ||
        tier >= FX_Z63_NRAW_TIER_COUNT)
        return stock_bps;
    uint32_t base = row_index < policy.row_pair ? row_index :
                    row_index - policy.row_pair;
    uint32_t dims = (uint32_t)nraw_row_qword(row_index, 0u);
    if ((dims & 0xffffu) == 0u || (dims >> 16) == 0u)
        return stock_bps;
    uint32_t high_row = base;
    uint32_t norm_row = base + policy.row_pair;
    if (norm_row >= policy.row_count)
        return stock_bps;
    uint32_t base_index = row_index < policy.row_pair ?
        policy.row_high_index : policy.row_norm_index;
    if (base_index >= policy.index_count)
        return stock_bps;
    uint32_t next = nraw_open_geometry(&policy, dims) ?
        policy.open_lease_map[tier][base_index] :
        policy.lease_map[tier][base_index];
    int capped = 0;
    if (nraw_policy_cap(&policy, next, dims, &capped))
        next = policy.cap_index;
    if (next >= policy.index_count)
        return stock_bps;
    uint64_t high = nraw_row_qword(high_row, 2u);
    uint64_t norm = nraw_row_qword(norm_row, 2u);
    uint32_t factor = policy.factor10[next];
    if (!stock_bps || !high || !norm || high <= norm || !factor || !policy.row_den)
        return stock_bps;
    int64_t delta = (int64_t)high - (int64_t)norm;
    int64_t scaled = delta * ((int64_t)factor - (int64_t)policy.row_bias) /
                     (int64_t)policy.row_den;
    int64_t result = (int64_t)norm + scaled;
    return result > 0 ? (uint64_t)result : stock_bps;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int nraw_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && atomic_load_explicit(&port->nraw.bound, memory_order_acquire) != 0u;
    if (op == Z63_GATE_OP_ROLLBACK) {
        atomic_store_explicit(&port->nraw.bound, 0u, memory_order_release);
        atomic_store_explicit(&port->nraw.phase, FX_Z63_NRAW_IDLE, memory_order_release);
    } else if (op == Z63_GATE_OP_RESET) {
        atomic_store_explicit(&port->item51.nraw_tier, 3u, memory_order_release);
    }
    atomic_store_explicit(&port->nraw.tier, FX_Z63_NRAW_NONE, memory_order_release);
    fx_z63_nraw_hook_reset(port);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(nraw_tier, {
    .id_code = Z63_FEATURE_NRAW_TIER,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET | Z63_GATE_HAS_IS_ENABLED,
    .control = nraw_gate_ctrl,
});
