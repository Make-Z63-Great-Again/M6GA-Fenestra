#ifndef FENESTRA_Z63_PHOTO_WAVEFORM_CORE_H
#define FENESTRA_Z63_PHOTO_WAVEFORM_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Nikon Z6III g15/g17-aligned size presets + 7px top PS column-clip band. */
#define PWF_CLIP_BAND_H 7u
#define PWF_STD_W 240u
#define PWF_STD_H (128u + PWF_CLIP_BAND_H) /* 135 px */
#define PWF_LRG_W 360u
#define PWF_LRG_H (192u + PWF_CLIP_BAND_H) /* 199 px */

/* Maximum scratch capacity (sized for PWF_LRG_W). */
#define PWF_MAX_W      PWF_LRG_W
#define PWF_MAX_H      PWF_LRG_H
#define PWF_MAX_PLOT_W (PWF_LRG_W - 8u)          /* 352 px */
#define PWF_PARADE_GAP 2u
#define PWF_MAX_CH_W   ((PWF_MAX_PLOT_W - 2u * PWF_PARADE_GAP) / 3u) /* 116 px */

/* Waveform vertical bins (64 levels for tight scratch footprint). */
#define PWF_BINS 64u

/* Default 8-bit clipping thresholds (+-1 tolerance for integer YUV->RGB). */
#define PWF_CLIP_SHADOW_THR    1u
#define PWF_CLIP_HIGHLIGHT_THR 254u

typedef enum {
    PWF_MODE_OFF         = 0u,
    PWF_MODE_LUMA        = 1u,
    PWF_MODE_RGB_PARADE  = 2u,
    PWF_MODE_RGB_OVERLAY = 3u,
    PWF_MODE_COUNT       = 4u,
} PwfMode;

typedef enum {
    PWF_SIZE_STANDARD = 0u, /* 240 x 135 (incl. 7px col-clip band) */
    PWF_SIZE_LARGE    = 1u, /* 360 x 199 (incl. 7px col-clip band) */
    PWF_SIZE_COUNT    = 2u,
} PwfSize;

typedef enum {
    PWF_POS_BOTTOM_RIGHT = 0u,
    PWF_POS_BOTTOM_LEFT  = 1u,
    PWF_POS_TOP_RIGHT    = 2u,
    PWF_POS_TOP_LEFT     = 3u,
    PWF_POS_COUNT        = 4u,
} PwfPosition;

typedef enum {
    PWF_MATRIX_BT709 = 0u,
    PWF_MATRIX_BT601 = 1u,
} PwfMatrix;

typedef struct {
    PwfMode     mode;
    PwfSize     size;
    PwfPosition position;
    uint8_t     transparency; /* 1 (low/opaque) .. 3 (high/see-through); 0 -> default 2 */
    uint32_t    max_rows;     /* 0 -> auto (64 for Standard, 96 for Large) */
} PwfOptions;

typedef struct {
    const uint8_t *y_plane;
    const uint8_t *uv_plane;
    uint32_t width;
    uint32_t height;
    uint32_t y_stride;
    uint32_t uv_stride;
    uint8_t  swap_uv;       /* 0 = NV12 (U,V), 1 = NV21 (V,U) */
    uint8_t  matrix;        /* PwfMatrix */
    uint8_t  full_range;    /* 1 = 0..255 full range, 0 = 16..235 video */
    uint8_t  reserved;
} PwfFrame;

typedef struct {
    uint32_t total_samples;
    uint32_t sh_r, sh_g, sh_b;
    uint32_t hi_r, hi_g, hi_b;
    uint8_t  sh_rgb[3];     /* ACR/PS-style shadow triangle color (0,0,0 = idle) */
    uint8_t  hi_rgb[3];     /* ACR/PS-style highlight triangle color (0,0,0 = idle) */
} PwfClipInfo;

/* Caller-owned scratch buffer (~90 KiB total, zero heap allocation inside core). */
typedef struct {
    uint16_t hist_y[PWF_MAX_PLOT_W * PWF_BINS]; /* 45,056 B */
    uint16_t hist_r[PWF_MAX_CH_W * PWF_BINS];   /* 14,848 B */
    uint16_t hist_g[PWF_MAX_CH_W * PWF_BINS];   /* 14,848 B */
    uint16_t hist_b[PWF_MAX_CH_W * PWF_BINS];   /* 14,848 B */
    uint8_t  col_hi_r[PWF_MAX_PLOT_W];          /* 352 B */
    uint8_t  col_hi_g[PWF_MAX_PLOT_W];          /* 352 B */
    uint8_t  col_hi_b[PWF_MAX_PLOT_W];          /* 352 B */
    PwfClipInfo last_clip;
} PwfScratch;

void pwf_get_dimensions(PwfSize size, uint32_t *w_out, uint32_t *h_out);

void pwf_place_in_viewport(PwfPosition pos,
                           uint32_t wf_w, uint32_t wf_h,
                           uint32_t slot_w, uint32_t slot_h,
                           uint32_t margin_x, uint32_t margin_y,
                           uint32_t *ox_out, uint32_t *oy_out);

int pwf_render_rgba(const PwfFrame *frame,
                    const PwfOptions *opts,
                    PwfScratch *scratch,
                    uint8_t *out_rgba,
                    uint32_t out_stride_bytes);

void pwf_blit_slot0_yuv422(const uint8_t *src_rgba,
                           uint32_t w, uint32_t h, uint32_t src_stride,
                           uint8_t *dst_color, uint32_t color_stride,
                           uint8_t *dst_alpha, uint32_t alpha_stride,
                           uint32_t ox, uint32_t oy,
                           uint32_t slot_w, uint32_t slot_h);

void pwf_pack_yuv422(const uint8_t *src_rgba,
                     uint32_t w, uint32_t h, uint32_t src_stride,
                     uint8_t *dst_color, uint32_t color_stride,
                     uint8_t *dst_alpha, uint32_t alpha_stride);

void pwf_copy_slot0_yuv422(const uint8_t *src_color, uint32_t src_color_stride,
                           const uint8_t *src_alpha, uint32_t src_alpha_stride,
                           uint32_t w, uint32_t h,
                           uint8_t *dst_color, uint32_t dst_color_stride,
                           uint8_t *dst_alpha, uint32_t dst_alpha_stride,
                           uint32_t ox, uint32_t oy,
                           uint32_t slot_w, uint32_t slot_h);

void pwf_erase_slot0_alpha(uint8_t *dst_alpha, uint32_t alpha_stride,
                           uint32_t ox, uint32_t oy,
                           uint32_t w, uint32_t h,
                           uint32_t slot_w, uint32_t slot_h);

#ifdef __cplusplus
}
#endif

#endif /* FENESTRA_Z63_PHOTO_WAVEFORM_CORE_H */
