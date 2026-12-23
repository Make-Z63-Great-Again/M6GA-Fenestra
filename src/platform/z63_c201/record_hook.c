/* C2.01 end-of-recording hook and the camera.video.record_session binding.
 *
 * The hook runs the stock release of a recording and then tells the ProRes
 * writer and the movie trace that the recording is over. The binding used to
 * carry the 3:2 recording policy, which is gone from this Port; it stays so
 * that plugins built against it still attach.
 */
#include "record_session.h"
#include "port.h"
#include "item51.h"
#include "fenestra_memory.h"
#include "fenestra_z63_sdk.h"
#include "fenestra_weak.h"

/* Present only in the ProRes-enabled Port build. */
FX_WEAK_DECL(void, fx_z63_prores_stop_drained, (FxZ63PortState *, uint32_t));

extern uint64_t fx_z63_record_stock_release(void);

#ifdef FX_Z63_RECORD_HOST
extern uintptr_t fx_z63_record_host_movie;
#define REC_MOVIE_STATE fx_z63_record_host_movie
#else
#define REC_MOVIE_STATE UINT64_C(0xa03d857e0)
#endif

static uint32_t rec_revision(FxZ63PortState *port) {
    _Atomic uint32_t *slot = &port->record_hook.revision;
    uint32_t revision = atomic_load_explicit(slot, memory_order_acquire);
    if (!revision) {
        uint32_t expected = 0u;
        (void)atomic_compare_exchange_strong_explicit(
            slot, &expected, 1u, memory_order_acq_rel, memory_order_acquire);
        revision = atomic_load_explicit(slot, memory_order_acquire);
    }
    return revision;
}

int fx_z63_record_active(void) {
    FxZ63RecordSession *s = fx_z63_record_session_state();
    return s && atomic_load_explicit(&s->phase, memory_order_acquire) == FX_Z63_RECORD_ACTIVE;
}

FxZ63RecordSession *fx_z63_record_session_state(void) {
    FxZ63PortState *port = fx_z63_port_state();
    return port ? &port->record : 0;
}

void fx_z63_record_session_init(FxZ63RecordSession *s) {
    if (s) memset(s, 0, sizeof(*s));
}

static int rec_lock_take(FxZ63PortState *port) {
    uint32_t spins = 0u;
    while (atomic_exchange_explicit(&port->video_lock, 1u, memory_order_acquire)) {
        if (++spins >= 200000u) return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield");
#endif
    }
    return 1;
}

uint64_t fx_z63_record_release(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7) {
    (void)a0; (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    uint64_t result = fx_z63_record_stock_release();
    FxZ63PortState *port = fx_z63_port_state();
    if (FX_WEAK_HOOK_PRESENT(fx_z63_prores_stop_drained))
        fx_z63_prores_stop_drained(
            port, *(const volatile uint32_t *)(uintptr_t)REC_MOVIE_STATE);
    if (!port || !rec_lock_take(port)) return result;
    if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_IDLE)
        fx_z63_movie_record_stopped(port);
    atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
    return result;
}

static void rec_status(FxZ63PortState *port, FxServiceReply *a) {
    FxZ63RecordSession *s = &port->record;
    const uint32_t phase = atomic_load_explicit(&s->phase, memory_order_acquire);
    const Z63RecordStatus status = {
        .phase = phase,
        .cfg_lo = s->cfg_lo,
        .cfg_hi = s->cfg_hi,
        .revision = rec_revision(port),
        .bound = atomic_load_explicit(&s->bound, memory_order_acquire),
        .active = phase != FX_Z63_RECORD_IDLE,
    };
    memcpy(a->data, &status, sizeof(status));
    a->bytes = sizeof(status);
}

FxResult fx_z63_record_resource(uint32_t resource_op, FxPlatformOwner *owner, uint64_t token,
                                uint64_t *cookie, const FxServiceRequest *q, FxServiceReply *a) {
    if (!owner || !cookie) return FX_ARGUMENT;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_STATE;
    if (resource_op == FX_RESOURCE_ATTACH) {
        if (!token || !(owner->capabilities & FX_SDK_BINDING)) return FX_CAPABILITY;
        if (*cookie) return FX_BUSY;
        *cookie = token;
        return FX_OK;
    }
    if (resource_op == FX_RESOURCE_DETACH || resource_op == FX_RESOURCE_PANIC) {
        if (*cookie != token) return FX_STALE;
        if (resource_op == FX_RESOURCE_DETACH) *cookie = 0u;
        return FX_OK;
    }
    if (resource_op != FX_RESOURCE_CALL) return FX_ARGUMENT;
    if (*cookie != token) return FX_STALE;
    if (!q || !a || q->arg[3]) return FX_ARGUMENT;
    if (q->arg[2] > UINT64_C(0xffffffff)) return FX_ARGUMENT;
    const uint32_t op = (uint32_t)q->arg[2];
    if (op == FX_Z63_RECORD_POLICY) {
        /* Taken and dropped: no field of the policy is read any more. */
        FxZ63RecordPolicySet policy;
        if (q->bytes != (uint32_t)sizeof(policy)) return FX_ARGUMENT;
        memcpy(&policy, q->data, sizeof(policy));
        uint32_t revision = rec_revision(port);
        if (policy.expected_revision != revision) return FX_STALE;
        if (revision != UINT32_MAX) ++revision;
        atomic_store_explicit(&port->record_hook.revision, revision, memory_order_release);
        a->value[0] = revision;
        return FX_OK;
    }
    if (q->bytes) return FX_ARGUMENT;
    if (op == FX_Z63_RECORD_BEGIN) return FX_CAPABILITY;
    if (op != FX_Z63_RECORD_STATUS && op != FX_Z63_RECORD_STOP) return FX_ARGUMENT;
    rec_status(port, a);
    return FX_OK;
}

#include "sdk_services/z63_gate_ops.h"
#include "../../../core/extension_gate/z63_feature_catalog.h"

static int paired_hdr_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ROLLBACK) {
        if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_ARMED)
            atomic_store_explicit(&port->record.phase, FX_Z63_RECORD_IDLE, memory_order_release);
        atomic_store_explicit(&port->record.bound, 0u, memory_order_release);
    } else if (op == Z63_GATE_OP_RESET) {
        port->record.cfg_lo = 0u;
        port->record.cfg_hi = 0u;
    } else if (op == Z63_GATE_OP_IS_ENABLED) {
        return port && atomic_load_explicit(&port->record.bound, memory_order_acquire) != 0u;
    }
    return 0;
}

Z63_GATE_REGISTER_FEATURE(paired_hdr, {
    .id_code = Z63_FEATURE_PAIRED_HDR,
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET | Z63_GATE_HAS_IS_ENABLED,
    .control = paired_hdr_gate_ctrl,
});
