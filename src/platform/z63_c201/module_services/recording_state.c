#include "recording_state.h"
#include "camera_events.h"
#include <stdatomic.h>

#define PHASE_MASK UINT32_C(3)
#define OPEN_SHIFT 2u
#define ID_SHIFT   4u
#define ID_MASK    (UINT32_MAX >> ID_SHIFT)

/* The create gate samples this word before the stock wait; decode it only here. */
_Atomic uint32_t s_state __asm__("fx_z63_recording_word");
_Atomic uint32_t fx_z63_event_users;
static _Atomic uint32_t s_last_id;
/* Only the single recorder dispatcher touches this ticket. Early rejections
 * can reach the reply site without having visited the start gate. */
static uint32_t s_task_session;

FxZ63RecordingSnapshot fx_z63_recording_snapshot(void)
{
    const uint32_t now = atomic_load_explicit(&s_state, memory_order_acquire);
    return (FxZ63RecordingSnapshot){now >> ID_SHIFT, now & PHASE_MASK};
}

uint32_t fx_z63_recording_session(void)
{
    return fx_z63_recording_snapshot().session;
}

uint32_t fx_z63_recording_open_session(uint32_t ticket)
{
    const uint32_t session = ticket >> ID_SHIFT;
    const uint32_t phase = ticket & PHASE_MASK;
    return phase == FX_Z63_RECORDING_PREPARE || phase == FX_Z63_RECORDING_ACTIVE ? session : 0u;
}

void fx_z63_recording_created(uint32_t ticket)
{
    const uint32_t session = ticket >> ID_SHIFT;
    if (session && session == fx_z63_recording_session())
        FX_Z63_NOTIFY(FX_Z63_EV_FILE_CREATE, session, 0u, 0u);
}

uint32_t fx_z63_recording_phase(void)
{
    return fx_z63_recording_snapshot().phase;
}

/* Isolated recorder fixtures do not link the audio service. The full Port
 * always requires the real implementation. */
#ifdef FX_CARD_PORT_ATTACH
extern void fx_nf_session_begin(uint32_t session);
#else
__attribute__((weak)) void fx_nf_session_begin(uint32_t session) { (void)session; }
#endif

uint32_t fx_z63_recording_begin(void)
{
    /* Stock rejects duplicate starts before this gate. A genuine new start
     * supersedes a take whose final notification was lost. */
    uint32_t id;
    do id = (atomic_fetch_add_explicit(&s_last_id, 1u, memory_order_relaxed) + 1u) & ID_MASK;
    while (!(id & UINT32_C(0x7fff)));
    fx_nf_session_begin(id); /* Rotate before publishing PREPARE. */
    atomic_store_explicit(&s_state, (id << ID_SHIFT) | FX_Z63_RECORDING_PREPARE, memory_order_release);
    s_task_session = id;
    FX_Z63_NOTIFY(FX_Z63_EV_PREPARE, id, 0u, 0u);
    return id;
}

static void transition(uint32_t id, uint32_t from, uint32_t to)
{
    if (!id || id > ID_MASK) return;
    uint32_t expected = (id << ID_SHIFT) | from;
    const uint32_t next = to ? (id << ID_SHIFT) | to : 0u;
    if (atomic_compare_exchange_strong_explicit(&s_state, &expected, next,
                                                 memory_order_acq_rel, memory_order_relaxed))
        FX_Z63_NOTIFY(to ? FX_Z63_EV_ACTIVE : from == FX_Z63_RECORDING_PREPARE ? FX_Z63_EV_REJECT : FX_Z63_EV_IDLE,
                      id, from >> OPEN_SHIFT, to);
}

void fx_z63_recording_opened(uint32_t session, uint32_t writer)
{
    /* A second writer can still be taking its preset. Only accumulate
     * completions for the same PREPARE, even if the stock wait was long. */
    if (!session || (writer != 1u && writer != 2u)) return;
    uint32_t now = atomic_load_explicit(&s_state, memory_order_acquire);
    while ((now >> ID_SHIFT) == session && (now & PHASE_MASK) == FX_Z63_RECORDING_PREPARE) {
        const uint32_t next = now | (writer << OPEN_SHIFT);
        if (next == now) return;
        if (atomic_compare_exchange_strong_explicit(&s_state, &now, next,
                                                     memory_order_acq_rel, memory_order_acquire)) {
            FX_Z63_NOTIFY(FX_Z63_EV_WRITER_OPEN, session, writer, (next >> OPEN_SHIFT) & 3u);
            return;
        }
    }
}

void fx_z63_recording_resolve(uint32_t session, uint32_t normal, uint32_t dispatched, uint32_t writers)
{
    /* The task joins its writers before this point. The setup notification
     * alone is also sent on codec preflight failure. The rejection arm skips
     * both encoders and queues cleanup, without requiring a later stop. */
    if (normal != 1u) return;
    /* Stock dispatches H.26x (1), ProRes/RAW (2), or both (3). */
    if (dispatched == 1u && writers >= 1u && writers <= 3u)
        transition(session, FX_Z63_RECORDING_PREPARE | (writers << OPEN_SHIFT), FX_Z63_RECORDING_ACTIVE);
    else if (!dispatched)
        transition(session, FX_Z63_RECORDING_PREPARE, FX_Z63_RECORDING_IDLE);
}

void fx_z63_recording_task_reply(uint32_t normal, uint32_t dispatched, uint32_t writers)
{
    const uint32_t session = s_task_session;
    s_task_session = 0u;
    fx_z63_recording_resolve(session, normal, dispatched, writers);
}

static uint32_t drain(int aborting)
{
    uint32_t now = atomic_load_explicit(&s_state, memory_order_acquire);
    const uint32_t id = now >> ID_SHIFT;
    const uint32_t next = (id << ID_SHIFT) | FX_Z63_RECORDING_FINISHING;
    while (id && (now >> ID_SHIFT) == id) {
        if (atomic_compare_exchange_strong_explicit(&s_state, &now, next,
                                                    memory_order_acq_rel, memory_order_acquire)) {
            if (now != next)
                FX_Z63_NOTIFY(aborting ? FX_Z63_EV_ABORT : FX_Z63_EV_DRAIN, id, now & PHASE_MASK,
                              FX_Z63_RECORDING_FINISHING);
            /* Only an abort with no file can finish at the early drain. */
            if (aborting && now != ((id << ID_SHIFT) | FX_Z63_RECORDING_PREPARE)) return 0u;
            return id;
        }
    }
    return 0u;
}

uint32_t fx_z63_recording_stopping(void) { return drain(0); }
uint32_t fx_z63_recording_aborting(void) { return drain(1); }

void fx_z63_recording_finish(uint32_t session)
{
    transition(session, FX_Z63_RECORDING_FINISHING, FX_Z63_RECORDING_IDLE);
}

void fx_z63_recording_stopped(void)
{
    fx_z63_recording_finish(fx_z63_recording_stopping());
}
