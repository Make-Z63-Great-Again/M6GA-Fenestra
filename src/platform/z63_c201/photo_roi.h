#ifndef FENESTRA_Z63_PHOTO_ROI_H
#define FENESTRA_Z63_PHOTO_ROI_H

#include <stdint.h>

/* Z6III C2.01 FX L single SDR JPEG visible window and sensor-base origin. */
#define FX_Z63_PHOTO_ROI_FX_L_W UINT32_C(6048)
#define FX_Z63_PHOTO_ROI_FX_L_H UINT32_C(4032)
#define FX_Z63_PHOTO_ROI_FX_BASE_W UINT32_C(6064)
#define FX_Z63_PHOTO_ROI_FX_BASE_H UINT32_C(4040)
#define FX_Z63_PHOTO_ROI_FX_BASE_X UINT32_C(8)
#define FX_Z63_PHOTO_ROI_FX_BASE_Y UINT32_C(4)
#define FX_Z63_PHOTO_ROI_RATIO_239_NUM UINT32_C(239)
#define FX_Z63_PHOTO_ROI_RATIO_239_DEN UINT32_C(100)
#define FX_Z63_PHOTO_ROI_RATIO_6524_NUM UINT32_C(65)
#define FX_Z63_PHOTO_ROI_RATIO_6524_DEN UINT32_C(24)
#define FX_Z63_PHOTO_ROI_ALIGN UINT32_C(8)
#define FX_Z63_PHOTO_ROI_CFA_ALIGN UINT32_C(2)

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h; /* half-open [x, x+w) x [y, y+h) */
} FxZ63PhotoRoiRect;

/* Volatile-only selector, deliberately separate from stock ImageFrame
 * values: 0x07000501 accepts only 0 FX, 1 DX, 4 16:9 and 8 1:1. */
typedef enum {
    FX_Z63_PHOTO_ROI_AREA_FX = 0,
    FX_Z63_PHOTO_ROI_AREA_DX = 1,
    FX_Z63_PHOTO_ROI_AREA_169 = 2,
    FX_Z63_PHOTO_ROI_AREA_11 = 3,
    FX_Z63_PHOTO_ROI_AREA_239 = 4,
    FX_Z63_PHOTO_ROI_AREA_6524 = 5
} FxZ63PhotoRoiArea;

typedef struct {
    uint32_t full_w;
    uint32_t full_h;
    uint32_t hsub;
    uint32_t vsub;
    uint32_t bytes_per_sample;
    uint64_t pitch;
    uint64_t offset;
    uint64_t capacity;
} FxZ63PhotoRoiPlane;

typedef struct {
    uint64_t first;
    uint64_t end; /* one past the last visible byte */
    uint64_t row_bytes;
} FxZ63PhotoRoiSpan;

int fx_z63_photo_roi_in_bounds(uint32_t full_w, uint32_t full_h,
                               const FxZ63PhotoRoiRect *roi);
int fx_z63_photo_roi_aligned(const FxZ63PhotoRoiRect *roi, uint32_t align);
int fx_z63_photo_roi_ratio_ok(const FxZ63PhotoRoiRect *roi,
                              uint32_t ratio_num, uint32_t ratio_den,
                              uint32_t align);
int fx_z63_photo_roi_valid(uint32_t full_w, uint32_t full_h,
                           const FxZ63PhotoRoiRect *roi,
                           uint32_t ratio_num, uint32_t ratio_den,
                           uint32_t align);
int fx_z63_photo_roi_fit(uint32_t full_w, uint32_t full_h,
                         uint32_t ratio_num, uint32_t ratio_den,
                         uint32_t align, FxZ63PhotoRoiRect *out);
int fx_z63_photo_roi_area(FxZ63PhotoRoiArea area, uint32_t full_w, uint32_t full_h,
                          FxZ63PhotoRoiRect *out);

/* Source and destination storage must be disjoint. */
int fx_z63_photo_roi_copy_plane(const FxZ63PhotoRoiRect *roi,
                                const FxZ63PhotoRoiPlane *plane,
                                const uint8_t *src, uint8_t *dst,
                                uint64_t dst_pitch, uint64_t dst_capacity);

int fx_z63_photo_roi_plane_span(const FxZ63PhotoRoiRect *roi,
                                const FxZ63PhotoRoiPlane *plane,
                                FxZ63PhotoRoiSpan *out);

int fx_z63_photo_roi_rect_contains(const FxZ63PhotoRoiRect *rect,
                                   uint32_t x, uint32_t y);
int fx_z63_photo_roi_view_to_source(const FxZ63PhotoRoiRect *roi,
                                    const FxZ63PhotoRoiRect *view,
                                    uint32_t u, uint32_t v,
                                    uint32_t *sx, uint32_t *sy);
int fx_z63_photo_roi_source_to_view(const FxZ63PhotoRoiRect *roi,
                                    const FxZ63PhotoRoiRect *view,
                                    uint32_t sx, uint32_t sy,
                                    uint32_t *u, uint32_t *v);
int fx_z63_photo_roi_af_inner(const FxZ63PhotoRoiRect *roi,
                              const FxZ63PhotoRoiRect *stock_af,
                              uint32_t radius, FxZ63PhotoRoiRect *out);
int fx_z63_photo_roi_af_box(const FxZ63PhotoRoiRect *roi,
                            const FxZ63PhotoRoiRect *stock_af,
                            uint32_t cx, uint32_t cy, uint32_t radius,
                            FxZ63PhotoRoiRect *out_box);

#endif
