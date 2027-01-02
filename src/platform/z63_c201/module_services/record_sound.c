/* camera.audio.record v1 on Z6III C2.01; core logic in core/record_sound.c. */
#include "services.h"
#include "firmware.h"
#include "ms_addrs.h"
#include "record_sound.h"

uint32_t fx_record_sound_place(void)
{
    const uint32_t a = fw_route(Z63_REC_SND_SITE_AAC, Z63_REC_SND_SITE_STOCK);
    return a ? a : fw_route(Z63_REC_SND_SITE_PCM, Z63_REC_SND_SITE_STOCK);
}
uint64_t fx_record_sound_ticks(void) { return fw_ticks(); }
uint64_t fx_record_sound_tick_rate(void) { return fw_rate(); }
void fx_record_sound_sync(void *samples, uint32_t bytes) { fw_flush((uint64_t)(uintptr_t)samples, bytes); }

void fx_z63_record_sound(uint64_t buffer, uint32_t bytes, uint64_t copy, uint64_t back)
{
    if (!fx_z63_service_master_allowed()) return;
    if (!fx_record_sound_wanted() || (copy != Z63_REC_SND_COPY_MAIN && copy != Z63_REC_SND_COPY_SECOND)) return;
    const int pcm = (back - 4u) == Z63_REC_SND_SITE_PCM;
    const uint32_t aac = FW_AT(uint32_t, Z63_REC_SND_AAC_MODE);
    const int known = pcm ? FW_AT(uint32_t, Z63_REC_SND_PCM_MODE) == 0u : (aac < 2u && bytes == (0x1000u << aac));
    uint32_t bad = known ? 0u : 1u << NF_MODE;
    if (!bytes) bad |= 1u << NF_ZERO;
    if (bytes > 0x30000u) bad |= 1u << NF_OVERSIZE;
    if (!bad && !fw_float()) bad |= 1u << NF_FP;
    if (!bad && !fw_view(buffer, bytes)) bad |= 1u << NF_BUFFER;
    if (bad) {
        fx_nf_reject(bytes, bad);
        return;
    }
    fx_record_sound_portion(&(FxSoundPortion){
        .samples = (void *)(uintptr_t)buffer, .bytes = bytes,
        .encoder = pcm ? FX_SOUND_PCM : FX_SOUND_AAC,
        .recorder = copy == Z63_REC_SND_COPY_SECOND ? 2u : 1u,
        .sample_bits = (pcm || aac) ? 32u : 16u,
        .channels = 2u,
        .rate_hz = 48000u,
    });
}

const FxZ63ModuleService fx_z63_record_sound_service = {.call = fx_record_sound_call, .stop = fx_record_sound_stop};
