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

#ifndef FX_Z63_ROUTE_B_PRODUCTION
#define FX_Z63_ROUTE_B_PRODUCTION 0
#endif

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t feature_on;
    _Atomic uint32_t sdr_heif;
    _Atomic uint32_t image_area;
    _Atomic uint32_t raw_uncropped;
    _Atomic uint32_t selected_custom;
    _Atomic uintptr_t routeb_buffer; /* low 2 bits: 0 idle, 1 reserved, 2 held */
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
} PhotoToolsState;

extern PhotoToolsState fx_z63_pt_state;

uint32_t pt_i_setting_get(uint32_t key);
uint32_t pt_i_setting_set(uint32_t key, uint32_t value);

int pt_i_stock_area_valid(uint32_t area);
int pt_i_routeb_area_valid(uint32_t area);

FxResult pt_i_call(FxPlatformOwner *owner, uint32_t op,
                   const FxServiceRequest *q, FxServiceReply *a);
void pt_i_stop(void);

#endif
