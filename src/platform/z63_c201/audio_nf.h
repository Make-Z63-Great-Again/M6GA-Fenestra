#ifndef FENESTRA_Z63_AUDIO_NF_H
#define FENESTRA_Z63_AUDIO_NF_H

#include <stdatomic.h>
#include <stdint.h>

#define FX_Z63_NOISEFLT_FEATURE_ID "noiseflt"
#define FX_Z63_AUDIO_NF_STAGES 5
#define FX_Z63_AUDIO_NF_FRAC 30
#define FX_Z63_AUDIO_NF_BLOCK_BYTES 1920u

/* Capture container: 32-bit words per sample, stereo interleaved (upstream
 * AUDIO_PCM_CAPTURE.md 2.3, grade B).  Each 1920 B block = 240 frames. */
#define FX_Z63_AUDIO_NF_SAMPLE_BYTES 4u
#define FX_Z63_AUDIO_NF_CHANNELS 2u

typedef struct {
    int32_t x1, x2, y1, y2;
} FxZ63AudioNfState;

typedef struct {
    FxZ63AudioNfState ch[FX_Z63_AUDIO_NF_CHANNELS][FX_Z63_AUDIO_NF_STAGES];
    _Atomic uint32_t blocks, filtered, skipped_size, skipped_gate;
    _Atomic uint32_t bytes_in, last_index;
} FxZ63AudioNf;

/* Called from the route gate at 0x40C814C8 with x19 = AUCTRL msg object.
 * Returns 1 when the block was filtered in place, 0 otherwise.  Never
 * allocates, never blocks, never touches anything but the PCM block. */
uint32_t fx_z63_audio_nf_gate(uint64_t x19);

/* Test hook: process a raw interleaved block with the fixed coefficients. */
void fx_z63_audio_nf_process(FxZ63AudioNf *nf, int32_t *pcm, uint32_t samples);

#endif
