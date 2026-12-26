/* "camera.audio.capture_filter" version 1: optional biquad cascade on the
 * 48 kHz stereo capture block, applied before the recorder and audio settings
 * page read it. Coefficients are Q2.30, a0 = 1, in the order b0,b1,b2,a1,a2.
 *
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Matches plugins/recfx/include/port_audio_capture_filter.h wire ABI byte-for-byte.
 * All messages are little endian, without pointers; reserved fields are zero. */
#ifndef PORT_AUDIO_CAPTURE_FILTER_H
#define PORT_AUDIO_CAPTURE_FILTER_H

#include <stdint.h>

#define AUDIO_FILTER_NAME "camera.audio.capture_filter"
#define AUDIO_FILTER_VERSION 1u
#define AUDIO_FILTER_MAX_STAGES 6u

#define RECFX_NOISE_FILTER_STAGES 5u
#define RECFX_NOISE_FILTER_COEFFICIENTS 5u

enum {
    AUDIO_FILTER_STATUS = 0u, /* no data. Reply: AudioFilterStatus */
    AUDIO_FILTER_SET = 1u,    /* AudioFilterSet carrying STATUS revision */
    AUDIO_FILTER_CLEAR = 2u   /* no data. Clears active filter */
};

typedef struct {
    uint32_t revision;
    uint32_t active;
    uint32_t stages;
    uint32_t reserved;
    int32_t coefficients[AUDIO_FILTER_MAX_STAGES][RECFX_NOISE_FILTER_COEFFICIENTS];
} AudioFilterSet;

typedef struct {
    uint32_t revision;
    uint32_t active;
    uint32_t writable;
    uint32_t blocks;
    uint32_t filtered;
    uint32_t refused;
} AudioFilterStatus;

_Static_assert(sizeof(AudioFilterSet) == 136u, "camera.audio.capture_filter set ABI");
_Static_assert(sizeof(AudioFilterStatus) == 24u, "camera.audio.capture_filter status ABI");

#endif
