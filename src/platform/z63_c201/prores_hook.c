/* C2.01 ProRes v2 service and hook primitives.
 *
 * Grade/menu/restore policy and writer/rate data belong to the prores_ctrl
 * WLM. Port keeps verified stock getters/setters, pointer install/restore,
 * route hooks, a seqlock-published policy, and a raw snapshot rollback for
 * release/panic safety.
 */
#include "prores.h"
#include "sdk_services/z63_menu_declare.h"
#include "prores_writer_routes.h"
#include "opengate.h"
#include "item51.h"
#include "port.h"
#include "fenestra_memory.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_weak.h"

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);

#if defined(__aarch64__)
extern uint32_t fx_z63_prores_movie_state_raw(void);
#else
extern uint32_t fx_test_z63_movie_state;
#endif

uint32_t fx_z63_prores_movie_state(void) {
#if defined(__aarch64__)
    return fx_z63_prores_movie_state_raw();
#else
    return fx_test_z63_movie_state;
#endif
}

static int prores_get(uint32_t key, uint32_t *value) {
    return value && fx_z63_video_native_get(key, value) == 1u;
}

static FxResult prores_set_verified(uint32_t key, uint32_t value, uint32_t *readback) {
    uint32_t observed = 0u;
    if (fx_z63_video_native_set(key, value) != 1u)
        return FX_IO;
    if (!prores_get(key, &observed))
        return FX_STATE;
    if (readback)
        *readback = observed;
    return observed == value ? FX_OK : FX_INTEGRITY;
}

static int prores_take(FxZ63PortState *port) {
    if (!port)
        return 0;
    for (uint32_t spin = 0u; spin < 200000u; ++spin) {
        if (!atomic_exchange_explicit(&port->video_lock, 1u, memory_order_acquire))
            return 1;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 0;
}

static void prores_give(FxZ63PortState *port) {
    atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
}

static int prores_feature_allowed(const FxZ63PortState *port) {
    return port && (!atomic_load_explicit(&port->fenestra_gate_enforced,
                                          memory_order_acquire) ||
        (port->fenestra_allowed_fn &&
         port->fenestra_allowed_fn(&port->fenestra_adapter, "prores_ctrl")));
}

static int prores_owner_ok(const FxZ63PortState *port, const FxPlatformOwner *owner,
                           uint64_t token) {
    const FxZ63ProResHook *hook = port ? &port->prores_hook : 0;
    return hook && owner && token &&
        atomic_load_explicit(&hook->bound, memory_order_acquire) &&
        atomic_load_explicit(&hook->lease, memory_order_acquire) == token &&
        atomic_load_explicit(&hook->owner, memory_order_acquire) == owner->owner &&
        atomic_load_explicit(&hook->generation, memory_order_acquire) == owner->generation;
}

static uint32_t prores_revision(FxZ63PortState *port) {
    _Atomic uint32_t *slot = &port->prores_hook.revision;
    uint32_t revision = atomic_load_explicit(slot, memory_order_acquire);
    if (!revision) {
        uint32_t expected = 0u;
        (void)atomic_compare_exchange_strong_explicit(
            slot, &expected, 1u, memory_order_acq_rel, memory_order_acquire);
        revision = atomic_load_explicit(slot, memory_order_acquire);
    }
    return revision;
}

static uint32_t prores_revision_bump(FxZ63PortState *port) {
    uint32_t revision = prores_revision(port);
    if (revision != UINT32_MAX)
        revision += 1u;
    atomic_store_explicit(&port->prores_hook.revision, revision, memory_order_release);
    return revision;
}

static uint32_t prores_hook_begin(FxZ63PortState *port) {
    FxZ63ProResHook *hook = &port->prores_hook;
    uint32_t sequence = atomic_load_explicit(&hook->sequence, memory_order_relaxed);
    if (sequence >= UINT32_MAX - 2u)
        sequence = 0u;
    atomic_store_explicit(&hook->sequence, sequence + 1u, memory_order_release);
    return sequence + 1u;
}

static void prores_hook_end(FxZ63PortState *port, uint32_t sequence, uint32_t valid) {
    atomic_store_explicit(&port->prores_hook.valid, valid, memory_order_relaxed);
    atomic_store_explicit(&port->prores_hook.sequence, sequence + 1u, memory_order_release);
}

void fx_z63_prores_hook_reset(FxZ63PortState *port) {
    if (!port)
        return;
    uint32_t sequence = prores_hook_begin(port);
    prores_hook_end(port, sequence, 0u);
}

static int prores_policy_valid(const FxZ63ProResPolicySet *p) {
    if (!p || p->reserved[0] || p->reserved[1] || p->reserved[2] ||
        p->grade_count != FX_Z63_PRO_RES_GRADE_COUNT ||
        !p->file_type_prores || p->file_type_prores > p->file_type_max ||
        p->file_type_max > 15u || p->tone_max > 2u ||
        !p->template_len || p->template_len > FX_Z63_PRO_RES_TEMPLATE_MAX ||
        p->file_type_prores > 15u || !p->name_capacity ||
        p->name_capacity > 31u || p->name_len_off >= p->template_len ||
        p->name_off > p->template_len ||
        p->name_capacity > p->template_len - p->name_off ||
        p->fourcc_count > FX_Z63_PRO_RES_FOURCC_MAX ||
        !p->rate_rows || p->rate_rows > FX_Z63_PRO_RES_RATE_ROWS_MAX ||
        !p->rate_den || !p->rate_unit ||
        p->nctg_grade >= FX_Z63_PRO_RES_GRADE_COUNT ||
        p->nctg_file_type > p->file_type_max || p->nctg_from_class > 1u ||
        p->nctg_to_class > 1u ||
        p->type_min_grade > p->type_max_grade ||
        p->type_max_grade >= p->grade_count)
        return 0;
    for (uint32_t g = 0u; g < p->grade_count; ++g) {
        if (p->name_len[g] > p->name_capacity ||
            p->name_len[g] > FX_Z63_PRO_RES_NAME_MAX ||
            p->type_value[g] >= FX_Z63_PRO_RES_GRADE_COUNT)
            return 0;
    }
    return 1;
}

static void prores_policy_publish(FxZ63PortState *port, const FxZ63ProResPolicySet *policy) {
    FxZ63ProResHook *hook = &port->prores_hook;
    const uint8_t *src = (const uint8_t *)policy;
    const uint32_t count = (uint32_t)(sizeof(*policy) / sizeof(uint32_t));
    uint32_t sequence = prores_hook_begin(port);
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t word;
        memcpy(&word, src + i * sizeof(word), sizeof(word));
        atomic_store_explicit(&hook->words[i], word, memory_order_relaxed);
    }
    prores_hook_end(port, sequence, 1u);
}

int fx_z63_prores_hook_load(const FxZ63PortState *port, FxZ63ProResPolicySet *policy) {
    if (!port || !policy)
        return 0;
    const FxZ63ProResHook *hook = &port->prores_hook;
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

static uint32_t prores_file_type_max(FxZ63PortState *port) {
    FxZ63ProResPolicySet policy;
    return fx_z63_prores_hook_load(port, &policy) ? policy.file_type_max : 15u;
}

static FxResult prores_restore_snapshot_locked(FxZ63PortState *port, uint32_t flags,
                                               uint32_t requested_type,
                                               uint32_t requested_tone) {
    uint32_t type = 0u, tone = 0u;
    if (!port)
        return FX_ARGUMENT;
    if (fx_z63_prores_movie_state() != 0u)
        return FX_BUSY;
    if (port->prores_captured &&
        (flags & (FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE)) &&
        (requested_type != port->prores_saved_type ||
         requested_tone != port->prores_saved_tone))
        return FX_STALE;
    if (flags & FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE)
        fx_z63_prores_writer_restore(port);
    if (port->prores_captured) {
        if (!prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
            !prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone)) {
            port->prores_restore = (uint32_t)FX_STATE;
            return FX_STATE;
        }
        /* No longer the type this feature set: the user has picked another. */
        FxZ63ProResPolicySet policy;
        if (type != port->prores_saved_type &&
            type != (fx_z63_prores_hook_load(port, &policy) ? policy.file_type_prores : 4u))
            flags &= ~(uint32_t)(FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE);
        FxResult result = FX_OK;
        if ((flags & FX_Z63_PRO_RES_RESTORE_TYPE) &&
            port->prores_saved_type <= prores_file_type_max(port) &&
            type != port->prores_saved_type)
            result = prores_set_verified(FX_Z63_PRO_RES_FILE_TYPE_KEY,
                                         port->prores_saved_type, &type);
        if (result == FX_OK && (flags & FX_Z63_PRO_RES_RESTORE_TONE) &&
            port->prores_saved_tone <= 2u && tone != port->prores_saved_tone)
            result = prores_set_verified(FX_Z63_PRO_RES_TONE_KEY,
                                         port->prores_saved_tone, &tone);
        if (result == FX_OK && (flags &
                (FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE)) &&
            (!prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
             !prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone) ||
             ((flags & FX_Z63_PRO_RES_RESTORE_TYPE) &&
              port->prores_saved_type <= prores_file_type_max(port) &&
              type != port->prores_saved_type) ||
             ((flags & FX_Z63_PRO_RES_RESTORE_TONE) &&
              port->prores_saved_tone <= 2u &&
              tone != port->prores_saved_tone)))
            result = FX_INTEGRITY;
        if (result != FX_OK) {
            port->prores_pending = 1u;
            port->prores_restore = (uint32_t)result;
            atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
            return result;
        }
        if (flags & FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE) {
            port->prores_captured = 0u;
            port->prores_saved_type = 0u;
            port->prores_saved_tone = 0u;
            port->prores_owner = 0u;
            port->prores_token = 0u;
        }
    } else if (flags & FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE) {
        port->prores_captured = 0u;
        port->prores_owner = 0u;
        port->prores_token = 0u;
    }
    if (flags & FX_Z63_PRO_RES_RESTORE_RESET_GRADE) {
        port->prores_grade = FX_Z63_PRO_RES_GRADE_HQ;
        port->prores_pending = 0u;
        atomic_store_explicit(&port->prores_deferred, 0u, memory_order_release);
    }
    port->prores_restore = 1u;
    return FX_OK;
}

void fx_z63_prores_service_locked(FxZ63PortState *port) {
    if (!port || !port->prores_pending ||
        fx_z63_prores_movie_state() != 0u)
        return;
    FxResult result = port->prores_captured ?
        prores_restore_snapshot_locked(port,
            FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE |
            FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
            FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
            FX_Z63_PRO_RES_RESTORE_RESET_GRADE,
            port->prores_saved_type, port->prores_saved_tone) :
        prores_restore_snapshot_locked(port,
            FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
            FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
            FX_Z63_PRO_RES_RESTORE_RESET_GRADE, 0u, 0u);
    if (result != FX_OK) {
        port->prores_pending = 1u;
        atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
    }
}

void fx_z63_prores_service(FxZ63PortState *port) {
    if (!port || !port->prores_pending || fx_z63_prores_movie_state() != 0u)
        return;
    if (!prores_take(port))
        return;
    fx_z63_prores_service_locked(port);
    prores_give(port);
}

void fx_z63_prores_stop_drained(FxZ63PortState *port, uint32_t movie) {
    if (!port || movie != 0u || !port->prores_pending)
        return;
    if (!prores_take(port)) {
        atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
        return;
    }
    fx_z63_prores_service_locked(port);
    prores_give(port);
}

void fx_z63_prores_master_off(FxZ63PortState *port) {
    if (!port)
        return;
    if (!prores_take(port)) {
        if (port->prores_captured)
            port->prores_pending = 1u;
        atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
        return;
    }
    if (fx_z63_prores_movie_state() != 0u) {
        if (port->prores_captured)
            port->prores_pending = 1u;
        fx_z63_prores_writer_restore(port);
        atomic_store_explicit(&port->prores_deferred,
                              port->prores_pending ? 1u : 0u, memory_order_release);
    } else {
        FxResult result = prores_restore_snapshot_locked(port,
            FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE |
            FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
            FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
            FX_Z63_PRO_RES_RESTORE_RESET_GRADE,
            port->prores_saved_type, port->prores_saved_tone);
        port->prores_pending = result == FX_OK ? 0u : 1u;
        atomic_store_explicit(&port->prores_deferred,
                              result == FX_OK ? 0u : 1u, memory_order_release);
    }
    prores_give(port);
}

static void prores_fill_status(FxZ63PortState *port, FxZ63ProResStatus *s) {
    FxZ63ProResPolicySet policy;
    const int valid = fx_z63_prores_hook_load(port, &policy);
    uint32_t type = 0u, tone = 0u;
    (void)prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type);
    (void)prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone);
    *s = (FxZ63ProResStatus){
        .revision = prores_revision(port),
        .file_type = type, .tone = tone,
        .grade = valid && port->prores_captured ?
            (port->prores_grade & 3u) : FX_Z63_PRO_RES_GRADE_HQ,
        .movie = fx_z63_prores_movie_state(),
        .writer_slot = fx_z63_prores_writer_slot(port),
        .writer_ready = port->prores_writer_ready,
        .writer_active = port->prores_writer_active,
        .captured = port->prores_captured,
        .pending = port->prores_pending,
        .saved_type = port->prores_saved_type,
        .saved_tone = port->prores_saved_tone,
        .owner = atomic_load_explicit(&port->prores_hook.owner, memory_order_acquire),
        .generation = atomic_load_explicit(&port->prores_hook.generation, memory_order_acquire),
        .bound = atomic_load_explicit(&port->prores_hook.bound, memory_order_acquire),
        .active = (uint32_t)(valid != 0),
        .restore_state = port->prores_restore,
        .last_result = atomic_load_explicit(&port->prores_hook.last_result, memory_order_acquire),
    };
}

static FxResult prores_apply_locked(FxZ63PortState *port, uint64_t token, const FxZ63ProResApply *request,
                                    FxServiceReply *reply) {
    FxZ63ProResPolicySet policy;
    uint32_t type = 0u, tone = 0u;
    if (!fx_z63_item51_master(&port->item51) || !prores_feature_allowed(port))
        return FX_CAPABILITY;
    if (!fx_z63_prores_hook_load(port, &policy))
        return FX_STATE;
    if (request->grade >= policy.grade_count ||
        (request->flags & ~(uint32_t)(FX_Z63_PRO_RES_APPLY_CAPTURE |
                            FX_Z63_PRO_RES_APPLY_SET_TYPE |
                            FX_Z63_PRO_RES_APPLY_RESET_TONE |
                            FX_Z63_PRO_RES_APPLY_WRITER_INSTALL |
                            FX_Z63_PRO_RES_APPLY_WRITER_RESTORE)))
        return FX_ARGUMENT;
    if (request->expected_revision != prores_revision(port))
        return FX_STALE;
    if (fx_z63_prores_movie_state() != 0u)
        return FX_BUSY;
    if (!prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        !prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone))
        return FX_STATE;
    if (request->grade == FX_Z63_PRO_RES_GRADE_HQ) {
        if (!(request->flags & FX_Z63_PRO_RES_APPLY_WRITER_RESTORE))
            return FX_ARGUMENT;
    } else if (!(request->flags & FX_Z63_PRO_RES_APPLY_WRITER_INSTALL) ||
               !fx_z63_prores_writer_route_available(port)) {
        return FX_CAPABILITY;
    }
    if (!port->prores_captured &&
        !(request->flags & FX_Z63_PRO_RES_APPLY_CAPTURE))
        return FX_ARGUMENT;
    if (request->grade != FX_Z63_PRO_RES_GRADE_HQ) {
        FxResult install = fx_z63_prores_writer_install(port);
        if (install != FX_OK)
            return install;
    }
    if ((request->flags & FX_Z63_PRO_RES_APPLY_CAPTURE) &&
        !port->prores_captured) {
        if (request->saved_type > policy.file_type_max ||
            request->saved_tone > policy.tone_max ||
            request->saved_type != type || request->saved_tone != tone)
            return FX_STALE;
        port->prores_saved_type = type;
        port->prores_saved_tone = tone;
        port->prores_captured = 1u;
    }
    FxResult result = FX_OK;
    if ((request->flags & FX_Z63_PRO_RES_APPLY_SET_TYPE) &&
        type != policy.file_type_prores)
        result = prores_set_verified(FX_Z63_PRO_RES_FILE_TYPE_KEY,
                                     policy.file_type_prores, &type);
    if (result == FX_OK && (request->flags & FX_Z63_PRO_RES_APPLY_RESET_TONE) &&
        tone > policy.tone_max)
        result = prores_set_verified(FX_Z63_PRO_RES_TONE_KEY, 0u, &tone);
    if (result == FX_OK &&
        (!prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
         !prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone) ||
         type != policy.file_type_prores || tone > policy.tone_max))
        result = FX_INTEGRITY;
    if (result == FX_OK && request->grade != FX_Z63_PRO_RES_GRADE_HQ)
        result = fx_z63_prores_writer_install(port);
    if (result != FX_OK) {
        FxResult rollback = prores_restore_snapshot_locked(port,
            FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE |
            FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
            FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
            FX_Z63_PRO_RES_RESTORE_RESET_GRADE,
            port->prores_saved_type, port->prores_saved_tone);
        if (rollback != FX_OK) {
            port->prores_pending = 1u;
            atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
        }
        atomic_store_explicit(&port->prores_hook.last_result, (uint32_t)result,
                              memory_order_release);
        return result;
    }
    if (request->grade == FX_Z63_PRO_RES_GRADE_HQ)
        fx_z63_prores_writer_restore(port);
    port->prores_grade = request->grade;
    port->prores_restore = 0u;
    port->prores_pending = 0u;
    port->prores_owner = (uintptr_t)atomic_load_explicit(&port->prores_hook.owner, memory_order_acquire);
    port->prores_token = token;
    atomic_store_explicit(&port->prores_deferred, 0u, memory_order_release);
    atomic_store_explicit(&port->prores_hook.last_result, (uint32_t)FX_OK,
                          memory_order_release);
    uint32_t revision = prores_revision_bump(port);
    if (reply)
        reply->value[0] = revision;
    return FX_OK;
}

/* Stock page picks that applied / were refused (DIAG.TXT, monotonic). */
static _Atomic uint32_t s_prores_menu_ok, s_prores_menu_fail;

void fx_z63_prores_menu_stats(uint32_t out[2])
{
    if (!out)
        return;
    out[0] = atomic_load_explicit(&s_prores_menu_ok, memory_order_acquire);
    out[1] = atomic_load_explicit(&s_prores_menu_fail, memory_order_acquire);
}

/* Stock-menu pick. The camera's own file-type page runs on the UI thread and
 * cannot queue an SDK event, so Port applies on behalf of the plugin that
 * holds the ProRes lease recorded in the hook. The flag rule restates the
 * plugin's prc_plan_apply rule for this synchronous path; the owner, token,
 * revision and movie checks are the ones the service path already runs. */
FxResult fx_z63_prores_menu_apply(FxZ63PortState *port, uint32_t grade)
{
    if (!port || grade >= FX_Z63_PRO_RES_GRADE_COUNT)
        return FX_ARGUMENT;
    if (!prores_take(port))
        return FX_BUSY;
    const FxZ63ProResHook *hook = &port->prores_hook;
    if (!atomic_load_explicit(&hook->bound, memory_order_acquire)) {
        prores_give(port);
        return FX_STALE;
    }
    uint64_t token = atomic_load_explicit(&hook->lease, memory_order_acquire);
    FxZ63ProResPolicySet policy;
    uint32_t type = 0u, tone = 0u;
    FxZ63ProResApply request = {
        .expected_revision = prores_revision(port),
        .grade = grade,
    };
    FxResult result = FX_OK;
    if (!fx_z63_prores_hook_load(port, &policy) ||
        !prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        !prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone)) {
        result = FX_STATE;
    } else {
        request.saved_type = type;
        request.saved_tone = tone;
        if (!port->prores_captured)
            request.flags |= FX_Z63_PRO_RES_APPLY_CAPTURE;
        if (type != policy.file_type_prores)
            request.flags |= FX_Z63_PRO_RES_APPLY_SET_TYPE;
        if (tone > policy.tone_max)
            request.flags |= FX_Z63_PRO_RES_APPLY_RESET_TONE;
        request.flags |= grade == FX_Z63_PRO_RES_GRADE_HQ
                             ? FX_Z63_PRO_RES_APPLY_WRITER_RESTORE
                             : FX_Z63_PRO_RES_APPLY_WRITER_INSTALL;
        result = prores_apply_locked(port, token, &request, 0);
    }
    atomic_store_explicit(&port->prores_hook.last_result, (uint32_t)result,
                          memory_order_release);
    prores_give(port);
    if (result == FX_OK)
        atomic_fetch_add_explicit(&s_prores_menu_ok, 1u, memory_order_relaxed);
    else
        atomic_fetch_add_explicit(&s_prores_menu_fail, 1u, memory_order_relaxed);
    return result;
}

static uint32_t prores_menu_current(const FxZ63PortState *port, uint32_t fallback)
{
    return (port && port->prores_captured) ? (port->prores_grade & 3u) : fallback;
}

static FxResult prores_menu_apply_hook(FxZ63PortState *port, uint32_t value)
{
    return fx_z63_prores_menu_apply(port, value);
}

static const FxZ63Menu2PlaceHook k_prores_menu_hook = {
    .available = fx_z63_prores_writer_route_available,
    .apply = prores_menu_apply_hook,
    .revert = fx_z63_prores_master_off,
    .current = prores_menu_current,
};

FxResult fx_z63_prores_resource(uint32_t resource_op, FxPlatformOwner *owner,
                                uint64_t token, uint64_t *cookie,
                                const FxServiceRequest *q, FxServiceReply *a) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !owner || !cookie)
        return FX_STATE;
    if (!prores_take(port))
        return FX_BUSY;
    FxResult result = FX_OK;
    FxZ63ProResHook *hook = &port->prores_hook;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (*cookie || atomic_load_explicit(&hook->bound, memory_order_acquire) ||
            !token || !(owner->capabilities & FX_SDK_BINDING)) {
            result = (*cookie || atomic_load_explicit(&hook->bound,
                      memory_order_acquire)) ? FX_BUSY : FX_ARGUMENT;
        } else {
            atomic_store_explicit(&hook->owner, owner->owner, memory_order_release);
            atomic_store_explicit(&hook->generation, owner->generation, memory_order_release);
            atomic_store_explicit(&hook->lease, token, memory_order_release);
            atomic_store_explicit(&hook->bound, 1u, memory_order_release);
            fx_z63_prores_hook_reset(port);
#if FX_Z63_PRO_RES_WRITER
            fx_z63_prores_writer_probe(port);
#else
            port->prores_writer_ready = 0u;
            port->prores_writer_active = 0u;
#endif
            z63_menu2_bind_place_hook(FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                      FX_Z63_MENU2_CONTROL_CHOICE,
                                      &k_prores_menu_hook);
            *cookie = token;
        }
        prores_give(port);
        return result;
    }
    if (*cookie != token || !prores_owner_ok(port, owner, token)) {
        prores_give(port);
        return FX_STALE;
    }
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC) {
        if (resource_op == FX_RESOURCE_DETACH &&
            (port->prores_captured || port->prores_pending) &&
            fx_z63_prores_movie_state() != 0u) {
            prores_give(port);
            return FX_BUSY;
        }
        if (fx_z63_prores_movie_state() != 0u) {
            if (port->prores_captured)
                port->prores_pending = 1u;
            fx_z63_prores_writer_restore(port);
            atomic_store_explicit(&port->prores_deferred, 1u, memory_order_release);
        } else if (port->prores_captured || port->prores_pending) {
            result = prores_restore_snapshot_locked(port,
                FX_Z63_PRO_RES_RESTORE_TYPE | FX_Z63_PRO_RES_RESTORE_TONE |
                FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
                FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
                FX_Z63_PRO_RES_RESTORE_RESET_GRADE,
                port->prores_saved_type, port->prores_saved_tone);
        } else {
            fx_z63_prores_writer_restore(port);
        }
        if (result == FX_OK) {
            atomic_store_explicit(&hook->bound, 0u, memory_order_release);
            atomic_store_explicit(&hook->owner, 0u, memory_order_release);
            atomic_store_explicit(&hook->generation, 0u, memory_order_release);
            atomic_store_explicit(&hook->lease, 0u, memory_order_release);
            fx_z63_prores_hook_reset(port);
            z63_menu2_bind_place_hook(FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE,
                                      FX_Z63_MENU2_CONTROL_CHOICE, 0);
            if (resource_op == FX_RESOURCE_DETACH)
                *cookie = 0u;
        }
        prores_give(port);
        return result;
    }
    if (resource_op != FX_RESOURCE_CALL || !q || !a || q->arg[3] ||
        q->arg[2] > UINT32_MAX) {
        prores_give(port);
        return FX_ARGUMENT;
    }
    uint32_t command = (uint32_t)q->arg[2];
    if (command == FX_Z63_PRO_RES_STATUS) {
        if (q->bytes) {
            result = FX_ARGUMENT;
        } else {
            FxZ63ProResStatus status;
            prores_fill_status(port, &status);
            memcpy(a->data, &status, sizeof(status));
            a->bytes = sizeof(status);
        }
    } else if (command == FX_Z63_PRO_RES_POLICY) {
        FxZ63ProResPolicySet policy;
        if (q->bytes != (uint32_t)sizeof(policy)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&policy, q->data, sizeof(policy));
            if (policy.expected_revision != prores_revision(port))
                result = FX_STALE;
            else if (!prores_policy_valid(&policy))
                result = FX_ARGUMENT;
            else
                prores_policy_publish(port, &policy);
        }
    } else if (command == FX_Z63_PRO_RES_APPLY) {
        FxZ63ProResApply request;
        if (q->bytes != (uint32_t)sizeof(request)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&request, q->data, sizeof(request));
            result = prores_owner_ok(port, owner, token)
                         ? prores_apply_locked(port, token, &request, a) : FX_STALE;
        }
    } else if (command == FX_Z63_PRO_RES_RESTORE) {
        FxZ63ProResRestore request;
        if (q->bytes != (uint32_t)sizeof(request)) {
            result = FX_ARGUMENT;
        } else {
            memcpy(&request, q->data, sizeof(request));
            if (request.expected_revision != prores_revision(port)) {
                result = FX_STALE;
            } else if (request.flags & ~(uint32_t)(
                           FX_Z63_PRO_RES_RESTORE_TYPE |
                           FX_Z63_PRO_RES_RESTORE_TONE |
                           FX_Z63_PRO_RES_RESTORE_WRITER_RESTORE |
                           FX_Z63_PRO_RES_RESTORE_CLEAR_CAPTURE |
                           FX_Z63_PRO_RES_RESTORE_RESET_GRADE)) {
                result = FX_ARGUMENT;
            } else {
                result = prores_restore_snapshot_locked(port, request.flags,
                                                        request.saved_type,
                                                        request.saved_tone);
                if (result == FX_OK)
                    a->value[0] = prores_revision_bump(port);
            }
        }
    } else {
        result = FX_ARGUMENT;
    }
    atomic_store_explicit(&hook->last_result, (uint32_t)result, memory_order_release);
    prores_give(port);
    return result;
}

int fx_z63_prores_bridge_read(FxZ63PortState *port, uint32_t *value,
                              uint32_t *readable, uint32_t *writable,
                              uint32_t movie) {
    uint32_t type = 0u, tone = 0u;
    if (value) *value = 0u;
    if (readable) *readable = 0u;
    if (writable) *writable = 0u;
    if (!port || !value || !readable || !writable)
        return 0;
    if (!prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &type) ||
        !prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone))
        return 0;
    const int enabled = fx_z63_item51_master(&port->item51) != 0;
    const int active = type == FX_Z63_PRO_RES_TYPE && tone <= 2u;
    *readable = 1u;
    *value = enabled && active && port->prores_captured ?
        (port->prores_grade & 3u) : FX_Z63_PRO_RES_GRADE_HQ;
    /* camera.video.controls keeps the read-only row; grade changes use the
     * owned z63.prores/v2 API and its module state machine. */
    (void)movie;
    *writable = 0u;
    return 1;
}

/* The table words are 64-bit; a narrower return never matches a stock row. */
_Static_assert(sizeof(fx_z63_prores_stock_rate_word(0u, 0u)) == sizeof(uint64_t),
               "ProRes rate table words are 64-bit");

static uint64_t prores_rate_word(uint32_t row, uint32_t word) {
#if defined(__aarch64__)
    return fx_z63_prores_stock_rate_word(row, word);
#else
    FX_WEAK_DECL(uint64_t, fx_test_z63_prores_rate_word, (uint32_t, uint32_t));
    return FX_WEAK_HOOK_PRESENT(fx_test_z63_prores_rate_word) ?
        fx_test_z63_prores_rate_word(row, word) : 0u;
#endif
}

uint64_t fx_z63_prores_row_bps(const volatile uint64_t *row, uint64_t stock_bps) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !row || !stock_bps || !fx_z63_item51_master(&port->item51))
        return stock_bps;
    uint64_t bps = stock_bps;
    FxZ63ProResPolicySet policy;
    uint32_t file_type = 0u, tone = 0u;
    if (fx_z63_prores_hook_load(port, &policy) &&
        port->prores_writer_active &&
        fx_z63_prores_writer_route_available(port) &&
        prores_get(FX_Z63_PRO_RES_FILE_TYPE_KEY, &file_type) &&
        file_type == policy.file_type_prores &&
        prores_get(FX_Z63_PRO_RES_TONE_KEY, &tone) && tone <= policy.tone_max) {
        uint32_t grade = port->prores_grade & 3u;
        if (grade >= FX_Z63_PRO_RES_GRADE_422 &&
            grade < policy.grade_count && grade < FX_Z63_PRO_RES_GRADE_COUNT &&
            policy.rate_den && policy.rate_unit) {
            uint32_t hit = 0u;
            for (uint32_t k = 0u; k < policy.rate_rows; ++k) {
                if (prores_rate_word(k, 0u) == row[0] &&
                    prores_rate_word(k, 1u) == row[1] &&
                    prores_rate_word(k, 2u) == stock_bps) {
                    hit = 1u;
                    break;
                }
            }
            if (hit) {
                uint64_t num = policy.rate_num[grade];
                uint64_t den = policy.rate_den;
                if (num) {
                    uint64_t scaled = ((stock_bps * num +
                        (uint64_t)policy.rate_round * den) /
                        (den * (uint64_t)policy.rate_unit)) *
                        (uint64_t)policy.rate_unit;
                    if (scaled)
                        bps = scaled;
                }
            }
        }
    }
    uint64_t open_num = 0u, open_den = 0u;
    if (fx_z63_opengate_prores_row(row, &open_num, &open_den) && open_den) {
        uint64_t scaled_open = bps / open_den * open_num +
            (bps % open_den) * open_num / open_den;
        if (scaled_open)
            bps = scaled_open;
    }
    return bps;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int prores_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
#if FX_Z63_PRO_RES_WRITER
        fx_z63_prores_writer_probe(port);
#else
        (void)port;
#endif
        return 0;
    }
    fx_z63_prores_master_off(port);
    if (op == Z63_GATE_OP_RESET) {
        port->prores_grade = 0u;
        port->prores_captured = 0u;
        port->prores_pending = 0u;
        atomic_store_explicit(&port->prores_deferred, 0u, memory_order_release);
        fx_z63_prores_hook_reset(port);
    }
    return 0;
}

Z63_GATE_REGISTER_FEATURE(prores_ctrl, {
    .id_code = Z63_FEATURE_PRO_RES_CTRL,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = prores_gate_ctrl,
});
