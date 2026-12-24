/* Services for the rewritten video features (../rewrite), and their periodic part. The features want their calls one
 * at a time; services run on the module workers, the tick on the settings worker. */
#include "services.h"
#include "../rewrite_port.h"
#include "../recording_state.h"
#include "port_video_rates.h"
#include "../rewrite/h265_quality/src/h265_quality_port.h"
#include "../rewrite/prores_grades/src/prores_grades_writer.h"
#include "../rewrite/log_view_assist/src/log_view_assist.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

_Static_assert(H265_RATE_VERSION == RWHQ_VERSION && sizeof H265_RATE_NAME == sizeof RWHQ_BINDING, "H.265 service");
_Static_assert(sizeof(RwprPolicyRecord) == PRORES_GRADE_POLICY_BYTES && sizeof(RwhqStatus) <= FX_SERVICE_BYTES, "messages");

static _Atomic uint32_t busy;
static int enter(void) { return !atomic_exchange_explicit(&busy, 1u, memory_order_acquire); }
static void leave(void) { atomic_store_explicit(&busy, 0u, memory_order_release); }

/* A closed binding is noted first and given back under the lock: now, or at a later tick when the lock is taken or
 * a recording still uses the setting. */
static _Atomic uint64_t rate_closing;
static _Atomic uint32_t grade_closing;
static uint32_t grade_reason;

static void finish_closing(void)
{
    uint64_t lease = atomic_load_explicit(&rate_closing, memory_order_acquire);
    if (lease && rwhq_detach(lease) != FX_BUSY)
        (void)atomic_compare_exchange_strong(&rate_closing, &lease, 0u);
    if (atomic_load_explicit(&grade_closing, memory_order_acquire) && rwpr_writer_disable() != FX_BUSY) {
        atomic_store_explicit(&grade_closing, 0u, memory_order_release);
        grade_reason = 0u;
    }
}
static void try_closing(void) { if (enter()) { finish_closing(); leave(); } }

/* ---- camera.video.quality ---- */

static FxResult rate(uint32_t op, FxPlatformOwner *owner, uint64_t token, const FxServiceRequest *q, FxServiceReply *a)
{
    static _Atomic uint64_t user;
    (void)owner;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        uint64_t mine = token;
        if (atomic_compare_exchange_strong(&user, &mine, 0u)) {
            atomic_store_explicit(&rate_closing, token, memory_order_release);
            try_closing();
        }
        return FX_OK;
    }
    if (!enter()) return FX_BUSY;
    FxResult result;
    finish_closing();
    if (op == FX_RESOURCE_ATTACH) {
        result = atomic_load(&user) == token ? FX_OK : rwhq_attach(token);
        if (result == FX_OK) atomic_store(&user, token);
    } else {
        RwhqStatus status;
        result = q->bytes > FX_SERVICE_BYTES ? FX_ARGUMENT
                                             : rwhq_call(token, (uint32_t)q->arg[2], q->data, q->bytes, &status);
        if (q->bytes <= FX_SERVICE_BYTES) { memcpy(a->data, &status, sizeof status); a->bytes = (uint32_t)sizeof status; }
    }
    leave();
    return result;
}
const FxZ63ModuleService fx_z63_h265_rate_service = {.shared = rate};

/* ---- camera.video.prores ---- */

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
    const ProresGradeStatus status = {.grade = state.grade, .ready = state.ready, .active = state.active,
        .reason = grade_reason, .recording = fx_z63_recording_phase(), .recordings = fx_z63_recording_session()};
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

/* ---- from the settings worker, about 30 times a second ---- */

void fx_z63_rewrite_tick(void)
{
    static uint32_t turn, lut_shown;
    if (++turn % 3u) return;
    if (enter()) {
        finish_closing();
        /* Gives the encoder's own word its stock value back once a recording is over. */
        if (!fx_z63_recording_session()) (void)rwpr_writer_state();
        leave();
    }
    /* On whenever recordings use S-Log3 or Log3G10: the user has picked the curve, and the camera's own View Assist
     * switch decides the rest. While the user LUT is on the screen there is nothing to compare. */
    rwva_enable(true);
    if (fx_z63_rewrite_user_lut_shown()) { lut_shown = 1u; return; }
    if (lut_shown) { lut_shown = 0u; rwva_invalidate(); }
    rwva_tick();
}

/* The workers have stopped. The camera may go on with this memory after a cancelled power-off, so everything goes
 * back that stock code would still find. */
void fx_z63_rewrite_shutdown(void)
{
    rwhq_shutdown();
    (void)rwpr_writer_disable();
    rwva_shutdown();
}
