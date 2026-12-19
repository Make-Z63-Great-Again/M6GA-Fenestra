#include "photo_roi.h"


#define FX_U32_LIMIT UINT64_C(0x100000000)

static int align_ok(uint32_t align) {
    return align >= 2u && (align & (align - 1u)) == 0u;
}

static int rect_nonzero(const FxZ63PhotoRoiRect *rect) {
    return rect && rect->w != 0u && rect->h != 0u;
}

static int rect_ends(const FxZ63PhotoRoiRect *rect, uint64_t *x1, uint64_t *y1) {
    uint64_t ex;
    uint64_t ey;
    if (!rect_nonzero(rect)) return 0;
    ex = (uint64_t)rect->x + (uint64_t)rect->w;
    ey = (uint64_t)rect->y + (uint64_t)rect->h;
    if (ex > FX_U32_LIMIT || ey > FX_U32_LIMIT) return 0;
    *x1 = ex;
    *y1 = ey;
    return 1;
}

static int add_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (a > UINT64_MAX - b) return 0;
    *out = a + b;
    return 1;
}

static int mul_u64(uint64_t a, uint64_t b, uint64_t *out) {
    if (a != 0u && b > UINT64_MAX / a) return 0;
    *out = a * b;
    return 1;
}

static int mul_div_u64(uint64_t a, uint64_t b, uint64_t divisor, uint64_t *out) {
    uint64_t product;
    if (divisor == 0u || !mul_u64(a, b, &product)) return 0;
    *out = product / divisor;
    return 1;
}

static uint64_t align_down_u64(uint64_t value, uint32_t align) {
    return value & ~((uint64_t)align - 1u);
}

int fx_z63_photo_roi_in_bounds(uint32_t full_w, uint32_t full_h,
                               const FxZ63PhotoRoiRect *roi) {
    if (full_w == 0u || full_h == 0u || !rect_nonzero(roi)) return 0;
    if (roi->w > full_w || roi->h > full_h) return 0;
    return roi->x <= full_w - roi->w && roi->y <= full_h - roi->h;
}

int fx_z63_photo_roi_aligned(const FxZ63PhotoRoiRect *roi, uint32_t align) {
    if (!rect_nonzero(roi) || !align_ok(align)) return 0;
    if ((roi->x & 1u) != 0u || (roi->y & 1u) != 0u) return 0;
    return (roi->w % align) == 0u && (roi->h % align) == 0u;
}

int fx_z63_photo_roi_ratio_ok(const FxZ63PhotoRoiRect *roi,
                              uint32_t ratio_num, uint32_t ratio_den,
                              uint32_t align) {
    uint64_t lhs;
    uint64_t rhs;
    uint64_t tol;
    if (!rect_nonzero(roi) || ratio_num == 0u || ratio_den == 0u ||
        !align_ok(align))
        return 0;
    if (!mul_u64(roi->w, ratio_den, &lhs) ||
        !mul_u64(roi->h, ratio_num, &rhs))
        return 0;
    if (lhs >= rhs) {
        if (!mul_u64(align, ratio_num, &tol)) return 0;
        return lhs - rhs < tol;
    }
    if (!mul_u64(align, ratio_den, &tol)) return 0;
    return rhs - lhs < tol;
}

int fx_z63_photo_roi_valid(uint32_t full_w, uint32_t full_h,
                           const FxZ63PhotoRoiRect *roi,
                           uint32_t ratio_num, uint32_t ratio_den,
                           uint32_t align) {
    return fx_z63_photo_roi_in_bounds(full_w, full_h, roi) &&
           fx_z63_photo_roi_aligned(roi, align) &&
           fx_z63_photo_roi_ratio_ok(roi, ratio_num, ratio_den, align);
}

int fx_z63_photo_roi_fit(uint32_t full_w, uint32_t full_h,
                         uint32_t ratio_num, uint32_t ratio_den,
                         uint32_t align, FxZ63PhotoRoiRect *out) {
    uint64_t lhs;
    uint64_t rhs;
    uint64_t pw;
    uint64_t ph;
    uint64_t other;
    uint32_t w;
    uint32_t h;
    uint32_t x;
    uint32_t y;
    FxZ63PhotoRoiRect result;
    if (!out || full_w == 0u || full_h == 0u || full_w < align || full_h < align ||
        ratio_num == 0u || ratio_den == 0u || !align_ok(align))
        return 0;
    if (!mul_u64(full_w, ratio_den, &lhs) ||
        !mul_u64(full_h, ratio_num, &rhs))
        return 0;
    if (lhs <= rhs) {
        pw = align_down_u64(full_w, align);
        if (!mul_div_u64(pw, ratio_den, ratio_num, &other)) return 0;
        ph = align_down_u64(other, align);
    } else {
        ph = align_down_u64(full_h, align);
        if (!mul_div_u64(ph, ratio_num, ratio_den, &other)) return 0;
        pw = align_down_u64(other, align);
    }
    if (pw == 0u || ph == 0u || pw > full_w || ph > full_h ||
        pw > UINT32_MAX || ph > UINT32_MAX)
        return 0;
    w = (uint32_t)pw;
    h = (uint32_t)ph;
    x = ((full_w - w) / 2u) & ~UINT32_C(1);
    y = ((full_h - h) / 2u) & ~UINT32_C(1);
    result.x = x;
    result.y = y;
    result.w = w;
    result.h = h;
    if (!fx_z63_photo_roi_valid(full_w, full_h, &result, ratio_num, ratio_den, align))
        return 0;
    *out = result;
    return 1;
}

int fx_z63_photo_roi_area(FxZ63PhotoRoiArea area, uint32_t full_w, uint32_t full_h,
                          FxZ63PhotoRoiRect *out) {
    FxZ63PhotoRoiRect rect;
    if (!out || full_w == 0u || full_h == 0u) return 0;
    switch (area) {
    case FX_Z63_PHOTO_ROI_AREA_FX:
    case FX_Z63_PHOTO_ROI_AREA_DX:
    case FX_Z63_PHOTO_ROI_AREA_169:
    case FX_Z63_PHOTO_ROI_AREA_11:
        rect.x = 0u;
        rect.y = 0u;
        rect.w = full_w;
        rect.h = full_h;
        if (!fx_z63_photo_roi_in_bounds(full_w, full_h, &rect)) return 0;
        *out = rect;
        return 1;
    case FX_Z63_PHOTO_ROI_AREA_239:
        if (full_w != FX_Z63_PHOTO_ROI_FX_L_W ||
            full_h != FX_Z63_PHOTO_ROI_FX_L_H)
            return 0;
        return fx_z63_photo_roi_fit(full_w, full_h,
                                    FX_Z63_PHOTO_ROI_RATIO_239_NUM,
                                    FX_Z63_PHOTO_ROI_RATIO_239_DEN,
                                    FX_Z63_PHOTO_ROI_ALIGN, out);
    case FX_Z63_PHOTO_ROI_AREA_6524:
        if (full_w != FX_Z63_PHOTO_ROI_FX_L_W ||
            full_h != FX_Z63_PHOTO_ROI_FX_L_H)
            return 0;
        return fx_z63_photo_roi_fit(full_w, full_h,
                                    FX_Z63_PHOTO_ROI_RATIO_6524_NUM,
                                    FX_Z63_PHOTO_ROI_RATIO_6524_DEN,
                                    FX_Z63_PHOTO_ROI_ALIGN, out);
    default:
        return 0;
    }
}

int fx_z63_photo_roi_plane_span(const FxZ63PhotoRoiRect *roi,
                                const FxZ63PhotoRoiPlane *plane,
                                FxZ63PhotoRoiSpan *out) {
    uint64_t full_row_bytes;
    uint64_t row_bytes;
    uint64_t x_bytes;
    uint64_t y_bytes;
    uint64_t tmp;
    uint64_t first;
    uint64_t tail_rows;
    uint64_t end;
    uint32_t px;
    uint32_t py;
    uint32_t pw;
    uint32_t ph;
    if (!roi || !plane || !out) return 0;
    if (plane->full_w == 0u || plane->full_h == 0u) return 0;
    if (plane->hsub != 1u && plane->hsub != 2u) return 0;
    if (plane->vsub != 1u && plane->vsub != 2u) return 0;
    if (plane->bytes_per_sample != 1u && plane->bytes_per_sample != 2u &&
        plane->bytes_per_sample != 4u)
        return 0;
    if ((plane->full_w % plane->hsub) != 0u ||
        (plane->full_h % plane->vsub) != 0u)
        return 0;
    if (!fx_z63_photo_roi_in_bounds(plane->full_w, plane->full_h, roi)) return 0;
    if ((roi->x % plane->hsub) != 0u || (roi->w % plane->hsub) != 0u ||
        (roi->y % plane->vsub) != 0u || (roi->h % plane->vsub) != 0u)
        return 0;
    if (!mul_u64(plane->full_w / plane->hsub, plane->bytes_per_sample,
                 &full_row_bytes))
        return 0;
    if (plane->pitch < full_row_bytes) return 0;
    px = roi->x / plane->hsub;
    py = roi->y / plane->vsub;
    pw = roi->w / plane->hsub;
    ph = roi->h / plane->vsub;
    if (pw == 0u || ph == 0u) return 0;
    if (!mul_u64(pw, plane->bytes_per_sample, &row_bytes) ||
        !mul_u64(px, plane->bytes_per_sample, &x_bytes) ||
        !mul_u64(py, plane->pitch, &y_bytes))
        return 0;
    if (!add_u64(plane->offset, y_bytes, &tmp) ||
        !add_u64(tmp, x_bytes, &first))
        return 0;
    if (!mul_u64((uint64_t)ph - 1u, plane->pitch, &tail_rows) ||
        !add_u64(first, tail_rows, &tmp) ||
        !add_u64(tmp, row_bytes, &end))
        return 0;
    if (end > plane->capacity) return 0;
    out->first = first;
    out->end = end;
    out->row_bytes = row_bytes;
    return 1;
}

int fx_z63_photo_roi_copy_plane(const FxZ63PhotoRoiRect *roi,
                                const FxZ63PhotoRoiPlane *plane,
                                const uint8_t *src, uint8_t *dst,
                                uint64_t dst_pitch, uint64_t dst_capacity) {
    FxZ63PhotoRoiSpan span;
    uint64_t row_bytes;
    uint64_t rows;
    uint64_t y;
    if (!src || !dst || dst_pitch == 0u ||
        !fx_z63_photo_roi_plane_span(roi, plane, &span)) return 0;
    row_bytes = span.row_bytes;
    rows = (uint64_t)roi->h / plane->vsub;
    if (dst_pitch < row_bytes || rows == 0u ||
        rows > (UINT64_MAX / dst_pitch) ||
        (rows - 1u) * dst_pitch > dst_capacity ||
        row_bytes > dst_capacity - (rows - 1u) * dst_pitch) return 0;
    /* Preserve even uncropped rows for stock fallback. */
    uint64_t written = (rows - 1u) * dst_pitch + row_bytes;
    uintptr_t s = (uintptr_t)src, d = (uintptr_t)dst;
    if (plane->capacity > UINTPTR_MAX - s || written > UINTPTR_MAX - d ||
        (d < s + plane->capacity && s < d + written)) return 0;
    for (y = 0u; y < rows; ++y) {
        uint64_t src_off = span.first + y * plane->pitch;
        uint64_t dst_off = y * dst_pitch;
        for (uint64_t i = 0u; i < row_bytes; ++i) dst[dst_off + i] = src[src_off + i];
    }
    return 1;
}
int fx_z63_photo_roi_rect_contains(const FxZ63PhotoRoiRect *rect,
                                   uint32_t x, uint32_t y) {
    uint64_t x1;
    uint64_t y1;
    if (!rect_ends(rect, &x1, &y1)) return 0;
    return (uint64_t)x >= rect->x && (uint64_t)x < x1 &&
           (uint64_t)y >= rect->y && (uint64_t)y < y1;
}

int fx_z63_photo_roi_view_to_source(const FxZ63PhotoRoiRect *roi,
                                    const FxZ63PhotoRoiRect *view,
                                    uint32_t u, uint32_t v,
                                    uint32_t *sx, uint32_t *sy) {
    uint64_t roi_x1;
    uint64_t roi_y1;
    uint64_t view_x1;
    uint64_t view_y1;
    uint64_t rel_x;
    uint64_t rel_y;
    uint64_t x_off;
    uint64_t y_off;
    uint64_t src_x;
    uint64_t src_y;
    uint64_t max_x;
    uint64_t max_y;
    if (!roi || !view || !sx || !sy) return 0;
    if (!rect_ends(roi, &roi_x1, &roi_y1) ||
        !rect_ends(view, &view_x1, &view_y1))
        return 0;
    if ((uint64_t)u < view->x || (uint64_t)u >= view_x1 ||
        (uint64_t)v < view->y || (uint64_t)v >= view_y1)
        return 0;
    rel_x = (uint64_t)u - view->x;
    rel_y = (uint64_t)v - view->y;
    if (!mul_div_u64(rel_x, roi->w, view->w, &x_off) ||
        !mul_div_u64(rel_y, roi->h, view->h, &y_off))
        return 0;
    if (!add_u64(roi->x, x_off, &src_x) ||
        !add_u64(roi->y, y_off, &src_y))
        return 0;
    max_x = roi_x1 - 1u;
    max_y = roi_y1 - 1u;
    if (src_x > max_x) src_x = max_x;
    if (src_y > max_y) src_y = max_y;
    if (src_x > UINT32_MAX || src_y > UINT32_MAX) return 0;
    *sx = (uint32_t)src_x;
    *sy = (uint32_t)src_y;
    return 1;
}

int fx_z63_photo_roi_source_to_view(const FxZ63PhotoRoiRect *roi,
                                    const FxZ63PhotoRoiRect *view,
                                    uint32_t sx, uint32_t sy,
                                    uint32_t *u, uint32_t *v) {
    uint64_t roi_x1;
    uint64_t roi_y1;
    uint64_t view_x1;
    uint64_t view_y1;
    uint64_t rel_x;
    uint64_t rel_y;
    uint64_t x_off;
    uint64_t y_off;
    uint64_t dst_u;
    uint64_t dst_v;
    uint64_t max_u;
    uint64_t max_v;
    if (!roi || !view || !u || !v) return 0;
    if (!rect_ends(roi, &roi_x1, &roi_y1) ||
        !rect_ends(view, &view_x1, &view_y1))
        return 0;
    if ((uint64_t)sx < roi->x || (uint64_t)sx >= roi_x1 ||
        (uint64_t)sy < roi->y || (uint64_t)sy >= roi_y1)
        return 0;
    rel_x = (uint64_t)sx - roi->x;
    rel_y = (uint64_t)sy - roi->y;
    if (!mul_div_u64(rel_x, view->w, roi->w, &x_off) ||
        !mul_div_u64(rel_y, view->h, roi->h, &y_off))
        return 0;
    if (!add_u64(view->x, x_off, &dst_u) ||
        !add_u64(view->y, y_off, &dst_v))
        return 0;
    max_u = view_x1 - 1u;
    max_v = view_y1 - 1u;
    if (dst_u > max_u) dst_u = max_u;
    if (dst_v > max_v) dst_v = max_v;
    if (dst_u > UINT32_MAX || dst_v > UINT32_MAX) return 0;
    *u = (uint32_t)dst_u;
    *v = (uint32_t)dst_v;
    return 1;
}

static int intersect_rects(const FxZ63PhotoRoiRect *a, const FxZ63PhotoRoiRect *b,
                           uint64_t *x0, uint64_t *y0, uint64_t *x1, uint64_t *y1) {
    uint64_t ax1;
    uint64_t ay1;
    uint64_t bx1;
    uint64_t by1;
    if (!rect_ends(a, &ax1, &ay1) || !rect_ends(b, &bx1, &by1)) return 0;
    *x0 = a->x > b->x ? (uint64_t)a->x : (uint64_t)b->x;
    *y0 = a->y > b->y ? (uint64_t)a->y : (uint64_t)b->y;
    *x1 = ax1 < bx1 ? ax1 : bx1;
    *y1 = ay1 < by1 ? ay1 : by1;
    return *x0 < *x1 && *y0 < *y1;
}

int fx_z63_photo_roi_af_inner(const FxZ63PhotoRoiRect *roi,
                              const FxZ63PhotoRoiRect *stock_af,
                              uint32_t radius, FxZ63PhotoRoiRect *out) {
    uint64_t x0;
    uint64_t y0;
    uint64_t x1;
    uint64_t y1;
    uint64_t shrink;
    uint64_t ix0;
    uint64_t iy0;
    uint64_t iw;
    uint64_t ih;
    if (!out || !intersect_rects(roi, stock_af, &x0, &y0, &x1, &y1)) return 0;
    if (!mul_u64(radius, 2u, &shrink)) return 0;
    if ((x1 - x0) <= shrink || (y1 - y0) <= shrink) return 0;
    if (!add_u64(x0, radius, &ix0) || !add_u64(y0, radius, &iy0)) return 0;
    iw = (x1 - x0) - shrink;
    ih = (y1 - y0) - shrink;
    if (ix0 > UINT32_MAX || iy0 > UINT32_MAX ||
        iw > UINT32_MAX || ih > UINT32_MAX)
        return 0;
    out->x = (uint32_t)ix0;
    out->y = (uint32_t)iy0;
    out->w = (uint32_t)iw;
    out->h = (uint32_t)ih;
    return 1;
}

int fx_z63_photo_roi_af_box(const FxZ63PhotoRoiRect *roi,
                            const FxZ63PhotoRoiRect *stock_af,
                            uint32_t cx, uint32_t cy, uint32_t radius,
                            FxZ63PhotoRoiRect *out_box) {
    FxZ63PhotoRoiRect inner;
    uint64_t side_minus_one;
    uint64_t side;
    uint64_t x0;
    uint64_t y0;
    if (!out_box || !fx_z63_photo_roi_af_inner(roi, stock_af, radius, &inner))
        return 0;
    if (!fx_z63_photo_roi_rect_contains(&inner, cx, cy)) return 0;
    if (!mul_u64(radius, 2u, &side_minus_one) || side_minus_one >= UINT32_MAX)
        return 0;
    side = side_minus_one + 1u;
    if ((uint64_t)cx < radius || (uint64_t)cy < radius) return 0;
    x0 = (uint64_t)cx - radius;
    y0 = (uint64_t)cy - radius;
    if (x0 + side > FX_U32_LIMIT || y0 + side > FX_U32_LIMIT) return 0;
    out_box->x = (uint32_t)x0;
    out_box->y = (uint32_t)y0;
    out_box->w = (uint32_t)side;
    out_box->h = (uint32_t)side;
    return 1;
}
