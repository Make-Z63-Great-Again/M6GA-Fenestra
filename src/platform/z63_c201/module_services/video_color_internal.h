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

/* Lock helpers (owned by video_color_svc.c) */
int vc_i_lock_acquire(void);
void vc_i_lock_release(void);

/* log_curve backend internal helpers (owned by video_color_curves.c) */
int vc_i_log_io_valid(void);
void vc_i_log_io_reset(void);

/* View Assist, photo_log cache & pipeline internal helpers (owned by video_color_pipe.c) */
uint32_t vc_i_va_active_get(void);
int vc_i_log_format_active(uint32_t file_type);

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
