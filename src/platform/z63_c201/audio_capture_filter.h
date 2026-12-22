#ifndef FENESTRA_Z63_AUDIO_CAPTURE_FILTER_H
#define FENESTRA_Z63_AUDIO_CAPTURE_FILTER_H

#include "fenestra_z63_sdk.h"

/* Catalog id of the plugin switch that also gates this service. */
#define FX_Z63_AUDIO_FILTER_FEATURE "noiseflt"
/* Largest stock capture block: 240 stereo frames of 32-bit words. */
#define FX_Z63_AUDIO_FILTER_BLOCK_BYTES 1920u

FxResult fx_z63_audio_filter_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                      uint64_t *cookie, const FxServiceRequest *request,
                                      FxServiceReply *reply);
/* Called from the capture route with the stock message object, on the stock
 * audio-control task, before either consumer reads the block. */
void fx_z63_audio_filter_block(uint64_t message);

#endif
