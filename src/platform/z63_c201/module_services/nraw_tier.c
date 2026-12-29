/* camera.video.codec_nraw v2 PIE-safe module service for Nikon Z6III C2.01.
 * Ported from origin/dev-all-features-20261224 (nraw_hook.c, nraw.h) to the
 * v0.4.0 FxZ63ModuleService architecture. The WLM owns every tier/mapping/
 * formula parameter; this service validates/publishes it via seqlock and
 * applies it without ever mutating a caller's shared request buffer. */
#include "nraw_tier_menu.h"
#include "rewrite_port.h"
#include "opengate_glue.h"

typedef struct {
    _Atomic uint32_t sequence, valid, revision, open_ready;
    _Atomic uint32_t words[NRAW_POLICY_WORDS];
} NrawHook;

static NrawState s_nraw;
static NrawHook s_hook;

NrawState *fxi_nraw_state(void)
{
    return &s_nraw;
}

/* These are C2.01 slot and stock-codec limits. The WLM owns the tier maps
 * and may choose a smaller budget, but cannot redefine the cost of an index. */
static int nraw_open_limits(const FxZ63NrawPolicySet *set)
{
    if (set->open_rows != 4040u || !set->open_width_min || set->open_width_min > 6060u ||
        set->open_width_max < 6060u || set->open_width_max > UINT16_MAX ||
        !set->open_usable_bytes || set->open_usable_bytes > 6753792u ||
        set->index_count != FX_Z63_NRAW_MAP_INDICES || set->cap_index >= set->index_count ||
        set->factor_den != 80u || set->bytes_align != 512u ||
        set->row_count != Z63_NRAW_ROW_TABLE_ROWS || set->row_pair * 2u != set->row_count ||
        set->row_high_index != 2u || set->row_norm_index != 7u ||
        set->row_bias != 15u || set->row_den != 15u)
        return 0;
    for (uint32_t i = 0u; i < set->index_count; ++i) {
        const uint32_t cost = i < 7u ? 10u * (i + 1u) : (i == 7u ? 15u : 25u);
        if (set->factor10[i] != cost)
            return 0;
    }
    return fxi_nraw_bytes(set, set->cap_index, set->open_width_max | (set->open_rows << 16)) <=
           set->open_usable_bytes;
}

static int nraw_policy_valid(const FxZ63NrawPolicySet *set)
{
    if (!set || set->reserved || set->tier >= FX_Z63_NRAW_TIER_COUNT ||
        set->type != 10u || !set->index_count ||
        set->index_count > FX_Z63_NRAW_MAP_INDICES || !set->factor_den ||
        !set->bytes_align || (set->bytes_align & (set->bytes_align - 1u)) ||
        !set->row_count || set->row_count > Z63_NRAW_ROW_TABLE_ROWS ||
        !set->row_pair || set->row_pair >= set->row_count ||
        set->row_high_index >= set->index_count ||
        set->row_norm_index >= set->index_count ||
        set->row_bias > set->row_den || !set->row_den)
        return 0;
    for (uint32_t i = 0u; i < set->index_count; ++i) {
        if (!set->factor10[i])
            return 0;
    }
    /* A zero height keeps ordinary-only v2 policies valid. */
    if (set->open_rows && !nraw_open_limits(set))
        return 0;
    for (uint32_t tier = 0u; tier < FX_Z63_NRAW_TIER_COUNT; ++tier) {
        for (uint32_t i = 0u; i < set->index_count; ++i) {
            if (set->lease_map[tier][i] >= set->index_count ||
                (set->open_rows && set->open_lease_map[tier][i] >= set->index_count))
                return 0;
        }
    }
    return 1;
}

static uint32_t nraw_hook_begin(void)
{
    uint32_t sequence = atomic_load_explicit(&s_hook.sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u)
        sequence = 0u;
    atomic_store_explicit(&s_hook.sequence, sequence + 1u, memory_order_release);
    return sequence + 1u;
}

static void nraw_hook_end(uint32_t sequence, uint32_t valid)
{
    atomic_store_explicit(&s_hook.valid, valid, memory_order_relaxed);
    atomic_store_explicit(&s_hook.sequence, sequence + 1u, memory_order_release);
}

static void nraw_hook_publish(const FxZ63NrawPolicySet *set)
{
    const uint8_t *src = (const uint8_t *)set;
    const uint32_t sequence = nraw_hook_begin();
    for (uint32_t i = 0u; i < NRAW_POLICY_WORDS; ++i) {
        uint32_t word = 0u;
        memcpy(&word, src + i * sizeof(word), sizeof(word));
        atomic_store_explicit(&s_hook.words[i], word, memory_order_relaxed);
    }
    atomic_store_explicit(&s_hook.open_ready, set->open_rows != 0u, memory_order_relaxed);
    nraw_hook_end(sequence, 1u);
}

/* The strip exposes both sizes. Never offer an uncapped 6K plan. */
int fxi_nraw_open_ready(void)
{
    uint32_t seq = atomic_load_explicit(&s_hook.sequence, memory_order_acquire);
    return !(seq & 1u) && atomic_load(&s_hook.valid) && atomic_load(&s_hook.open_ready) &&
           atomic_load(&s_nraw.bound) && atomic_load(&s_nraw.lease) &&
           nraw_tier_of(atomic_load(&s_nraw.choice)) < FX_Z63_NRAW_TIER_COUNT &&
           atomic_load_explicit(&s_hook.sequence, memory_order_acquire) == seq;
}

void fx_z63_nraw_reset(void)
{
    const uint32_t sequence = nraw_hook_begin();
    nraw_hook_end(sequence, 0u);
}

int fxi_nraw_hook_load(FxZ63NrawPolicySet *policy)
{
    if (!policy)
        return 0;
    uint8_t *dst = (uint8_t *)policy;
    uint32_t sequence = atomic_load_explicit(&s_hook.sequence, memory_order_acquire);
    if (!sequence)
        return 0;
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        if (sequence & 1u) {
            sequence = atomic_load_explicit(&s_hook.sequence, memory_order_acquire);
            continue;
        }
        if (!atomic_load_explicit(&s_hook.valid, memory_order_relaxed))
            return 0;
        for (uint32_t i = 0u; i < NRAW_POLICY_WORDS; ++i) {
            const uint32_t word = atomic_load_explicit(&s_hook.words[i], memory_order_relaxed);
            memcpy(dst + i * sizeof(word), &word, sizeof(word));
        }
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&s_hook.sequence, memory_order_acquire) == sequence)
            return 1;
        sequence = atomic_load_explicit(&s_hook.sequence, memory_order_acquire);
    }
    return 0;
}

static int nraw_owner_ok(const FxPlatformOwner *owner, uint64_t token)
{
    return owner && token &&
        atomic_load_explicit(&s_nraw.bound, memory_order_acquire) &&
        atomic_load_explicit(&s_nraw.lease, memory_order_acquire) == token &&
        atomic_load_explicit(&s_nraw.owner, memory_order_acquire) == owner->owner &&
        atomic_load_explicit(&s_nraw.generation, memory_order_acquire) == owner->generation;
}

static int nraw_record_busy(void)
{
    return fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE;
}

static uint32_t nraw_service_revision(void)
{
    uint32_t revision = atomic_load_explicit(&s_hook.revision, memory_order_acquire);
    if (!revision) {
        uint32_t expected = 0u;
        (void)atomic_compare_exchange_strong_explicit(
            &s_hook.revision, &expected, 1u, memory_order_acq_rel, memory_order_acquire);
        revision = atomic_load_explicit(&s_hook.revision, memory_order_acquire);
    }
    return revision;
}

static void nraw_revision_bump(void)
{
    const uint32_t revision = nraw_service_revision();
    if (revision != UINT32_MAX)
        atomic_store_explicit(&s_hook.revision, revision + 1u, memory_order_release);
}

static int nraw_take(void)
{
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&s_nraw.lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return 1;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 0;
}

static void nraw_give(void)
{
    atomic_store_explicit(&s_nraw.lock, 0u, memory_order_release);
}

static FxResult nraw_attach_locked(const FxPlatformOwner *owner, uint64_t token)
{
    if (!owner || !token || !(owner->capabilities & FX_SDK_BINDING))
        return FX_ARGUMENT;
    if (atomic_load_explicit(&s_nraw.bound, memory_order_acquire))
        return FX_BUSY;
    atomic_store_explicit(&s_nraw.owner, owner->owner, memory_order_release);
    atomic_store_explicit(&s_nraw.generation, owner->generation, memory_order_release);
    atomic_store_explicit(&s_nraw.lease, token, memory_order_release);
    atomic_store_explicit(&s_nraw.token, (uint32_t)token, memory_order_release);
    atomic_store_explicit(&s_nraw.choice, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.bound, 1u, memory_order_release);
    atomic_store_explicit(&s_nraw.phase, FX_Z63_NRAW_ACTIVE, memory_order_release);
    return FX_OK;
}

static int nraw_writable(const FxPlatformOwner *owner, uint64_t token)
{
    return nraw_owner_ok(owner, token) && fx_z63_service_master_allowed() &&
        !nraw_record_busy();
}

int fx_z63_video_menu_nraw(uint32_t owner, uint32_t generation, uint32_t pick)
{
    if (!nraw_take()) return 0;
    const uint64_t before = atomic_load_explicit(&s_nraw.choice, memory_order_acquire);
    int ok = !(before & NRAW_MENU_BOUND); /* v2 modules still consume their own events. */
    if (!ok && pick >= 1u && pick <= 4u && atomic_load(&s_nraw.bound) &&
        atomic_load(&s_nraw.lease) && owner == atomic_load(&s_nraw.owner) &&
        generation == atomic_load(&s_nraw.generation) && atomic_load(&s_hook.valid) &&
        fx_z63_service_master_allowed() && !nraw_record_busy() && nraw_service_revision() != UINT32_MAX) {
        uint32_t tier = pick == 2u ? FX_Z63_NRAW_TIER_FINE :
                        pick == 4u ? FX_Z63_NRAW_TIER_BASIC : FX_Z63_NRAW_NONE;
        ok = nraw_select(&s_nraw, before, tier, pick);
        if (ok) { nraw_revision_bump(); ok = FX_VIDEO_MENU_COMMITTED; }
    }
    nraw_give();
    return ok;
}

static FxResult nraw_set_locked(const FxPlatformOwner *owner, uint64_t token,
                                const FxZ63NrawPolicySet *set, int bind)
{
    const uint64_t before = atomic_load_explicit(&s_nraw.choice, memory_order_acquire);
    if (!nraw_owner_ok(owner, token))
        return FX_STALE;
    if (!nraw_writable(owner, token))
        return FX_BUSY;
    if (!nraw_policy_valid(set))
        return FX_ARGUMENT;
    if (set->expected_revision != nraw_service_revision())
        return FX_STALE;
    if (fx_z63_nraw_routes_check(0) != FW_ROUTE_READY)
        return FX_INTEGRITY;
    if (bind) {
        if (set->tier != FX_Z63_NRAW_TIER_FINE || !owner->owner) return FX_ARGUMENT;
        if (before) return FX_STATE;
        nraw_hook_publish(set);
        atomic_store_explicit(&s_nraw.choice, NRAW_MENU_BOUND, memory_order_release);
        return FX_OK;
    }
    if (before & NRAW_MENU_BOUND) {
        FxZ63NrawPolicySet table;
        if (NRAW_MENU_PICK(before) || !fxi_nraw_hook_load(&table)) return FX_STALE;
        table.tier = set->tier;
        table.expected_revision = set->expected_revision;
        if (memcmp(&table, set, sizeof table)) return FX_ARGUMENT;
    } else {
        nraw_hook_publish(set);
    }
    if (!nraw_select(&s_nraw, before, set->tier, 0u)) return FX_BUSY;
    nraw_revision_bump();
    atomic_store_explicit(&s_nraw.last_type, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.last_dims, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.last_index, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.last_bytes, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.last_result, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.capped, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.source_index, 0u, memory_order_release);
    return FX_OK;
}

static FxResult nraw_clear_locked(const FxPlatformOwner *owner, uint64_t token)
{
    if (!nraw_owner_ok(owner, token))
        return FX_STALE;
    if (!nraw_writable(owner, token))
        return FX_BUSY;
    const uint64_t before = atomic_load_explicit(&s_nraw.choice, memory_order_acquire);
    if (nraw_record_busy() || !nraw_select(&s_nraw, before, FX_Z63_NRAW_NONE, 0u)) return FX_BUSY;
    nraw_revision_bump();
    return FX_OK;
}

static void nraw_status(const FxPlatformOwner *owner, uint64_t token,
                        FxServiceReply *reply)
{
    FxZ63NrawPolicySet policy;
    const int loaded = fxi_nraw_hook_load(&policy);
    const uint64_t word = atomic_load_explicit(&s_nraw.choice, memory_order_acquire);
    const uint32_t tier = nraw_tier_of(word);
    reply->value[2] = reply->value[3] = 0u;
    if (nraw_owner_ok(owner, token) && owner->owner) {
        reply->value[3] = FX_Z63_NRAW_MENU_V1;
        reply->value[2] = NRAW_MENU_PICK(word);
    }
    const int active = loaded && nraw_owner_ok(owner, token) &&
        fx_z63_service_master_allowed() && tier < FX_Z63_NRAW_TIER_COUNT;
    const FxZ63NrawStatus status = {
        .revision = nraw_service_revision(),
        .readable = 1u,
        .writable = (uint32_t)(nraw_writable(owner, token) != 0),
        .tier = active ? tier : FX_Z63_NRAW_NONE,
        .phase = atomic_load_explicit(&s_nraw.phase, memory_order_acquire),
        .owner = atomic_load_explicit(&s_nraw.owner, memory_order_acquire),
        .generation = atomic_load_explicit(&s_nraw.generation, memory_order_acquire),
        .bound = atomic_load_explicit(&s_nraw.bound, memory_order_acquire),
        .last_type = atomic_load_explicit(&s_nraw.last_type, memory_order_acquire),
        .last_dims = atomic_load_explicit(&s_nraw.last_dims, memory_order_acquire),
        .last_index = atomic_load_explicit(&s_nraw.last_index, memory_order_acquire),
        .last_bytes = atomic_load_explicit(&s_nraw.last_bytes, memory_order_acquire),
        .last_result = atomic_load_explicit(&s_nraw.last_result, memory_order_acquire),
        .capped = atomic_load_explicit(&s_nraw.capped, memory_order_acquire),
        .source_index = atomic_load_explicit(&s_nraw.source_index, memory_order_acquire),
        .active = (uint32_t)(active != 0),
        .reserved0 = 0u,
        .reserved1 = 0u,
    };
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
}

static void nraw_unbind_locked(void)
{
    atomic_store_explicit(&s_nraw.choice, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.bound, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.owner, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.generation, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.lease, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.token, 0u, memory_order_release);
    atomic_store_explicit(&s_nraw.phase, FX_Z63_NRAW_IDLE, memory_order_release);
    fx_z63_nraw_reset();
}

static FxResult nraw_shared(uint32_t resource_op, FxPlatformOwner *owner,
                            uint64_t token, const FxServiceRequest *q,
                            FxServiceReply *a)
{
    if (!owner || !token)
        return FX_STATE;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (!nraw_take())
            return FX_BUSY;
        const FxResult result = nraw_attach_locked(owner, token);
        if (result == FX_OK) {
            fx_z63_nraw_reset();
            (void)atomic_fetch_add_explicit(&s_nraw.attach_ok, 1u, memory_order_release);
        } else if (result == FX_BUSY) {
            (void)atomic_fetch_add_explicit(&s_nraw.attach_busy, 1u, memory_order_release);
        }
        nraw_give();
        return result;
    }
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC) {
        if (!nraw_take())
            return FX_BUSY;
        FxResult result = FX_OK;
        if (atomic_load_explicit(&s_nraw.bound, memory_order_acquire) &&
            !nraw_owner_ok(owner, token))
            result = FX_STALE;
        else
            nraw_unbind_locked();
        nraw_give();
        return result;
    }
    if (resource_op != FX_RESOURCE_CALL)
        return FX_ARGUMENT;
    if (!q || !a || q->arg[2] > UINT32_MAX || q->arg[3])
        return FX_STALE;
    const uint32_t op = (uint32_t)q->arg[2];
    if (op == FX_Z63_NRAW_STATUS) {
        if (q->bytes)
            return FX_ARGUMENT;
        if (!nraw_take()) return FX_BUSY;
        nraw_status(owner, token, a);
        nraw_give();
        return FX_OK;
    }
    if (!nraw_take())
        return FX_BUSY;
    FxResult result;
    if (op == FX_Z63_NRAW_SET || op == FX_Z63_NRAW_MENU_BIND) {
        FxZ63NrawPolicySet set;
        if (q->bytes != (uint32_t)sizeof(set)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&set, q->data, sizeof(set));
            result = nraw_set_locked(owner, token, &set, op == FX_Z63_NRAW_MENU_BIND);
            a->bytes = 0u;
        }
    } else if (op == FX_Z63_NRAW_CLEAR) {
        result = q->bytes ? FX_ARGUMENT : nraw_clear_locked(owner, token);
    } else {
        result = FX_ARGUMENT;
    }
    nraw_give();
    return result;
}

static void nraw_stop(void)
{
    if (nraw_take()) {
        nraw_unbind_locked();
        nraw_give();
    } else {
        atomic_store_explicit(&s_nraw.choice, 0u, memory_order_release);
        fx_z63_nraw_reset();
    }
}

const FxZ63ModuleService fx_z63_nraw_tier_service = {
    .stop = nraw_stop,
    .shared = nraw_shared,
};
