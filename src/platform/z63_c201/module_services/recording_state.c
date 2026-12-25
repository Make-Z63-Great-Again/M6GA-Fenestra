#include "recording_state.h"
#include <stdatomic.h>

#define PHASE_MASK UINT32_C(3)
#define ID_SHIFT   3u
#define ID_MASK    UINT32_C(0x1fffffff)

static _Atomic uint32_t s_state;
static _Atomic uint32_t s_last_id;

uint32_t fx_z63_recording_session(void)
{
    return atomic_load_explicit(&s_state, memory_order_acquire) >> ID_SHIFT;
}

uint32_t fx_z63_recording_phase(void)
{
    return atomic_load_explicit(&s_state, memory_order_acquire) & PHASE_MASK;
}

void fx_z63_recording_begin(void)
{
    uint32_t id;
    do id = (atomic_fetch_add_explicit(&s_last_id, 1u, memory_order_relaxed) + 1u) & ID_MASK;
    while (!(id & UINT32_C(0x7fff)));
    atomic_store_explicit(&s_state, (id << ID_SHIFT) | FX_Z63_RECORDING_PREPARE, memory_order_release);
}

void fx_z63_recording_stopping(void)
{
    uint32_t now = atomic_load_explicit(&s_state, memory_order_acquire);
    while (now && !atomic_compare_exchange_weak_explicit(&s_state, &now,
               (now & ~PHASE_MASK) | FX_Z63_RECORDING_FINISHING,
               memory_order_acq_rel, memory_order_acquire)) {}
}

void fx_z63_recording_stopped(void)
{
    atomic_store_explicit(&s_state, 0u, memory_order_release);
}
