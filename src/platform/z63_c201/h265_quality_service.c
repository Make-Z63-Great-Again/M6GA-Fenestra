#include "h265_quality.h"
#include "port.h"
#include "record_session.h"
#include "fenestra_memory.h"

#if defined(__aarch64__)
#define H265_MOVIE_STATE (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0))
#define H265_SELECTOR_KEY (*(const volatile uint32_t *)(uintptr_t)Z63_H265_SELECTOR_KEY)
#else
extern uint32_t fx_test_z63_movie_state;
extern uint32_t fx_test_z63_h265_selector_key;
#define H265_MOVIE_STATE fx_test_z63_movie_state
#define H265_SELECTOR_KEY fx_test_z63_h265_selector_key
#endif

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

static void h265_note(FxZ63PortState *port, uint32_t op, uint32_t command,
                      FxResult result) {
    if (!port) return;
    atomic_store_explicit(&port->h265_last_service_op,
                          op == FX_RESOURCE_CALL ? 0x100u | command : op,
                          memory_order_release);
    atomic_store_explicit(&port->h265_last_service_error, (uint32_t)result,
                          memory_order_release);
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

/* The candidate's write/cleanup window is wider than fx_z63_record_active():
 * ARMED and STOPPING also own the encoder/session state, and a native movie
 * state is included even when the G2 session is not involved. */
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

static void h265_status(FxZ63H265Quality *quality, FxZ63PortState *port, FxPlatformOwner *owner,
                        uint64_t token, FxServiceReply *reply) {
    uint32_t state = atomic_load_explicit(&quality->state, memory_order_acquire);
    Z63H265Status status = {
        .revision = h265_revision(quality),
        .readable = 1u,
        .writable = (uint32_t)(h265_writable(quality, port, owner, token) != 0),
        .tier = fx_z63_h265_state_tier(state),
        .active = (uint32_t)(fx_z63_item51_master(&port->item51) != 0 &&
                             h265_feature_allowed(port) &&
                             fx_z63_h265_state_active(state) != 0),
        .last_index = atomic_load_explicit(&quality->last_index, memory_order_relaxed),
        .last_source_bps = atomic_load_explicit(&quality->last_source_bps, memory_order_relaxed),
        .last_target_bps = atomic_load_explicit(&quality->last_target_bps, memory_order_relaxed),
        .last_result = atomic_load_explicit(&quality->last_result, memory_order_relaxed),
        .applied = atomic_load_explicit(&quality->applied, memory_order_relaxed),
    };
    uint32_t native_tier = 0u;
    if (fx_z63_item51_h265_tier(port, &native_tier)) {
        status.tier = native_tier;
        status.active = 1u;
    }
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = sizeof(status);
}

static FxResult h265_set(FxZ63H265Quality *quality, FxZ63PortState *port, FxPlatformOwner *owner,
                         uint64_t token, const Z63H265Set *set) {
    if (!h265_owner_ok(quality, owner, token)) return FX_BUSY;
    if (set->expected_revision != h265_revision(quality)) return FX_STALE;
    if (!h265_writable(quality, port, owner, token)) return FX_BUSY;
    uint32_t revision = h265_revision(quality);
    if (revision == UINT32_MAX) return FX_BUDGET;
    atomic_store_explicit(&quality->state, fx_z63_h265_state_pack(set->tier, 1u),
                          memory_order_release);
    atomic_store_explicit(&quality->revision, revision + 1u, memory_order_release);
    return FX_OK;
}

static FxResult h265_clear(FxZ63H265Quality *quality, FxZ63PortState *port, FxPlatformOwner *owner,
                           uint64_t token) {
    if (!h265_owner_ok(quality, owner, token)) return FX_BUSY;
    if (!h265_writable(quality, port, owner, token)) return FX_BUSY;
    uint32_t revision = h265_revision(quality);
    if (revision == UINT32_MAX) return FX_BUDGET;
    atomic_store_explicit(&quality->state, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.h265_selected, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.h265_tier, 0u, memory_order_release);
    atomic_store_explicit(&quality->revision, revision + 1u, memory_order_release);
    return FX_OK;
}

static FxResult h265_attach_locked(FxZ63H265Quality *quality, FxZ63PortState *port,
                                   FxPlatformOwner *owner, uint64_t token) {
    if (!quality || !owner || !token || !(owner->capabilities & FX_SDK_BINDING))
        return FX_ARGUMENT;
    if (atomic_load_explicit(&quality->bound, memory_order_acquire)) {
        /* A second lease is read-only; the first lease keeps write ownership. */
        return FX_OK;
    }
    atomic_store_explicit(&quality->owner, owner->owner, memory_order_release);
    atomic_store_explicit(&quality->generation, owner->generation, memory_order_release);
    atomic_store_explicit(&quality->lease, token, memory_order_release);
    atomic_store_explicit(&quality->state, 0u, memory_order_release);
    atomic_store_explicit(&quality->bound, 1u, memory_order_release);
    atomic_store_explicit(&port->item51.h265_selected, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.h265_tier, 0u, memory_order_release);
    (void)h265_revision(quality);
    return FX_OK;
}

static FxResult h265_detach_locked(FxZ63H265Quality *quality, FxZ63PortState *port,
                                   FxPlatformOwner *owner, uint64_t token) {
    if (!h265_bound(quality)) return FX_OK;
    if (!h265_owner_ok(quality, owner, token)) return FX_OK;
    if (h265_record_window()) return FX_BUSY;
    uint32_t revision = h265_revision(quality);
    atomic_store_explicit(&quality->state, 0u, memory_order_release);
    atomic_store_explicit(&quality->bound, 0u, memory_order_release);
    atomic_store_explicit(&quality->owner, 0u, memory_order_release);
    atomic_store_explicit(&quality->generation, 0u, memory_order_release);
    atomic_store_explicit(&quality->lease, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.h265_selected, 0u, memory_order_release);
    atomic_store_explicit(&port->item51.h265_tier, 0u, memory_order_release);
    if (revision != UINT32_MAX)
        atomic_store_explicit(&quality->revision, revision + 1u, memory_order_release);
    return FX_OK;
}

void *fx_z63_h265_select(void *out, const void *input, uint64_t bytes, uint64_t index) {
    void *result = fx_z63_h265_stock_copy(out, input, bytes);
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || bytes != Z63_H265_ROW_BYTES || index > Z63_H265_LAST_ROW) return result;
    if (!fx_z63_item51_master(&port->item51)) return result;
    if (!h265_feature_allowed(port)) return result;
    uint32_t tier = 0u;
    const int menu = fx_z63_item51_h265_tier(port, &tier);
    uint32_t state = atomic_load_explicit(&port->h265.state, memory_order_acquire);
    if (!menu && !fx_z63_h265_state_active(state)) return result;
    if (!menu) tier = fx_z63_h265_state_tier(state);
    if (((uintptr_t)out & 3u) != 0u) return result;
    if (!fx_z63_h265_source_ok((uint64_t)(uintptr_t)input, index)) return result;
    (void)fx_z63_h265_apply(&port->h265, (uint32_t)index,
                            tier, (uint32_t *)out,
                            Z63_H265_ROW_BYTES);
    return result;
}

int fx_z63_h265_rate_rule_active(uint32_t rate) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !fx_z63_item51_master(&port->item51)) return 0;
    if (!h265_feature_allowed(port)) return 0;
    uint32_t tier = 0u;
    if (fx_z63_item51_h265_tier(port, &tier))
        return fx_z63_h265_rate_rule(rate, (uint32_t)H265_SELECTOR_KEY, 1u);
    uint32_t state = atomic_load_explicit(&port->h265.state, memory_order_acquire);
    return fx_z63_h265_rate_rule(rate, (uint32_t)H265_SELECTOR_KEY,
                                 fx_z63_h265_state_active(state));
}

FxResult fx_z63_h265_quality_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                      uint64_t *cookie, const FxServiceRequest *request,
                                      FxServiceReply *reply) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !owner || !cookie || !token) return FX_ARGUMENT;
    FxZ63H265Quality *quality = &port->h265;
    if (op == FX_RESOURCE_ATTACH) {
        FxResult result = FX_BUSY;
        if (!*cookie && h265_take(quality, 1)) {
            result = h265_admitted(port, owner)
                ? h265_attach_locked(quality, port, owner, token) : FX_INTERRUPTED;
            h265_give(quality);
            if (result == FX_OK) *cookie = token;
        }
        h265_note(port, op, 0u, result);
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        FxResult result = FX_BUSY;
        if (*cookie != token) {
            result = FX_STALE;
        } else if (h265_take(quality, 1)) {
            result = h265_detach_locked(quality, port, owner, token);
            h265_give(quality);
            if (result == FX_OK && op == FX_RESOURCE_DETACH) *cookie = 0u;
        }
        h265_note(port, op, 0u, result);
        return result;
    }
    if (op != FX_RESOURCE_CALL || !request || !reply || request->arg[3]) {
        h265_note(port, op, 0u, FX_ARGUMENT);
        return FX_ARGUMENT;
    }
    if (!owner || !(owner->capabilities & FX_SDK_BINDING)) {
        h265_note(port, op, (uint32_t)request->arg[2], FX_CAPABILITY);
        return FX_CAPABILITY;
    }
    if (*cookie != token) {
        h265_note(port, op, (uint32_t)request->arg[2], FX_STALE);
        return FX_STALE;
    }
    if (!h265_take(quality, 0)) {
        h265_note(port, op, (uint32_t)request->arg[2], FX_BUSY);
        return FX_BUSY;
    }
    FxResult result;
    uint32_t command = (uint32_t)request->arg[2];
    if (command == Z63_H265_STATUS) {
        if (request->bytes) {
            result = FX_ARGUMENT;
        } else {
            h265_status(quality, port, owner, token, reply);
            result = FX_OK;
        }
    } else if (command == Z63_H265_SET) {
        Z63H265Set set;
        if (request->bytes != sizeof(set)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&set, request->data, sizeof(set));
            if (!set.expected_revision || set.tier >= Z63_H265_TIER_COUNT || set.reserved) {
                result = FX_ARGUMENT;
            } else {
                result = h265_set(quality, port, owner, token, &set);
            }
        }
    } else if (command == Z63_H265_CLEAR) {
        result = request->bytes ? FX_ARGUMENT : h265_clear(quality, port, owner, token);
    } else {
        result = FX_ARGUMENT;
    }
    h265_give(quality);
    h265_note(port, op, command, result);
    return result;
}
