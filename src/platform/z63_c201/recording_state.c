#include "recording_state.h"
#include "hot_resume.h"
#include "item51.h"

#include <stdatomic.h>

/* id << 3 | ENDED | phase. The id is in the word, so a change meant for one
 * recording can never land on the next: its compare fails. */
#define PHASE_MASK UINT32_C(3)
#define ENDED      UINT32_C(4)
#define ID_SHIFT   3u
#define ID_MASK    UINT32_C(0x1fffffff)

static _Atomic uint32_t s_state;
/* Kept over a cancelled power-off, so the number after it is still a new one. */
static FX_HOT_KEEP _Atomic uint32_t s_last_id;

uint32_t fx_z63_recording_session(void) {
    return atomic_load_explicit(&s_state, memory_order_acquire) >> ID_SHIFT;
}

uint32_t fx_z63_recording_phase(void) {
    return atomic_load_explicit(&s_state, memory_order_acquire) & PHASE_MASK;
}

void fx_z63_recording_begin(void) {
    uint32_t id;
    /* Users may keep only the low 15 bits, and 0 means idle there too. */
    do id = (atomic_fetch_add_explicit(&s_last_id, 1u, memory_order_relaxed) + 1u) & ID_MASK;
    while (!(id & UINT32_C(0x7fff)));
    /* Also replaces a recording whose end was never seen. */
    atomic_store_explicit(&s_state, id << ID_SHIFT | FX_Z63_RECORDING_PREPARE, memory_order_release);
}

static void finishing(uint32_t ended) {
    uint32_t now = atomic_load_explicit(&s_state, memory_order_acquire);
    while (now && !atomic_compare_exchange_weak_explicit(&s_state, &now,
               (now & ~PHASE_MASK) | FX_Z63_RECORDING_FINISHING | ended,
               memory_order_acq_rel, memory_order_acquire)) {}
}

void fx_z63_recording_stopping(void) { finishing(0u); }

void fx_z63_recording_stopped(void) {
    finishing(ENDED);
    fx_z63_recording_files_changed();
}

void fx_z63_recording_files_changed(void) {
    uint32_t now = atomic_load_explicit(&s_state, memory_order_acquire);
    if (!now) return;
    const uint32_t phase = now & PHASE_MASK;
    if (phase != FX_Z63_RECORDING_PREPARE && !(now & ENDED)) return;
    const int open = fx_z63_item51_movie_file_open();
    uint32_t next;
    if (phase == FX_Z63_RECORDING_PREPARE && open)
        next = (now & ~PHASE_MASK) | FX_Z63_RECORDING_ACTIVE;
    else if ((now & ENDED) && !open)
        next = 0u;
    else
        return;
    /* Lost only to a newer event, which has already set the right state. */
    (void)atomic_compare_exchange_strong_explicit(&s_state, &now, next,
                                                  memory_order_acq_rel, memory_order_relaxed);
}
