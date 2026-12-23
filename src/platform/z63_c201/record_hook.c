/* C2.01 end-of-recording hook. It runs the stock release of a recording and
 * then tells the movie trace that the recording is over.
 */
#include "record_session.h"
#include "port.h"
#include "item51.h"
#include "fenestra_memory.h"

extern uint64_t fx_z63_record_stock_release(void);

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
    if (!port || !rec_lock_take(port)) return result;
    if (atomic_load_explicit(&port->record.phase, memory_order_acquire) == FX_Z63_RECORD_IDLE)
        fx_z63_movie_record_stopped(port);
    atomic_store_explicit(&port->video_lock, 0u, memory_order_release);
    return result;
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
