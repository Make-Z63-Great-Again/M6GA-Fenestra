#include "z63_h265_quality.h"
#include "fenestra_weak.h"
#include "../port.h"
#include "../record_session.h"
#include "fenestra_memory.h"

#if defined(__aarch64__)
#define H265_MOVIE_STATE (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0))
#else
extern uint32_t fx_test_z63_movie_state;
#define H265_MOVIE_STATE fx_test_z63_movie_state
#if !defined(FX_Z63_H265_HOST_HOOKS)
FX_WEAK_DEF(void *, fx_z63_h265_stock_copy, (void *out, const void *input,
                                                    uint64_t bytes)) {
    (void)out; (void)input; (void)bytes;
    return 0;
}
FX_WEAK_DEF(uint32_t, fx_z63_h265_hook_selector_key, (void)) { return 0u; }
#endif
#endif

typedef struct {
    uint32_t sequence, active;
    uint32_t scale_numerator, scale_denominator;
    uint32_t rate_min_inclusive, rate_max_exclusive, selector_key_expected;
    uint64_t eligible_rows;
} H265HookSnapshot;

static int h265_take(FxZ63H265Quality *quality, int spin) {
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&quality->lock, 1u, memory_order_acquire)) {
        if (!spin || ++tries >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

static void h265_give(FxZ63H265Quality *quality) {
    atomic_store_explicit(&quality->lock, 0u, memory_order_release);
}

static uint32_t h265_revision(FxZ63H265Quality *quality) {
    uint32_t revision = atomic_load_explicit(&quality->revision, memory_order_acquire);
    if (!revision) {
        revision = 1u;
        atomic_store_explicit(&quality->revision, revision, memory_order_release);
    }
    return revision;
}

static int h265_bound(const FxZ63H265Quality *quality) {
    return quality &&
        atomic_load_explicit(&quality->bound, memory_order_acquire) &&
        atomic_load_explicit(&quality->lease, memory_order_acquire) != 0u;
}

static int h265_owner_ok(const FxZ63H265Quality *quality, const FxPlatformOwner *owner,
                         uint64_t token) {
    return quality && owner && token && h265_bound(quality) &&
        atomic_load_explicit(&quality->lease, memory_order_acquire) == token &&
        atomic_load_explicit(&quality->owner, memory_order_acquire) == owner->owner &&
        atomic_load_explicit(&quality->generation, memory_order_acquire) == owner->generation;
}

static int h265_admitted(FxZ63PortState *port, FxPlatformOwner *owner) {
    return owner &&
        atomic_load_explicit(&owner->phase, memory_order_acquire) == FX_OWNER_RUNNING &&
        !(atomic_load_explicit(&port->settings, memory_order_acquire) & FX_Z63_SETTINGS_STOP) &&
        fx_z63_port_admits_modules();
}

static int h265_record_window(void) {
    FxZ63RecordSession *record = fx_z63_record_session_state();
    if (record) {
        uint32_t phase = atomic_load_explicit(&record->phase, memory_order_acquire);
        if (phase == FX_Z63_RECORD_ARMED || phase == FX_Z63_RECORD_ACTIVE ||
            phase == FX_Z63_RECORD_STOPPING || phase == FX_Z63_RECORD_FAULT) return 1;
    }
    return H265_MOVIE_STATE != 0u;
}

static int h265_feature_allowed(const FxZ63PortState *port) {
    if (!port) return 0;
    if (!atomic_load_explicit(&port->fenestra_gate_enforced, memory_order_acquire))
        return 1;
    return port->fenestra_allowed_fn &&
        port->fenestra_allowed_fn(&port->fenestra_adapter, "h265_quality");
}

static int h265_writable(FxZ63H265Quality *quality, FxZ63PortState *port,
                         FxPlatformOwner *owner, uint64_t token) {
    return h265_admitted(port, owner) && fx_z63_item51_master(&port->item51) &&
        h265_feature_allowed(port) &&
        h265_owner_ok(quality, owner, token) &&
        !h265_record_window();
}

static void h265_config_publish(FxZ63PortState *port,
                                const FxZ63H265QualitySet *set, uint32_t active) {
    FxZ63H265Hook *hook = &port->h265_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u) sequence = 0u;
    atomic_store_explicit(&hook->sequence, sequence + 1u, memory_order_release);
    if (set && active) {
        atomic_store_explicit(&hook->scale_numerator, set->scale_numerator, memory_order_relaxed);
        atomic_store_explicit(&hook->scale_denominator, set->scale_denominator, memory_order_relaxed);
        atomic_store_explicit(&hook->rate_min_inclusive, set->rate_min_inclusive, memory_order_relaxed);
        atomic_store_explicit(&hook->rate_max_exclusive, set->rate_max_exclusive, memory_order_relaxed);
        atomic_store_explicit(&hook->selector_key_expected, set->selector_key_expected,
                              memory_order_relaxed);
        atomic_store_explicit(&hook->eligible_rows, set->eligible_rows, memory_order_relaxed);
    } else {
        atomic_store_explicit(&hook->scale_numerator, 1u, memory_order_relaxed);
        atomic_store_explicit(&hook->scale_denominator, 1u, memory_order_relaxed);
        atomic_store_explicit(&hook->rate_min_inclusive, 0u, memory_order_relaxed);
        atomic_store_explicit(&hook->rate_max_exclusive, 0u, memory_order_relaxed);
        atomic_store_explicit(&hook->selector_key_expected, 0u, memory_order_relaxed);
        atomic_store_explicit(&hook->eligible_rows, 0u, memory_order_relaxed);
    }
    atomic_store_explicit(&hook->active, active ? 1u : 0u, memory_order_relaxed);
    atomic_store_explicit(&hook->sequence, sequence + 2u, memory_order_release);
}

static int h265_config_load(const FxZ63PortState *port, H265HookSnapshot *out) {
    const FxZ63H265Hook *hook = &port->h265_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    if (!sequence) return 0;
    for (uint32_t tries = 0u; tries < 8u; ++tries) {
        if (sequence & 1u) {
            sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
            continue;
        }
        out->sequence = sequence;
        out->active = atomic_load_explicit(&hook->active, memory_order_relaxed);
        out->scale_numerator = atomic_load_explicit(&hook->scale_numerator, memory_order_relaxed);
        out->scale_denominator = atomic_load_explicit(&hook->scale_denominator, memory_order_relaxed);
        out->rate_min_inclusive = atomic_load_explicit(&hook->rate_min_inclusive,
                                                       memory_order_relaxed);
        out->rate_max_exclusive = atomic_load_explicit(&hook->rate_max_exclusive,
                                                       memory_order_relaxed);
        out->selector_key_expected = atomic_load_explicit(&hook->selector_key_expected,
                                                          memory_order_relaxed);
        out->eligible_rows = atomic_load_explicit(&hook->eligible_rows, memory_order_relaxed);
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&hook->sequence, memory_order_acquire) == sequence)
            return out->active != 0u;
        sequence = atomic_load_explicit(&hook->sequence, memory_order_acquire);
    }
    return 0;
}

void fx_z63_h265_hook_reset(FxZ63PortState *port) {
    if (!port) return;
    if (h265_take(&port->h265, 1)) {
        h265_config_publish(port, 0, 0u);
        atomic_store_explicit(&port->h265.state, 0u, memory_order_release);
        h265_give(&port->h265);
    } else {
        atomic_store_explicit(&port->h265_hook.active, 0u, memory_order_release);
    }
}

static void h265_status(FxZ63H265Quality *quality, FxZ63PortState *port, FxPlatformOwner *owner,
                        uint64_t token, FxServiceReply *reply) {
    uint32_t state = atomic_load_explicit(&quality->state, memory_order_acquire);
    FxZ63H265QualityStatus status = {
        .revision = h265_revision(quality),
        .readable = 1u,
        .writable = (uint32_t)(h265_writable(quality, port, owner, token) != 0),
        .tier = fx_z63_h265_state_tier(state),
        .active = (uint32_t)(fx_z63_item51_master(&port->item51) &&
                             h265_feature_allowed(port) &&
                             fx_z63_h265_state_active(state) != 0),
        .last_index = atomic_load_explicit(&quality->last_index, memory_order_relaxed),
        .last_source_bps = atomic_load_explicit(&quality->last_source_bps, memory_order_relaxed),
        .last_target_bps = atomic_load_explicit(&quality->last_target_bps, memory_order_relaxed),
        .last_result = atomic_load_explicit(&quality->last_result, memory_order_relaxed),
        .applied = atomic_load_explicit(&quality->applied, memory_order_relaxed),
    };
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = sizeof(status);
}

static int h265_set_valid(const FxZ63H265QualitySet *set) {
    const uint64_t row_mask = (UINT64_C(1) << Z63_H265_ROW_COUNT) - 1u;
    return set->tier > 0u && set->tier < FX_Z63_H265_TIER_COUNT && !set->reserved &&
        set->scale_denominator && set->scale_denominator <= 10001u &&
        set->scale_numerator && set->scale_numerator <= set->scale_denominator &&
        set->rate_min_inclusive < set->rate_max_exclusive &&
        set->selector_key_expected <= 1u &&
        (set->eligible_rows & ~row_mask) == 0u;
}

static FxResult h265_set(FxZ63H265Quality *quality, FxZ63PortState *port, FxPlatformOwner *owner,
                         uint64_t token, const FxZ63H265QualitySet *set) {
    if (!h265_owner_ok(quality, owner, token)) return FX_BUSY;
    if (set->expected_revision != h265_revision(quality)) return FX_STALE;
    if (!h265_set_valid(set)) return FX_ARGUMENT;
    if (!h265_writable(quality, port, owner, token)) return FX_BUSY;
    uint32_t revision = h265_revision(quality);
    if (revision == UINT32_MAX) return FX_BUDGET;
    h265_config_publish(port, set, 1u);
    atomic_store_explicit(&quality->state, fx_z63_h265_state_pack(set->tier, 1u),
                          memory_order_release);
    atomic_store_explicit(&quality->last_index, 0u, memory_order_relaxed);
    atomic_store_explicit(&quality->last_source_bps, 0u, memory_order_relaxed);
    atomic_store_explicit(&quality->last_target_bps, 0u, memory_order_relaxed);
    atomic_store_explicit(&quality->last_result, 0u, memory_order_relaxed);
    atomic_store_explicit(&quality->applied, 0u, memory_order_relaxed);
    atomic_store_explicit(&quality->revision, revision + 1u, memory_order_release);
    return FX_OK;
}

static FxResult h265_clear(FxZ63H265Quality *quality, FxZ63PortState *port, FxPlatformOwner *owner,
                           uint64_t token) {
    if (!h265_owner_ok(quality, owner, token)) return FX_BUSY;
    if (!h265_writable(quality, port, owner, token)) return FX_BUSY;
    uint32_t revision = h265_revision(quality);
    if (revision == UINT32_MAX) return FX_BUDGET;
    h265_config_publish(port, 0, 0u);
    atomic_store_explicit(&quality->state, 0u, memory_order_release);
    atomic_store_explicit(&quality->revision, revision + 1u, memory_order_release);
    return FX_OK;
}

static FxResult h265_attach_locked(FxZ63PortState *port, FxZ63H265Quality *quality,
                                   FxPlatformOwner *owner, uint64_t token) {
    if (!quality || !owner || !token || !(owner->capabilities & FX_SDK_BINDING))
        return FX_ARGUMENT;
    if (atomic_load_explicit(&quality->bound, memory_order_acquire)) {
        return FX_OK;
    }
    h265_config_publish(port, 0, 0u);
    atomic_store_explicit(&quality->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&quality->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&quality->lease, token, memory_order_release);
    atomic_store_explicit(&quality->state, 0u, memory_order_release);
    atomic_store_explicit(&quality->bound, 1u, memory_order_release);
    (void)h265_revision(quality);
    return FX_OK;
}

static FxResult h265_detach_locked(FxZ63PortState *port, FxZ63H265Quality *quality,
                                   FxPlatformOwner *owner, uint64_t token) {
    if (!h265_bound(quality)) return FX_OK;
    if (!h265_owner_ok(quality, owner, token)) return FX_OK;
    if (h265_record_window()) return FX_BUSY;
    uint32_t revision = h265_revision(quality);
    h265_config_publish(port, 0, 0u);
    atomic_store_explicit(&quality->state, 0u, memory_order_release);
    atomic_store_explicit(&quality->bound, 0u, memory_order_release);
    atomic_store_explicit(&quality->owner, 0u, memory_order_release);
    atomic_store_explicit(&quality->generation, 0u, memory_order_release);
    atomic_store_explicit(&quality->lease, 0u, memory_order_release);
    if (revision != UINT32_MAX)
        atomic_store_explicit(&quality->revision, revision + 1u, memory_order_release);
    return FX_OK;
}

void *fx_z63_h265_select(void *out, const void *input, uint64_t bytes, uint64_t index) {
    void *result = fx_z63_h265_stock_copy(out, input, bytes);
    FxZ63PortState *port = fx_z63_port_state();
    H265HookSnapshot config;
    if (!port || bytes != Z63_H265_ROW_BYTES || index >= Z63_H265_ROW_COUNT ||
        ((uintptr_t)out & 3u) != 0u || !fx_z63_item51_master(&port->item51) ||
        !h265_feature_allowed(port) || !h265_config_load(port, &config))
        return result;
    if (input != (const void *)(uintptr_t)(Z63_H265_TABLE_ADDRESS +
                                           (uint64_t)Z63_H265_ROW_BYTES * index))
        return result;
    if ((config.eligible_rows & (UINT64_C(1) << index)) == 0u)
        return result;
    uint32_t *row = (uint32_t *)out;
    if (row[0] != 1u || !row[7] || !config.scale_denominator)
        return result;
    uint32_t source = row[7];
    uint32_t target = (uint32_t)((uint64_t)source * config.scale_numerator /
                                 config.scale_denominator);
    row[7] = target;
    FxZ63H265Quality *quality = &port->h265;
    atomic_store_explicit(&quality->last_index, (uint32_t)index, memory_order_relaxed);
    atomic_store_explicit(&quality->last_source_bps, source, memory_order_relaxed);
    atomic_store_explicit(&quality->last_target_bps, target, memory_order_relaxed);
    atomic_store_explicit(&quality->last_result, 1u, memory_order_relaxed);
    atomic_store_explicit(&quality->applied, target != source ? 1u : 0u, memory_order_relaxed);
    return result;
}

int fx_z63_h265_rate_rule_active(uint32_t rate) {
    FxZ63PortState *port = fx_z63_port_state();
    H265HookSnapshot config;
    if (!port || !fx_z63_item51_master(&port->item51) ||
        !h265_feature_allowed(port) || !h265_config_load(port, &config))
        return 0;
    return fx_z63_h265_hook_selector_key() == config.selector_key_expected &&
        rate >= config.rate_min_inclusive && rate < config.rate_max_exclusive;
}

FxResult fx_z63_h265_quality_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                      uint64_t *cookie, const FxServiceRequest *request,
                                      FxServiceReply *reply) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !owner || !cookie || !token) return FX_ARGUMENT;
    FxZ63H265Quality *quality = &port->h265;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie) return FX_BUSY;
        if (!h265_take(quality, 1)) return FX_BUSY;
        FxResult result = h265_admitted(port, owner)
            ? h265_attach_locked(port, quality, owner, token) : FX_INTERRUPTED;
        h265_give(quality);
        if (result == FX_OK) *cookie = token;
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_STALE;
        if (!h265_take(quality, 1)) return FX_BUSY;
        FxResult result = h265_detach_locked(port, quality, owner, token);
        h265_give(quality);
        if (result == FX_OK && op == FX_RESOURCE_DETACH) *cookie = 0u;
        return result;
    }
    if (op != FX_RESOURCE_CALL || !request || !reply || request->arg[3]) return FX_ARGUMENT;
    if (!(owner->capabilities & FX_SDK_BINDING)) return FX_CAPABILITY;
    if (*cookie != token) return FX_STALE;
    if (!h265_take(quality, 0)) return FX_BUSY;
    FxResult result;
    uint32_t command = (uint32_t)request->arg[2];
    if (command == FX_Z63_H265_STATUS) {
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            h265_status(quality, port, owner, token, reply);
            result = FX_OK;
        }
    } else if (command == FX_Z63_H265_SET) {
        FxZ63H265QualitySet set;
        if (request->bytes != sizeof(set)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&set, request->data, sizeof(set));
            result = h265_set(quality, port, owner, token, &set);
        }
    } else if (command == FX_Z63_H265_CLEAR) {
        result = request->bytes ? FX_ARGUMENT : h265_clear(quality, port, owner, token);
    } else {
        result = FX_ARGUMENT;
    }
    h265_give(quality);
    return result;
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int h265_gate_ctrl(struct FxZ63PortState *port, uint32_t op)
{
    (void)op;
    fx_z63_h265_hook_reset(port);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(h265_quality, {
    .id_code = Z63_FEATURE_H265_QUALITY,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = h265_gate_ctrl,
});
