#ifndef FENESTRA_Z63_SDK_WAV_SHUTTER_H
#define FENESTRA_Z63_SDK_WAV_SHUTTER_H
#include "../../../../include/fenestra_z63_sdk.h"
#include "fenestra_native_menu.h"
#include "../port.h"
#define FX_Z63_SOUND_PAGE 0x2efu
#define FX_Z63_SOUND_STOCK_ROWS 6u
#define FX_Z63_SOUND_ROWS 7u
typedef struct {
    const uint8_t *pcm;size_t pcm_bytes;uint32_t sample_rate_hz,frame_count,duration_ms_floor;
    uint16_t channels,bytes_per_frame;
} FxZ63WavPcmView;
typedef int (*FxZ63WavShutterSink)(const FxZ63WavPcmView *,uint32_t);
FxResult z63_svc_wav_call(FxZ63PortState *,FxPlatformOwner *,const FxServiceRequest *,FxServiceReply *);
void z63_svc_wav_detach(FxZ63PortState *);
int fx_z63_wav_shutter_allowed(const FxZ63PortState *);
uint32_t fx_z63_wav_shutter_selected_port(const FxZ63PortState *);
int fx_z63_wav_shutter_request(FxZ63PortState *,uint32_t);
void fx_z63_wav_shutter_port_reset(FxZ63PortState *);
void fx_z63_wav_shutter_bind_sink(FxZ63WavShutterSink);
const uint16_t *fx_z63_wav_shutter_text(uint32_t,uint32_t,uint32_t *);
const FxZ63WavConfig *fx_z63_wav_shutter_config(void);
extern FxZ63WavConfig fx_z63_wav_shutter_config_state;
int fx_z63_wav_shutter_sound_layout_hook(FxNativeRow[7],uintptr_t[7],
    FxNativeEvent[FX_NATIVE_EVENTS],const FxNativeRow *,const uintptr_t *,uint32_t,uintptr_t);
uint64_t fx_z63_wav_shutter_play(uint64_t,uint64_t,uint64_t,uint64_t,
    uint64_t,uint64_t,uint64_t,uint64_t);
uint64_t fx_z63_wav_stock_play(uint64_t,uint64_t,uint64_t,uint64_t,
    uint64_t,uint64_t,uint64_t,uint64_t);
#endif
