#ifndef FENESTRA_Z63_SDK_VIEW_ASSIST_H
#define FENESTRA_Z63_SDK_VIEW_ASSIST_H

#include <stdint.h>

struct FxZ63PortState;

/*
 * z63.view_assist SDK service: owns the custom-LUT View Assist record and
 * the stock LUT cache invalidation. Without an active LUT the camera keeps
 * its own View Assist tables, whatever Log type is selected. The join hooks in view_assist_routes.S keep calling the
 * unchanged fx_z63_view_assist_*_table() symbols in
 * view_assist_runtime.c, which now read back through this service.
 * Only table pointers are returned; no address write capability is
 * exposed. Record switches are double-buffered and restore simply
 * flips the active slot back (stock snapshot semantics).
 */
enum {
    Z63_SVC_VA_TABLE_MATRIX = 0u,
    Z63_SVC_VA_TABLE_CURVE_A = 1u,
    Z63_SVC_VA_TABLE_CURVE_B = 2u,
    Z63_SVC_VA_TABLE_COUNT = 3u,
};

/* Read back the active table pointer for one table family, or 0 when the
 * stock record must stay selected. */
uint64_t z63_svc_view_assist_table(struct FxZ63PortState *port, uint32_t table);

/* Rebuild the inactive custom record slot from the active 3D LUT and
 * publish it; without an active LUT the service falls back to stock. */
void z63_svc_view_assist_sync(struct FxZ63PortState *port, uint32_t log_type);

/* Drop the published custom record; the next table read selects stock. */
void z63_svc_view_assist_restore(void);

/* Force the stock LUT cache byte to 0xFF so firmware re-uploads rows. */
void z63_svc_view_assist_invalidate(void);

#endif
