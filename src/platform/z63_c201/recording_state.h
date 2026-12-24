#ifndef FX_Z63_RECORDING_STATE_H
#define FX_Z63_RECORDING_STATE_H

#include <stdint.h>

/* One source for "is a video being recorded, and how far is it".
 *
 * The movie request word 0xA03D857E0 stays 0 when the button starts the
 * recording, and an open movie file comes too late for code that has to act
 * before the encoder is set up. So the state follows the recorder task itself
 * (0x40755A54), which starts and ends every H.264, H.265, ProRes and RAW
 * recording: PREPARE begins at the first call after it marks the recording as
 * started (0x407565AC), long before the encoder setup at 0x40757D14, and the
 * end is its one stop call (0x40756924), also taken when a start fails. */
typedef enum FxZ63RecordingPhase {
    FX_Z63_RECORDING_IDLE = 0,
    FX_Z63_RECORDING_PREPARE = 1,   /* marked as started, no movie file yet */
    FX_Z63_RECORDING_ACTIVE = 2,    /* a movie file is open for writing */
    FX_Z63_RECORDING_FINISHING = 3, /* stop asked for, or files still open */
} FxZ63RecordingPhase;

/* Both are one atomic load: no lock, no wait, safe in any stock task. */
uint32_t fx_z63_recording_session(void); /* 0 = idle, else fixed for the whole recording */
uint32_t fx_z63_recording_phase(void);

/* Events. */
void fx_z63_recording_begin(void);       /* recorder task marked a recording as started */
void fx_z63_recording_stopping(void);    /* before the stock stop */
void fx_z63_recording_stopped(void);     /* after it: encoder and writer are done */
void fx_z63_recording_files_changed(void); /* a file was opened or closed; also from the worker */

#endif
