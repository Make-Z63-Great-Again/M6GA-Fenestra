#ifndef Z63_LOG_PIPELINE_H
#define Z63_LOG_PIPELINE_H

#include <stdint.h>

#ifndef FX_Z63_DEV_DIAG
#if defined(__aarch64__)
#define FX_Z63_DEV_DIAG 0
#else
#define FX_Z63_DEV_DIAG 1
#endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Clean-room colour-matrix (M1), NCTG metadata, ProRes 422 colour key, and
 * file-type menu label helpers for Nikon Z6III C2.01 custom Log modes.
 *
 * Active type matches Z63_LOG_TYPE_*:
 *   0 = N-Log (stock passthrough; every hook is a no-op)
 *   1 = S-Log3 / S-Gamut3.Cine
 *   2 = Log3G10 / REDWideGamutRGB
 */

typedef struct FxZ63LogPipelineDiag {
    uint32_t active_type;
    uint32_t gamut_id;       /* 0 = BT.2020, 1 = S-Gamut3.Cine, 2 = RWG */
    uint32_t m1_hits;
    uint32_t m1_applied;
    uint32_t prores_kc_hits;
    uint32_t prores_copy_hits;
    uint32_t nctg_tag_hits;
    uint32_t nctg_name_hits;
    uint32_t label_hits;
    uint32_t nctg_installed; /* bit0 = tone_tag, bit1 = pc_name */
} FxZ63LogPipelineDiag;

/* Synchronise the lock-free active Log type and NCTG RAM descriptor hooks.
 * Safe to call only after APP_READY (or with type == 0 to restore stock). */
void fx_z63_log_pipeline_sync(uint32_t type);

/* Query current lock-free active Log type (0, 1, or 2). */
uint32_t fx_z63_log_pipeline_active_type(void);

/* Snapshot counters and status for DIAG.TXT. */
#if FX_Z63_DEV_DIAG
void fx_z63_log_pipeline_diag(FxZ63LogPipelineDiag *out);
#else
static inline void fx_z63_log_pipeline_diag(FxZ63LogPipelineDiag *out)
{
    if (out) {
        *out = (FxZ63LogPipelineDiag){0};
    }
}
#endif

/* Host-testable core transforms (also called by the AArch64 route thunks). */
void fx_z63_log_m1_transform_3x3(int16_t mat[9], uint32_t log_type);
void fx_z63_log_m1_post(void *ctx);
uint32_t fx_z63_log_prores_kc_filter(uint32_t key_count);
const void *fx_z63_log_prores_copy_filter(const void *src, uint64_t *len_inout);
uint32_t fx_z63_log_prores_next_adjust(uint32_t end_off);
const char *fx_z63_log_label_filter(const char *src);

/* NCTG RAM descriptor hooks (signature matches stock C2.01 descriptors 17/56). */
uint32_t fx_z63_log_nctg_tone_tag(void *src, void *dst);
uint32_t fx_z63_log_nctg_pc_name(void *src, void *dst);

typedef struct FxZ63LogTraceEntry {
    uint32_t seq;
    uint32_t op;
    uint32_t type;
    int32_t  rc;
    uint32_t detail;
} FxZ63LogTraceEntry;

#define FX_Z63_LOG_TRACE_SLOTS 8u

#if FX_Z63_DEV_DIAG
void fx_z63_log_pipeline_trace(uint32_t op, uint32_t type,
                               int32_t rc, uint32_t detail);
uint32_t fx_z63_log_pipeline_trace_seq(void);
uint32_t fx_z63_log_pipeline_trace_copy(FxZ63LogTraceEntry out[FX_Z63_LOG_TRACE_SLOTS]);
#else
static inline void fx_z63_log_pipeline_trace(uint32_t op, uint32_t type,
                                             int32_t rc, uint32_t detail)
{
    (void)op; (void)type; (void)rc; (void)detail;
}
static inline uint32_t fx_z63_log_pipeline_trace_seq(void) { return 0u; }
static inline uint32_t fx_z63_log_pipeline_trace_copy(FxZ63LogTraceEntry out[FX_Z63_LOG_TRACE_SLOTS])
{
    (void)out;
    return 0u;
}
#endif

/* Test reset helper. */
void fx_z63_log_pipeline_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* Z63_LOG_PIPELINE_H */
