/* Internal cross-TU interface for camera.video.desqueeze v1 module service. */
#ifndef FX_Z63_DESQUEEZE_INTERNAL_H
#define FX_Z63_DESQUEEZE_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "desqueeze_addrs.h"
#include "port_desqueeze.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

#define DESQ_MOVIE_X1        1024u
#define DESQ_MOVIE_Y0        54u
#define DESQ_MOVIE_Y1        630u
#define DESQ_OPEN_Y1         682u
#define DESQ_BASE_HEIGHT     (DESQ_MOVIE_X1 * 9u / 16u)
#define DESQ_PB_SLOT         UINT64_C(0x20f800)
#define DESQ_LIT_MAX_POINTS  0x12bu
#define DESQ_MASK_CHANGE_BITS 5u

typedef struct {
    uint32_t generation;
    uint16_t y0, y1;
    uint16_t open_y0, open_y1;
} DesqSelection;

static inline uint32_t desq_pack_rows(uint16_t y0, uint16_t y1)
{
    return (uint32_t)y0 | ((uint32_t)y1 << 16);
}

static inline uint64_t desq_rect_word(uint16_t y0, uint16_t y1)
{
    return ((uint64_t)y0 << 16) | ((uint64_t)DESQ_MOVIE_X1 << 32) |
           ((uint64_t)y1 << 48);
}

__attribute__((visibility("hidden"))) int fxi_desq_selected_rows(DesqSelection *selection);
__attribute__((visibility("hidden"))) void fxi_desq_clear_window(void);
__attribute__((visibility("hidden"))) void fxi_desq_store_window(uint64_t map, uint32_t policy_rows, uint32_t gen);
__attribute__((visibility("hidden"))) int fxi_desq_active_mapping(uint16_t *native_y0, uint16_t *native_y1,
                                                                   uint16_t *shown_y0, uint16_t *shown_y1);
__attribute__((visibility("hidden"))) void fxi_desq_h265_view_rect(uint64_t window_class, FxZ63DesqRect *rect);
__attribute__((visibility("hidden"))) void fxi_desq_h265_stop_restore(volatile uint64_t *window);

#endif
