#ifndef FENESTRA_Z63_NLOG_NR_RUNTIME_H
#define FENESTRA_Z63_NLOG_NR_RUNTIME_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

#define FX_Z63_NLOG_NR_LEVEL_KEY UINT32_C(0x40000301)
#define FX_Z63_NLOG_NR_TONE_H265 UINT32_C(0x06000f3e)
#define FX_Z63_NLOG_NR_TONE_PRORES UINT32_C(0x06000f3d)
#define FX_Z63_NLOG_NR_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define FX_Z63_NLOG_NR_FILE_H265 UINT32_C(3)
#define FX_Z63_NLOG_NR_FILE_PRORES UINT32_C(4)

int fx_z63_nlog_nr_apply(struct FxZ63PortState *port, uint32_t level);
int fx_z63_nlog_nr_restore(struct FxZ63PortState *port);
uint32_t fx_z63_nlog_nr_r115(uint32_t key);
void fx_z63_nlog_nr_frame_c(uint64_t frame, uint64_t snap, uint32_t base);
FxResult z63_svc_nlog_nr_apply(struct FxZ63PortState *port, uint32_t level);
FxResult z63_svc_nlog_nr_restore(struct FxZ63PortState *port);

#endif
