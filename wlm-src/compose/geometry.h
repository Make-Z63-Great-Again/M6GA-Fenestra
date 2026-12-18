#ifndef FX_COMPOSE_GEOMETRY_H
#define FX_COMPOSE_GEOMETRY_H
#include <stdint.h>

/* Static composition geometry ported from core/osd_overlay concepts:
 * centered aspect frame-lines box and a +/-12 px center crosshair.
 * This header is module-owned and platform independent (no camera access). */

#define FX_COMPOSE_MODES 6u
#define FX_COMPOSE_MIN_BOX 16u
#define FX_COMPOSE_CROSSHAIR_ARM 12u

enum {
    FX_COMPOSE_OFF = 0u,
    FX_COMPOSE_239 = 1u, /* 2.39:1 */
    FX_COMPOSE_185 = 2u, /* 1.85:1 */
    FX_COMPOSE_4_3 = 3u, /* 4:3 */
    FX_COMPOSE_1_1 = 4u, /* 1:1 */
    FX_COMPOSE_9_16 = 5u /* 9:16 vertical guide */
};

typedef struct {
    uint32_t left, top, width, height;
} FxComposeBox;

typedef struct {
    uint32_t x, y, width, height;
} FxComposeRect;

typedef struct {
    FxComposeRect horizontal, vertical;
} FxComposeCross;

/* Aspect ratio num/den for a mode. Returns 0 for OFF/unknown. */
int fx_compose_ratio(uint32_t mode, uint32_t *num, uint32_t *den);

/* Centered guide box inside width x height (same even-rounded, min-16 px rules
 * as the original frame-lines overlay). Returns 1 when a box is produced. */
int fx_compose_box(uint32_t mode, uint32_t width, uint32_t height, FxComposeBox *out);

/* Center crosshair as two 1 px rects, each spanning +/-12 px around the
 * viewport center (clipped to the viewport). Returns 1 when produced. */
int fx_compose_crosshair(uint32_t width, uint32_t height, FxComposeCross *out);

const char *fx_compose_label(uint32_t mode);
#endif
