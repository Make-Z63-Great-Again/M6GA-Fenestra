/* camera.audio.record v1 on the Z6III C2.01; the service itself is src/services/record_sound.c.
 *
 * The recorder copies every portion of sound (about 21 ms) into the input buffer of its sound processor, which makes
 * AAC of 16 bit samples or packs 32 bit words to 24 bit PCM. Both copies are calls through a pointer; the Port's gate
 * (gates.S) makes the copy and then calls fx_z63_record_sound before the processor starts. The level display and the
 * headphones are fed earlier and do not change. */
#include "services.h"
#include "firmware.h"
#include "services/record_sound.h"

#define SITE_AAC    UINT64_C(0x402bb9d4)
#define SITE_PCM    UINT64_C(0x40ca083c)
#define SITE_STOCK  UINT32_C(0xd63f0100)     /* blr x8 */
#define AAC_MODE    UINT64_C(0xa02e7f238)    /* for each AAC frame of 1024 samples: 0: 0x1000 bytes, 2 x 16 bit; 1: 0x2000 bytes, 2 x 32 bit (the MP4 proxy) */
#define PCM_MODE    UINT64_C(0xa02fcc108)    /* 0: 32 bit words to 24 bit (recording); 1..3 are other ways */
#define COPY_MAIN   UINT64_C(0x40d082c8)     /* the movie recorder's copy function */
#define COPY_SECOND UINT64_C(0x40d2179c)     /* a second recorder with its own sound file */

uint32_t fx_record_sound_place(void)
{
    const uint32_t a = fw_route(SITE_AAC, SITE_STOCK);
    return a ? a : fw_route(SITE_PCM, SITE_STOCK);
}
uint64_t fx_record_sound_ticks(void) { return fw_ticks(); }
uint64_t fx_record_sound_tick_rate(void) { return fw_rate(); }
void fx_record_sound_sync(void *samples, uint32_t bytes) { fw_flush((uint64_t)(uintptr_t)samples, bytes); }

/* On the recorder's own sound task, once for each portion, after the copy. `back` is the return address. */
void fx_z63_record_sound(uint64_t buffer, uint32_t bytes, uint64_t copy, uint64_t back)
{
    /* the same sound processor also plays movies: only the two recorders' copies are taken */
    if (!fx_record_sound_wanted() || (copy != COPY_MAIN && copy != COPY_SECOND)) return;
    const int pcm = back - 4u == SITE_PCM;
    const uint32_t aac = FW_AT(uint32_t, AAC_MODE);
    const int known = pcm ? FW_AT(uint32_t, PCM_MODE) == 0u : aac < 2u && bytes == 0x1000u << aac;
    if (!known || !bytes || bytes > 0x30000u || !fw_float() || !fw_view(buffer, bytes)) {
        fx_record_sound_refuse();
        return;
    }
    fx_record_sound_portion(&(FxSoundPortion){.samples = (void *)(uintptr_t)buffer, .bytes = bytes,
        .encoder = pcm ? FX_SOUND_PCM : FX_SOUND_AAC, .recorder = copy == COPY_SECOND ? 2u : 1u,
        .sample_bits = pcm || aac ? 32u : 16u, .channels = 2u, .rate_hz = 48000u});
}

const FxZ63ModuleService fx_z63_record_sound_service = {.call = fx_record_sound_call, .stop = fx_record_sound_stop};
