#ifndef FX_Z63_MS_RECORDING_STATE_H
#define FX_Z63_MS_RECORDING_STATE_H

#include <stdint.h>

typedef enum FxZ63RecordingPhase {
    FX_Z63_RECORDING_IDLE = 0,
    FX_Z63_RECORDING_PREPARE = 1,
    FX_Z63_RECORDING_ACTIVE = 2,
    FX_Z63_RECORDING_FINISHING = 3,
} FxZ63RecordingPhase;

uint32_t fx_z63_recording_session(void);
uint32_t fx_z63_recording_phase(void);

void fx_z63_recording_begin(void);
void fx_z63_recording_stopping(void);
void fx_z63_recording_stopped(void);

#endif
