/* Internal shared declarations for camera.video.color v2 split units. */
#ifndef FENESTRA_Z63_VIDEO_COLOR_INTERNAL_H
#define FENESTRA_Z63_VIDEO_COLOR_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "video_color_addrs.h"
#include "video_color_ready.h"
#include "../z63_ext_abi.h"
#include "port_video_color.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#define VC_VA_NONE      UINT32_C(0xffffffff)
#define VC_UI_COMMANDS  8u

static inline uint32_t vc_log_tone_key(uint32_t file_type)
{
    if (file_type == FX_Z63_VIDEO_COLOR_FILE_H265_10)
        return FX_Z63_TONE_KEY_TONE_H265;
    if (file_type == FX_Z63_VIDEO_COLOR_FILE_PRORES)
        return FX_Z63_TONE_KEY_TONE_PRORES;
    return 0u;
}

static inline int vc_log_custom_supported(uint32_t file_type, uint32_t log_type)
{
    if (log_type == FX_Z63_LOG_CURVE_NLOG)
        return vc_log_tone_key(file_type) != 0u;
    return file_type == FX_Z63_VIDEO_COLOR_FILE_H265_10 &&
           (log_type == FX_Z63_LOG_CURVE_SLOG3 ||
            log_type == FX_Z63_LOG_CURVE_LOG3G10);
}

/* Lock helpers (owned by video_color_svc.c) */
int vc_i_lock_acquire(void);
void vc_i_lock_release(void);

/* log_curve backend internal helpers (owned by video_color_curves.c) */
int vc_i_log_io_valid(void);
void vc_i_log_io_reset(void);

/* View Assist, photo_log cache & pipeline internal helpers (owned by video_color_pipe.c) */
uint32_t vc_i_va_active_get(void);
int vc_i_log_format_active(uint32_t file_type);
#include "live_view.h"
#include "desqueeze_addrs.h"
#include "color_observe.h"
/* The video menu can be configured in stills mode. Only a live video
 * pipeline may replace the shared image tables or viewfinder icon. */
/* The stock curve copies can precede both shooting-screen visibility
 * and the recorder ticket. Only accept this transition on the movie
 * selector with a recording display or an independently ready movie pipe. */
static inline uint32_t vc_i_movie_rebuild(void)
{
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    if (!mode || *mode != 1u) return 0u;
    const volatile uint32_t *lv = (const volatile uint32_t *)fw_view(Z63_DESQ_LV_MODE, 4u);
    if (lv && *lv == Z63_DESQ_LV_MODE_REC) return 2u;
    const volatile uint32_t *ready = (const volatile uint32_t *)fw_view(Z63_DESQ_MOVIE_READY, 4u);
    const volatile uint32_t *pipe = (const volatile uint32_t *)fw_view(Z63_DESQ_PIPE_STATE, 4u);
    const volatile uint32_t *kind = (const volatile uint32_t *)fw_view(Z63_DESQ_PIPE_CLASS, 4u);
    if (!ready || *ready != 1u || !pipe || *pipe != 2u || !kind) return 0u;
    const uint32_t k = *kind;
    return k >= 6u && k <= 11u ? 3u : 0u;
}
int vc_i_table_context(uint32_t file_type);
int vc_i_rgb_pending(uint32_t type);
void vc_i_arm_rows(uint32_t type);
unsigned vc_i_row_decision(void);
static inline int vc_i_accept_row(uint32_t type, uint64_t src, uint64_t bytes, uint32_t nlg)
{
    CO_HIT(CO_ROW_IN);
    CO_SET(CO_ROW_SRC, src);
    CO_SET(CO_ROW_BYTES, bytes);
    if (!type || bytes != FX_Z63_VIDEO_COLOR_POINTS * sizeof(uint16_t) ||
        src != (nlg ? Z63_VC_LOG_NLG_ROW1 : Z63_VC_LOG_NLOG_ROW0)) {
        CO_ROW(nlg, type ? 14u : 15u);
        return 0;
    }
    const unsigned gate = vc_i_row_decision();
    CO_ROW(nlg, (type << 8) | (nlg << 4) | gate);
    return gate >= 1u && gate <= 5u;
}

static inline int vc_i_movie_context(void)
{
    /* The settings context can lag the shooting pipeline. A positive still
     * view must never consume video rows, even with a stale movie key. */
    const uint32_t view = fx_z63_live_view();
    const uint32_t session = fx_z63_recording_session();
    uint32_t context = 255u;
    if (fx_z63_tone_state(FX_Z63_TONE_KEY_PHOTO_CONTEXT, &context, 0) != FX_OK)
        context = 255u;
    CO_SET(CO_MODE, (context & 255u) | (view << 8) | (session ? 4096u : 0u));
    if (view == Z63_VIEW_PHOTO) return 0;
    return view == Z63_VIEW_VIDEO || session || context == 1u;
}



typedef struct {
    uint16_t flags, pad;
    uint32_t bytes;
    uint64_t reserved;
    const unsigned char *data;
} VcLogIndex;
typedef struct {
    const unsigned char *data;
    uint32_t bytes;
} VcLogValue;

uint32_t fx_log_fill(void);
uint32_t fx_log_hud_fill(void);
void fx_z63_log_hud_poll(void);
void fx_log_index(const uint32_t *id, VcLogIndex *out);
void fx_log_value(const uint32_t *obj, uint32_t kind, VcLogValue *out);

int vc_i_log_hooks_ready(void);
int vc_i_live_log_detect(void);
uint32_t vc_i_live_log_type(void);
void vc_i_live_log_publish(const FxZ63VideoColorCurve *curve);
void *fx_z63_log_colr_copy_gate(void *dst, const void *src, uint32_t bytes);
const uint16_t *vc_i_log_copy_row(uint64_t src, uint64_t bytes, uint32_t nlg);
void vc_i_va_publish_staged(uint32_t file_type, const uint8_t record[FX_Z63_VIDEO_COLOR_VA_BYTES]);
void vc_i_va_clear_active(void);
void vc_i_va_restore_active(uint32_t old_va_active);
void vc_i_va_reset(void);
void vc_i_photo_log_stop(void);
void vc_i_photo_log_reset(void);
void vc_i_pure_log_set(uint32_t type);
void vc_i_pipe_reset(void);

#endif
