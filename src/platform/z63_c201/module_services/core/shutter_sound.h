/* camera.photo.wav_shutter v2 (port_wav_shutter.h), the part that is the same on every camera: the module's sound,
 * the play modes and what is played by now.
 *
 * A Port adds the binding and two places in its firmware: where the shutter asks for its sound, and where samples go
 * to the sound output. A sound that was asked for arms the next output, which then gets other samples. */
#ifndef FENESTRA_SHUTTER_SOUND_H
#define FENESTRA_SHUTTER_SOUND_H
#include "fenestra_platform.h"
#include "port_wav_shutter.h"
#include <stdatomic.h>

enum { FX_SHUTTER_BYTES = 288000u,            /* the longest sound: 1.5 s of 48 kHz, 16 bit, stereo */
       FX_SHUTTER_SILENT_TAIL = 19200u,       /* 100 ms zero tail: >= 2x observed max stock clip (9600 B) */
       FX_SHUTTER_CAP = FX_SHUTTER_BYTES + FX_SHUTTER_SILENT_TAIL };
extern _Atomic uint32_t fx_shutter_split_single; /* 1 while WAVS_AT_ONCE is active (slow/Bulb single-shot) */
/* The camera's shutter sound may come in two pieces (opening and closing) or as a whole. */
enum { FX_SHUTTER_FIRST = 1u, FX_SHUTTER_SECOND = 2u, FX_SHUTTER_WHOLE = 3u };

FxResult fx_shutter_sound_call(FxPlatformOwner *owner, uint32_t op, const FxServiceRequest *q, FxServiceReply *a);
void fx_shutter_sound_stop(void);
void fx_shutter_sound_clear_active(void); /* clears s.on and fx_shutter_split_single only, without unhooking native menu */
/* The shutter asks for its sound. new_frame: the next frame of a burst does, which ends a sound that still plays. */
void fx_shutter_sound_asked(uint32_t piece, int new_frame);
/* Samples go to the output now. 1: play *samples instead. *bytes is the length of the camera's sound; when it was
 * changed, that much is to be played (a multiple of 8). 0: not a shutter sound, leave everything. */
int fx_shutter_sound_output(const uint8_t **samples, uint64_t *bytes);

/* From the Port. */
uint32_t fx_shutter_sound_place(void);        /* WAVS_READY or why the places cannot be used */
uint8_t *fx_shutter_sound_memory(uint32_t bytes);     /* once; for the sound DMA, 64 byte aligned, never freed; or 0 */
void fx_shutter_sound_sync(const void *samples, uint32_t bytes);     /* the DMA sees what was written */
uint64_t fx_shutter_sound_ticks(void);        /* a clock that only goes forward ... */
uint64_t fx_shutter_sound_tick_rate(void);    /* ... and its ticks per second */
void fx_shutter_sound_cut(void);              /* stop the sound that plays */
int fx_shutter_sound_native_set_list(const WavsNativeList *list);
void fx_shutter_sound_native_poll(WavsNativeEvent *out);
void fx_shutter_sound_native_unhook(void);
void fx_shutter_sound_preview(void);
#endif
