/* camera.audio.record v1 (port_record_sound.h), the part that is the same on every camera.
 *
 * A Port adds the binding, the places where its recorder hands a portion of sound to the encoder, and the functions
 * below. It calls fx_record_sound_portion() there, once for each portion, before the encoder reads the buffer. */
#ifndef FENESTRA_RECORD_SOUND_H
#define FENESTRA_RECORD_SOUND_H
#include "fenestra_platform.h"
#include "port_record_sound.h"
#include "nf018.h"

enum { FX_SOUND_RECORDERS = 2u, FX_SOUND_AAC = 1u, FX_SOUND_PCM = 2u };
typedef struct {
    void *samples;                           /* interleaved, 4 byte aligned; the task may read and write them */
    uint32_t bytes;
    uint32_t encoder;                        /* FX_SOUND_AAC or FX_SOUND_PCM, for the report */
    uint32_t recorder;                       /* 1..FX_SOUND_RECORDERS: recorders that can run at the same time */
    uint32_t sample_bits;                    /* 16 or 32: size of a sample in memory */
    uint32_t channels, rate_hz;              /* only 2 and 48000 are changed, anything else is refused */
} FxSoundPortion;

/* 1 while a setting is on: the Port need not look at a portion otherwise. */
int fx_record_sound_wanted(void);
/* On the recorder's own task, which must be allowed to use the floating point registers. Does not wait or allocate. */
void fx_record_sound_portion(const FxSoundPortion *portion);
/* The Port cannot describe this portion: it stays as it is, and STATUS says so. */
void fx_record_sound_refuse(void);
void fx_nf_reject(uint32_t bytes, uint32_t mask);
FxResult fx_record_sound_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_record_sound_stop(void);

/* From the Port. */
uint32_t fx_record_sound_place(void);        /* RECORD_READY, _TAKEN or _FAILED */
uint64_t fx_record_sound_ticks(void);        /* a clock that only goes forward ... */
uint64_t fx_record_sound_tick_rate(void);    /* ... and its ticks per second, at least 1000 */
/* Before reading and after writing: the CPU's cache and what DMA or the encoder sees agree. */
void fx_record_sound_sync(void *samples, uint32_t bytes);
#endif
