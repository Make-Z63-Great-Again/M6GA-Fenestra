#ifndef FX_Z63_PHOTO_SDR_FRAME_H
#define FX_Z63_PHOTO_SDR_FRAME_H
#define PT_SDR_TONE 0
#define PT_SDR_ISP_COLOR 1
#define PT_SDR_ISP_TONE 2
#define PT_SDR_FILE_COLOR 3
#define PT_SDR_FILE_TONE 4
#define PT_SDR_CACHE_COLOR 5
#define PT_SDR_CACHE_TONE 6
#define PT_SDR_EMBEDDED 7

#ifndef __ASSEMBLER__
#include <stdint.h>

int pt_sdr_burst_shot(uintptr_t ctx, uintptr_t job, uint32_t release);
void pt_sdr_snapshot(void *ctx, const uint64_t *job, uintptr_t return_pc);
void pt_sdr_retire(uint64_t token);
void pt_sdr_forget(uintptr_t context);
int pt_sdr_regular(uintptr_t context);
uint64_t pt_sdr_request(uintptr_t job);
int pt_sdr_track(uintptr_t context, uint32_t sequence, uint32_t combo);
int pt_sdr_track_quality(uintptr_t context, uint32_t sequence, uint32_t combo, unsigned ultra);
int pt_sdr_is_ultra(uint64_t token);
void pt_sdr_prepare(uintptr_t work);
int pt_sdr_project(uintptr_t context, uintptr_t owner, uint32_t field);
uint64_t pt_sdr_job_token(uintptr_t job);
int pt_sdr_token_valid(uint64_t token);
int pt_sdr_claim_writer(uint64_t token);
void pt_sc_forget(uint64_t token);

#endif
#endif
