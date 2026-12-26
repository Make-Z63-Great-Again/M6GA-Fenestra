/* "camera.video.desqueeze" version 1 ABI for Nikon Z6III C2.01.
 * Keeps full compatibility with the packed-rows wire encoding used by
 * M6GA-Plugins/plugins/desqueeze and origin/thin-all-20261223. */
#ifndef PORT_DESQUEEZE_H
#define PORT_DESQUEEZE_H

#include <stdint.h>

#define FX_DESQUEEZE_BINDING "camera.video.desqueeze"
#define FX_DESQUEEZE_VERSION 1u

enum {
    FX_DESQUEEZE_STATUS = 0u,  /* no data -> FxDesqueezeStatus */
    FX_DESQUEEZE_SET    = 1u,  /* FxDesqueezeSet -> FxDesqueezeStatus */
    FX_DESQUEEZE_CLEAR  = 2u   /* no data -> FxDesqueezeStatus */
};

typedef struct {
    uint16_t x0, y0, x1, y1;
} FxZ63DesqRect;

/* Packed even row halves:
 * normal_y0[6:0], normal_y1[15:7], open_y0[22:16], open_y1[31:23].
 * A value of 0 clears the active selection (pass-through). */
typedef struct {
    uint32_t packed_rows;
    uint32_t h265_open_allowed;
    uint32_t reserved[2];
} FxDesqueezeSet;

typedef struct {
    uint32_t active;
    uint32_t packed_rows;
    uint32_t policy_rows;
    uint32_t window_rows_lo;
    uint32_t window_rows_hi;
    uint32_t h265_view;
    uint32_t generation;
    uint32_t route_status;
} FxDesqueezeStatus;

_Static_assert(sizeof(FxDesqueezeSet) == 16u, "camera.video.desqueeze set ABI");
_Static_assert(sizeof(FxDesqueezeStatus) == 32u, "camera.video.desqueeze status ABI");

void *fx_z63_desq_window(uint64_t, uint64_t, uint64_t, uint64_t,
                         uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_af(uint64_t, uint64_t, uint64_t, uint64_t,
                     uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_touch(uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_lit(uint64_t, uint64_t, uint64_t, uint64_t,
                      uint64_t, uint64_t, uint64_t, uint64_t);
void *fx_z63_desq_pb_fit(uint64_t, uint64_t, uint64_t, uint64_t,
                         uint64_t, uint64_t, uint64_t, uint64_t);
uint32_t fx_z63_desq_mask_bits(uint32_t current);
uint64_t fx_z63_desq_stop_event(uint64_t, uint64_t, uint64_t, uint64_t,
                                uint64_t, uint64_t, uint64_t, uint64_t);

void fx_z63_desq_hook_reset(void);
int fx_z63_desq_publish_selection(uint32_t packed_rows, uint32_t generation);
void fx_z63_desq_set_h265_active_cb(int (*cb)(void));
uint32_t fx_z63_desq_routes_check(int32_t *detail);

#endif
