#ifndef FX_Z63_MS_RECORDING_STATE_H
#define FX_Z63_MS_RECORDING_STATE_H

#include <stdint.h>

typedef enum FxZ63RecordingPhase {
    FX_Z63_RECORDING_IDLE = 0,
    FX_Z63_RECORDING_PREPARE = 1,
    FX_Z63_RECORDING_ACTIVE = 2,
    FX_Z63_RECORDING_FINISHING = 3,
} FxZ63RecordingPhase;

typedef struct FxZ63RecordingSnapshot {
    uint32_t session, phase;
} FxZ63RecordingSnapshot;

/* Read both fields from one generation. PREPARE includes encoder setup. */
FxZ63RecordingSnapshot fx_z63_recording_snapshot(void);
uint32_t fx_z63_recording_session(void);
uint32_t fx_z63_recording_phase(void);
/* A nonzero take can consume its preset even before its first file opens. */
static inline uint32_t fx_z63_recording_preset_session(void)
{
    const FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    return take.phase == FX_Z63_RECORDING_PREPARE || take.phase == FX_Z63_RECORDING_ACTIVE ? take.session : 0u;
}

/* Only the recorder task begins/resolves a take. File tasks carry the ID
 * sampled before waiting for their own open completion. */
uint32_t fx_z63_recording_begin(void);
void fx_z63_recording_opened(uint32_t session, uint32_t writer);
void fx_z63_recording_created(uint32_t ticket);
/* Only PREPARE and ACTIVE tickets can supply an open to their own take. */
uint32_t fx_z63_recording_open_session(uint32_t ticket);
void fx_z63_recording_resolve(uint32_t session, uint32_t normal, uint32_t dispatched, uint32_t writers);
void fx_z63_recording_task_reply(uint32_t normal, uint32_t dispatched, uint32_t writers);
/* Carry the returned ticket across the stock call, even when it is zero. */
uint32_t fx_z63_recording_stopping(void);
uint32_t fx_z63_recording_aborting(void);
void fx_z63_recording_finish(uint32_t session);
/* Synchronous stop only. Never use this after a wait. */
void fx_z63_recording_stopped(void);

#endif
