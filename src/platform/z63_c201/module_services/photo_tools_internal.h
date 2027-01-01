/* Internal shared declarations for camera.photo.tools v2 split units. */
#ifndef FENESTRA_Z63_PHOTO_TOOLS_INTERNAL_H
#define FENESTRA_Z63_PHOTO_TOOLS_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "photo_tools_addrs.h"
#include "port_photo_tools.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

/* 0 is off. A nonzero 32-bit value identifies our latest stock shot.
 * Keep control states outside the full sequence range. No retained pointers. */
#define PT_SDR_ARMED (UINT64_C(1) << 32)
/* Keep the quality in the same atomic word as the armed sequence. */
#define PT_SDR_ULTRA (UINT64_C(1) << 33)
#define PT_SDR_BURST (UINT64_C(1) << 34)
#define PT_SDR_OPTIONS (PT_SDR_ULTRA | PT_SDR_BURST)
#define PT_SDR_FAILED UINT64_MAX

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t feature_on;
    _Atomic uint32_t stop_pending;
    _Atomic uint64_t sdr_arm;
    _Atomic uint32_t image_area;
    _Atomic uint32_t raw_uncropped;
    _Atomic uint32_t selected_custom;
    _Atomic uint32_t diag_last_tone_set;
    _Atomic uint32_t diag_last_tone_readback;
    _Atomic uint32_t diag_last_route_ready;
    _Atomic uint32_t diag_ctx_callbacks;
    _Atomic uint32_t diag_last_ctx_combo;
    _Atomic uint32_t diag_last_ctx_mode;
    _Atomic uint32_t diag_last_ctx_effective;
    _Atomic uint32_t wide_stage;
    _Atomic uint32_t wide_failed_stage;
    _Atomic uint32_t wide_rollback;
    _Atomic uint32_t wide_roi_x;
    _Atomic uint32_t wide_roi_y;
    _Atomic uint32_t wide_roi_w;
    _Atomic uint32_t wide_roi_h;
    _Atomic uint32_t report_valid;
    _Atomic uint32_t routeb_valid;
    FxZ63PhotoToolsReport report;
    FxZ63PhotoToolsRouteB routeb;
    _Atomic uint32_t xmp_received;
    _Atomic uint32_t xmp_total;
    _Atomic uint32_t xmp_aspect;
    _Atomic uint32_t xmp_committed;
    uint8_t xmp_packet[FX_Z63_PHOTO_TOOLS_XMP_MAX];
    _Atomic uint32_t sdr_queued, sdr_paused, sdr_revoked;
    _Atomic uint32_t sdr_epoch;
} PhotoToolsState;

extern PhotoToolsState fx_z63_pt_state;

uint32_t pt_i_setting_get(uint32_t key);
uint32_t pt_i_setting_set(uint32_t key, uint32_t value);

int pt_i_full_fx(void);
int pt_i_sdr_compressed(void);
int pt_i_sdr_ultra(void);
void fx_z63_photo_tools_sdr_apply_shot(void *ctx, const uint64_t *job);
void fx_z63_photo_tools_sdr_failed(uint32_t sequence);
int pt_i_active_crop(FxZ63PhotoToolsRouteB *out);
int pt_i_stock_area_valid(uint32_t area);
int pt_i_routeb_area_valid(uint32_t area);
void pt_i_revoke_wide(void);

FxResult pt_i_call(FxPlatformOwner *owner, uint32_t op,
                   const FxServiceRequest *q, FxServiceReply *a);
void pt_i_stop(void);

#endif
