/* camera.video.quality v2 and camera.video.prores v1 on Z6III C2.01. */
#include "services.h"
#include "rewrite_port.h"
#include "recording_state.h"
#include "port_video_rates.h"
#include "h265_quality_port.h"
#include "prores_grades_port.h"
#include "prores_grades_writer.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

_Static_assert(H265_RATE_VERSION == RWHQ_VERSION && sizeof H265_RATE_NAME == sizeof RWHQ_BINDING, "H.265 service");
_Static_assert(sizeof(RwprPolicyRecord) == PRORES_GRADE_POLICY_BYTES && sizeof(RwhqStatus) <= FX_SERVICE_BYTES, "messages");

_Static_assert(sizeof(RwhqCopies) <= FX_SERVICE_BYTES, "rate history reply");
static _Atomic uint32_t busy;
static int enter(void) { return !atomic_exchange_explicit(&busy, 1u, memory_order_acquire); }
static void leave(void) { atomic_store_explicit(&busy, 0u, memory_order_release); }

static _Atomic uint64_t rate_user, rate_closing;
static _Atomic uint32_t rate_revoke;
static _Atomic uint32_t grade_closing;
static uint32_t grade_reason;

/* A detached selection can outlive its take until the next idle service tick. */
int rwpr_port_can_start(void)
{
    return fx_z63_recording_preset_session() && !atomic_load_explicit(&grade_closing, memory_order_acquire) &&
           fx_z63_service_master_allowed();
}

static void finish_closing(void)
{
    /* Stop-all can interrupt ATTACH. Revoke under the service lock even
     * when the old module never gets a chance to close its binding. */
    if (atomic_exchange_explicit(&rate_revoke, 0u, memory_order_acq_rel)) {
        const uint64_t old = atomic_exchange(&rate_user, 0u);
        if (old) atomic_store(&rate_closing, old);
    }
    uint64_t lease = atomic_load_explicit(&rate_closing, memory_order_acquire);
    if (lease && rwhq_detach(lease) != FX_BUSY)
        (void)atomic_compare_exchange_strong(&rate_closing, &lease, 0u);
    if (atomic_load_explicit(&grade_closing, memory_order_acquire) && rwpr_writer_disable() != FX_BUSY) {
        atomic_store_explicit(&grade_closing, 0u, memory_order_release);
        grade_reason = 0u;
    }
}
static void try_closing(void) { if (enter()) { finish_closing(); leave(); } }

static FxResult rate(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        uint64_t mine = token;
        if (atomic_compare_exchange_strong(&rate_user, &mine, 0u)) {
            atomic_store_explicit(&rate_closing, token, memory_order_release);
            try_closing();
        }
        return FX_OK;
    }
    if (!enter()) return FX_BUSY;
    FxResult result;
    finish_closing();
    if (op == FX_RESOURCE_ATTACH) {
        result = atomic_load(&rate_user) == token ? FX_OK : rwhq_attach(token);
        if (result == FX_OK) atomic_store(&rate_user, token);
    } else if (q->arg[2] == RWHQ_OP_COPIES) {
        uint32_t after;
        RwhqCopies recent;
        result = FX_ARGUMENT;
        a->bytes = 0u;
        if (q->bytes == sizeof after) {
            memcpy(&after, q->data, sizeof after);
            result = rwhq_copies(token, after, &recent);
            if (result == FX_OK) {
                memcpy(a->data, &recent, sizeof recent);
                a->bytes = sizeof recent;
                a->value[2] = rwhq_copy_contention();
            }
        }
    } else {
        RwhqStatus status;
        a->value[0] = a->value[1] = 0u;
        result = q->bytes > FX_SERVICE_BYTES ? FX_ARGUMENT
                                             : rwhq_call(token, (uint32_t)q->arg[2], q->data, q->bytes, &status);
        if (q->bytes <= FX_SERVICE_BYTES) {
            memcpy(a->data, &status, sizeof status);
            a->bytes = (uint32_t)sizeof status;
            if (result == FX_OK && q->arg[2] == RWHQ_OP_STATUS && status.available) {
                a->value[0] = RWHQ_COPIES_VERSION;
                a->value[1] = rwhq_copy_count();
            }
        }
    }
    leave();
    return result;
}
const FxZ63ModuleService fx_z63_h265_rate_service = {.shared = rate};

static FxResult grade_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    FxResult result = FX_OK;
    ProresGradeSet set;
    RwprPolicyRecord policy;
    if (op > PRORES_GRADE_SET || q->bytes != (op == PRORES_GRADE_SET ? sizeof set : 0u)) return FX_ARGUMENT;
    if (!enter()) return FX_BUSY;
    finish_closing();
    if (op == PRORES_GRADE_SET) {
        memcpy(&set, q->data, sizeof set);
        memcpy(&policy, set.policy, sizeof policy);
        result = set.reserved ? FX_ARGUMENT : atomic_load(&grade_closing) ? FX_BUSY : rwpr_writer_enable(&policy, set.grade);
        if (result != FX_BUSY && result != FX_ARGUMENT) grade_reason = (uint32_t)result;
    }
    const RwprWriterState state = rwpr_writer_state();
    if (state.ready && result == FX_OK) grade_reason = 0u;
    if (!state.ready && !grade_reason) grade_reason = (uint32_t)rwpr_writer_precheck();
    const FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    const ProresGradeStatus status = {
        .grade = state.grade, .ready = state.ready, .active = state.active,
        .reason = grade_reason, .recording = take.phase, .recordings = take.session
    };
    memcpy(a->data, &status, sizeof status);
    a->bytes = (uint32_t)sizeof status;
    leave();
    return result;
}
static void grade_stop(void)
{
    atomic_store_explicit(&grade_closing, 1u, memory_order_release);
    try_closing();
}
const FxZ63ModuleService fx_z63_prores_grade_service = {.call = grade_call, .stop = grade_stop};

void fx_z63_rewrite_tick(void)
{
    static uint32_t turn;
    if (++turn % 3u) return;
    if (enter()) {
        finish_closing();
        rwhq_recheck();
        (void)rwpr_writer_state();
        leave();
    }
}

void fx_z63_rewrite_shutdown(void)
{
    rwhq_shutdown();
    atomic_store_explicit(&rate_revoke, 1u, memory_order_release);
    grade_stop();
}

void fx_z63_rewrite_resume(void)
{
    rwhq_resume();
    try_closing();
}
