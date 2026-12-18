#include "geometry.h"

int fx_compose_ratio(uint32_t mode, uint32_t *num, uint32_t *den) {
    if (!num || !den)
        return 0;
    switch (mode) {
    case FX_COMPOSE_239: *num = 239u; *den = 100u; return 1;
    case FX_COMPOSE_185: *num = 185u; *den = 100u; return 1;
    case FX_COMPOSE_4_3: *num = 4u; *den = 3u; return 1;
    case FX_COMPOSE_1_1: *num = 1u; *den = 1u; return 1;
    case FX_COMPOSE_9_16: *num = 9u; *den = 16u; return 1;
    default: return 0;
    }
}

int fx_compose_box(uint32_t mode, uint32_t width, uint32_t height, FxComposeBox *out) {
    uint32_t num = 0u, den = 0u, bw = 0u, bh = 0u;
    if (!out || !fx_compose_ratio(mode, &num, &den) ||
        width < FX_COMPOSE_MIN_BOX || height < FX_COMPOSE_MIN_BOX)
        return 0;
    /* Frame wider than the target aspect -> limit by height (vertical box);
     * otherwise limit by width (horizontal box). Both stay even and never
     * exceed the viewport, matching the original overlay's rounding. */
    if ((uint64_t)width * den > (uint64_t)height * num) {
        bh = height & ~1u;
        bw = (uint32_t)(((uint64_t)bh * num / den) & ~1u);
        if (bw > width)
            bw = width;
    } else {
        bw = width & ~1u;
        bh = (uint32_t)(((uint64_t)bw * den / num) & ~1u);
        if (bh > height)
            bh = height;
    }
    if (bw < FX_COMPOSE_MIN_BOX || bh < FX_COMPOSE_MIN_BOX || bw > width || bh > height)
        return 0;
    out->width = bw;
    out->height = bh;
    out->left = ((width - bw) >> 2) << 1;
    out->top = ((height - bh) >> 2) << 1;
    return 1;
}

int fx_compose_crosshair(uint32_t width, uint32_t height, FxComposeCross *out) {
    uint32_t cx, cy, hx0, hx1, vy0, vy1;
    if (!out || !width || !height)
        return 0;
    cx = width / 2u;
    cy = height / 2u;
    hx0 = cx > FX_COMPOSE_CROSSHAIR_ARM ? cx - FX_COMPOSE_CROSSHAIR_ARM : 0u;
    hx1 = cx + FX_COMPOSE_CROSSHAIR_ARM < width ? cx + FX_COMPOSE_CROSSHAIR_ARM : width - 1u;
    vy0 = cy > FX_COMPOSE_CROSSHAIR_ARM ? cy - FX_COMPOSE_CROSSHAIR_ARM : 0u;
    vy1 = cy + FX_COMPOSE_CROSSHAIR_ARM < height ? cy + FX_COMPOSE_CROSSHAIR_ARM : height - 1u;
    out->horizontal.x = hx0;
    out->horizontal.y = cy;
    out->horizontal.width = hx1 - hx0 + 1u;
    out->horizontal.height = 1u;
    out->vertical.x = cx;
    out->vertical.y = vy0;
    out->vertical.width = 1u;
    out->vertical.height = vy1 - vy0 + 1u;
    return 1;
}

const char *fx_compose_label(uint32_t mode) {
    switch (mode) {
    case FX_COMPOSE_OFF: return "关闭";
    case FX_COMPOSE_239: return "2.39:1";
    case FX_COMPOSE_185: return "1.85:1";
    case FX_COMPOSE_4_3: return "4:3";
    case FX_COMPOSE_1_1: return "1:1";
    case FX_COMPOSE_9_16: return "9:16";
    default: return "关闭";
    }
}
