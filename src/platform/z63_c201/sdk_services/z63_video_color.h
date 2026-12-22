#ifndef FENESTRA_Z63_SDK_VIDEO_COLOR_H
#define FENESTRA_Z63_SDK_VIDEO_COLOR_H

#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/*
 * camera.video.color v2 Port transaction shell. One owner stages a Log
 * curve and/or View Assist record and Commits them together with the tone-2
 * Log carrier. The Port keeps the double-cave/slot rollback snapshot and
 * restores it on RESTORE, DETACH or PANIC. Old z63.* services keep their own
 * compatibility path; nothing here removes the legacy Port policy.
 */
FxResult z63_svc_video_color_resource(uint32_t op, FxPlatformOwner *owner,
                                      uint64_t token,
                                      const FxServiceRequest *q,
                                      FxServiceReply *a);

/* camera.video.photo_log v1: double-buffered 474-byte photo Log cache. */
FxResult z63_svc_photo_log_resource(uint32_t op, FxPlatformOwner *owner,
                                    uint64_t token,
                                    const FxServiceRequest *q,
                                    FxServiceReply *a);

/* camera.video.log_display v1: double-buffered Config + four PNG assets. */
FxResult z63_svc_log_display_resource(uint32_t op, FxPlatformOwner *owner,
                                      uint64_t token,
                                      const FxServiceRequest *q,
                                      FxServiceReply *a);

/* Gate-off/disable cleanup: restores a committed color transaction and
 * clears the published photo Log and Log display caches. */
void z63_svc_video_color_disable(void);

/* Host-test reset; never touches firmware or card memory. */
void z63_svc_video_color_reset(void);

/* Port-internal readback for the later hot-path hook migration. The returned
 * pointers stay inside Port-owned static storage and never cross the ABI. */
const uint8_t *z63_svc_video_color_view_assist_record(uint32_t *bytes,
                                                      uint32_t *generation);
const FxZ63PhotoLogCache *z63_svc_video_color_photo_log_active(
    uint32_t *generation);
const FxZ63LogDisplayConfig *z63_svc_video_color_log_display_config(
    uint32_t *generation);
const uint8_t *z63_svc_video_color_log_display_asset(uint32_t index,
                                                     uint32_t *bytes,
                                                     uint32_t *generation);

/* Thin menu projection/mailbox. Business policy lives in video_color_lut;
 * menu.c only renders the last published view and enqueues index changes. */
int z63_svc_video_color_ui_view(FxZ63VideoColorView *out);
int z63_svc_video_color_ui_command(uint32_t op, uint32_t arg0);
void z63_svc_video_color_ui_clear(void);
int z63_svc_video_color_diag(FxZ63VideoColorDiag *out, uint32_t *out_seq,
                             int32_t *out_attach_rc, uint32_t *out_attach_fails);
uint32_t z63_svc_video_color_ui_seq(void);
void z63_svc_video_color_ui_queue_stats(uint32_t *head, uint32_t *tail);
uint32_t z63_svc_video_color_lut_list_seq(uint32_t log_type);
int z63_svc_video_color_lut_list(uint32_t log_type, uint32_t *out_count,
                                 uint32_t *out_seq,
                                 char out_names[FX_Z63_LUT3D_LIST_MAX][64]);
int z63_svc_video_color_list_meta(uint32_t lang, FxZ63VideoColorListMeta *out);
int z63_svc_video_color_list_meta_ready(void);

#endif
