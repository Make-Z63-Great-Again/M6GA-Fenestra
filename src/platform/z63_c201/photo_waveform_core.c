#include "photo_waveform_core.h"

typedef struct {
    uint32_t w, h;
    uint32_t pad_l, pad_r, pad_t, pad_b;
    uint32_t clip_y0, clip_y1;
    uint32_t plot_w, plot_h;
    uint32_t ch_w;
    uint32_t box_w, box_h;
    uint32_t tri_rows;
    uint16_t bin_y0[PWF_BINS];
    uint16_t bin_y1[PWF_BINS];
} PwfLayout;

void pwf_get_dimensions(PwfSize size, uint32_t *w_out, uint32_t *h_out)
{
    if (size == PWF_SIZE_LARGE) {
        if (w_out) *w_out = PWF_LRG_W;
        if (h_out) *h_out = PWF_LRG_H;
    } else {
        if (w_out) *w_out = PWF_STD_W;
        if (h_out) *h_out = PWF_STD_H;
    }
}

static PwfLayout pwf_make_layout(PwfSize size)
{
    PwfLayout l;
    uint32_t hdr_h;
    if (size == PWF_SIZE_LARGE) {
        l.w = PWF_LRG_W; l.h = PWF_LRG_H;
        l.pad_l = 4u; l.pad_r = 4u; hdr_h = 18u; l.pad_b = 6u;
        l.box_w = 19u; l.box_h = 14u; l.tri_rows = 6u;
    } else {
        l.w = PWF_STD_W; l.h = PWF_STD_H;
        l.pad_l = 4u; l.pad_r = 4u; hdr_h = 14u; l.pad_b = 5u;
        l.box_w = 15u; l.box_h = 11u; l.tri_rows = 5u;
    }
    l.clip_y0 = hdr_h + 1u;
    l.clip_y1 = hdr_h + PWF_CLIP_BAND_H - 2u;
    l.pad_t   = hdr_h + PWF_CLIP_BAND_H;
    l.plot_w  = l.w - l.pad_l - l.pad_r;
    l.plot_h  = l.h - l.pad_t - l.pad_b;
    l.ch_w    = (l.plot_w - 2u * PWF_PARADE_GAP) / 3u;
    for (uint32_t b = 0u; b < PWF_BINS; ++b) {
        uint32_t inv = (PWF_BINS - 1u) - b;
        uint32_t y0 = l.pad_t + (inv * (l.plot_h - 1u)) / (PWF_BINS - 1u);
        uint32_t y1 = y0;
        if (b + 1u < PWF_BINS) {
            uint32_t inv1 = (PWF_BINS - 1u) - (b + 1u);
            y1 = l.pad_t + (inv1 * (l.plot_h - 1u)) / (PWF_BINS - 1u);
        }
        if (y1 < y0) { uint32_t t = y0; y0 = y1; y1 = t; }
        l.bin_y0[b] = (uint16_t)y0;
        l.bin_y1[b] = (uint16_t)y1;
    }
    return l;
}

void pwf_place_in_viewport(PwfPosition pos,
                           uint32_t wf_w, uint32_t wf_h,
                           uint32_t slot_w, uint32_t slot_h,
                           uint32_t margin_x, uint32_t margin_y,
                           uint32_t *ox_out, uint32_t *oy_out)
{
    uint32_t ox = margin_x;
    uint32_t oy = margin_y;
    if (pos == PWF_POS_TOP_RIGHT || pos == PWF_POS_BOTTOM_RIGHT)
        ox = (slot_w > wf_w + margin_x) ? (slot_w - wf_w - margin_x) : 0u;
    if (pos == PWF_POS_BOTTOM_LEFT || pos == PWF_POS_BOTTOM_RIGHT)
        oy = (slot_h > wf_h + margin_y) ? (slot_h - wf_h - margin_y) : 0u;
    if (ox_out) *ox_out = ox & ~1u;
    if (oy_out) *oy_out = oy;
}

static void pwf_zero_u16(uint16_t *p, uint32_t count)
{
    if ((((uintptr_t)p) & 7u) == 0u) {
        uint64_t *q = (uint64_t *)(void *)p;
        uint32_t words = count >> 2;
        for (uint32_t i = 0u; i < words; ++i)
            q[i] = 0u;
        for (uint32_t i = words << 2; i < count; ++i)
            p[i] = 0u;
        return;
    }
    for (uint32_t i = 0u; i < count; ++i)
        p[i] = 0u;
}

static inline uint8_t pwf_clamp_u8(int32_t v)
{
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (uint8_t)v;
}

static inline void pwf_yuv_to_rgb(uint8_t y_in, uint8_t u_in, uint8_t v_in,
                                  uint8_t matrix, uint8_t full_range,
                                  uint8_t *r_out, uint8_t *g_out, uint8_t *b_out)
{
    int32_t y = (int32_t)y_in;
    int32_t u = (int32_t)u_in - 128;
    int32_t v = (int32_t)v_in - 128;
    int32_t r, g, b;

    if (!full_range) {
        int32_t y_scaled = (y - 16) * 298;
        if (matrix == PWF_MATRIX_BT709) {
            r = (y_scaled + 459 * v + 128) >> 8;
            g = (y_scaled -  55 * u - 136 * v + 128) >> 8;
            b = (y_scaled + 541 * u + 128) >> 8;
        } else {
            r = (y_scaled + 409 * v + 128) >> 8;
            g = (y_scaled - 100 * u - 208 * v + 128) >> 8;
            b = (y_scaled + 516 * u + 128) >> 8;
        }
    } else {
        if (matrix == PWF_MATRIX_BT709) {
            r = y + ((403 * v + 128) >> 8);
            g = y - (( 48 * u + 120 * v + 128) >> 8);
            b = y + ((475 * u + 128) >> 8);
        } else {
            r = y + ((359 * v + 128) >> 8);
            g = y - (( 88 * u + 183 * v + 128) >> 8);
            b = y + ((454 * u + 128) >> 8);
        }
    }
    *r_out = pwf_clamp_u8(r);
    *g_out = pwf_clamp_u8(g);
    *b_out = pwf_clamp_u8(b);
}

static inline uint8_t pwf_density(uint32_t count, uint32_t norm_scale)
{
    if (count == 0u) return 0u;
    if (norm_scale == 0u) norm_scale = 1u;
    uint32_t v = (count * 255u) / norm_scale;
    if (v > 255u) v = 255u;
    uint32_t inv = 255u - v;
    uint32_t curved = 255u - ((inv * inv) >> 8);
    return (uint8_t)(curved < 42u ? 42u : curved);
}

#define PWF_DENS_LUT_LEN 65u

static void pwf_build_density_lut(uint8_t lut[PWF_DENS_LUT_LEN], uint32_t norm_scale)
{
    lut[0] = 0u;
    for (uint32_t c = 1u; c < PWF_DENS_LUT_LEN; ++c)
        lut[c] = pwf_density(c, norm_scale);
}

static inline uint8_t pwf_density_fast(uint32_t count, const uint8_t lut[PWF_DENS_LUT_LEN])
{
    if (count < PWF_DENS_LUT_LEN) return lut[count];
    return 255u;
}

static inline uint32_t pwf_pack_rgba_u32(uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)a << 24);
}
static inline uint8_t pwf_clip_intensity(uint32_t count, uint32_t total)
{
    if (count == 0u || total == 0u) return 0u;
    uint32_t sat = total / 100u; /* ~1% saturates to 255 */
    if (sat < 4u) sat = 4u;
    if (count >= sat) return 255u;
    uint32_t v = (count * 255u) / sat;
    uint32_t inv = 255u - v;
    uint32_t curved = 255u - ((inv * inv) >> 8);
    return (uint8_t)(70u + ((curved * 185u) >> 8));
}

static inline uint8_t *pwf_px(uint8_t *base, uint32_t stride, uint32_t x, uint32_t y)
{
    return base + (uint64_t)y * stride + (uint64_t)x * 4u;
}

static uint8_t pwf_bg_alpha(uint8_t transparency)
{
    switch (transparency) {
    case 1u: return 212u;
    case 3u: return 96u;
    default: return 160u;
    }
}

static void pwf_fill_backdrop_and_grid(uint8_t *out_rgba, uint32_t stride,
                                       const PwfLayout *l, PwfMode mode, uint8_t bg_alpha)
{
    uint8_t border_a = (uint8_t)(bg_alpha + 44u > 255u ? 255u : bg_alpha + 44u);
    uint8_t major_a  = (uint8_t)(bg_alpha + 28u > 240u ? 240u : bg_alpha + 28u);
    uint8_t minor_a  = (uint8_t)(bg_alpha > 45u ? bg_alpha - 25u : 60u);

    uint32_t border_px = pwf_pack_rgba_u32(115u, 115u, 120u, border_a);
    uint32_t bg_px     = pwf_pack_rgba_u32(14u, 14u, 17u, bg_alpha);

    for (uint32_t y = 0u; y < l->h; ++y) {
        uint8_t *row = out_rgba + (uint64_t)y * stride;
        int is_border_y = (y == 0u || y == l->h - 1u);
        if ((((uintptr_t)row) & 3u) == 0u) {
            uint32_t *row32 = (uint32_t *)(void *)row;
            if (is_border_y) {
                for (uint32_t x = 0u; x < l->w; ++x)
                    row32[x] = border_px;
            } else {
                row32[0] = border_px;
                for (uint32_t x = 1u; x + 1u < l->w; ++x)
                    row32[x] = bg_px;
                if (l->w > 1u)
                    row32[l->w - 1u] = border_px;
            }
        } else {
            for (uint32_t x = 0u; x < l->w; ++x) {
                uint8_t *p = row + x * 4u;
                int is_border = is_border_y || (x == 0u || x == l->w - 1u);
                if (is_border) {
                    p[0] = 115u; p[1] = 115u; p[2] = 120u; p[3] = border_a;
                } else {
                    p[0] = 14u; p[1] = 14u; p[2] = 17u; p[3] = bg_alpha;
                }
            }
        }
    }

    /* Dark recessed trough for per-column PS-style overexposure bars. */
    uint32_t trough_px = pwf_pack_rgba_u32(24u, 24u, 28u, 220u);
    for (uint32_t y = l->clip_y0; y <= l->clip_y1; ++y) {
        uint8_t *row = out_rgba + (uint64_t)y * stride;
        for (uint32_t x = l->pad_l; x < l->pad_l + l->plot_w; ++x) {
            uint8_t *p = row + x * 4u;
            if ((((uintptr_t)p) & 3u) == 0u) {
                *(uint32_t *)(void *)p = trough_px;
            } else {
                p[0] = 24u; p[1] = 24u; p[2] = 28u; p[3] = 220u;
            }
        }
    }

    for (uint32_t q = 0u; q <= 4u; ++q) {
        uint32_t gy = l->pad_t + ((l->plot_h - 1u) * q) / 4u;
        uint8_t alpha = (q == 0u || q == 4u) ? major_a : minor_a;
        uint8_t lum   = (q == 0u || q == 4u) ? 160u : 118u;
        for (uint32_t x = l->pad_l; x < l->pad_l + l->plot_w; ++x) {
            if ((q == 1u || q == 3u) && ((x & 3u) == 3u)) continue;
            uint8_t *p = pwf_px(out_rgba, stride, x, gy);
            p[0] = lum; p[1] = lum; p[2] = lum; p[3] = alpha;
        }
    }

    if (mode == PWF_MODE_RGB_PARADE) {
        uint32_t sep1 = l->pad_l + l->ch_w + 1u;
        uint32_t sep2 = l->pad_l + 2u * l->ch_w + PWF_PARADE_GAP + 1u;
        for (uint32_t y = l->pad_t; y < l->pad_t + l->plot_h; ++y) {
            uint8_t *p1 = pwf_px(out_rgba, stride, sep1, y);
            uint8_t *p2 = pwf_px(out_rgba, stride, sep2, y);
            p1[0] = 90u; p1[1] = 90u; p1[2] = 96u; p1[3] = major_a;
            p2[0] = 90u; p2[1] = 90u; p2[2] = 96u; p2[3] = major_a;
        }
    }
}

static void pwf_draw_clip_box(uint8_t *out_rgba, uint32_t stride,
                              const PwfLayout *l,
                              uint32_t bx, uint32_t by,
                              uint8_t cr, uint8_t cg, uint8_t cb)
{
    int active = (cr | cg | cb) != 0u;
    for (uint32_t dy = 0u; dy < l->box_h; ++dy) {
        for (uint32_t dx = 0u; dx < l->box_w; ++dx) {
            uint8_t *p = pwf_px(out_rgba, stride, bx + dx, by + dy);
            int edge = (dx == 0u || dx == l->box_w - 1u || dy == 0u || dy == l->box_h - 1u);
            if (edge) {
                p[0] = 110u; p[1] = 110u; p[2] = 118u; p[3] = 225u;
            } else {
                p[0] = 30u; p[1] = 30u; p[2] = 34u; p[3] = 220u;
            }
        }
    }

    uint32_t cx = bx + (l->box_w / 2u);
    uint32_t top_y = by + (l->box_h - l->tri_rows) / 2u;
    for (uint32_t row = 0u; row < l->tri_rows; ++row) {
        uint32_t y = top_y + row;
        uint32_t half = row;
        for (uint32_t x = cx - half; x <= cx + half; ++x) {
            uint8_t *p = pwf_px(out_rgba, stride, x, y);
            if (active) {
                p[0] = cr; p[1] = cg; p[2] = cb; p[3] = 252u;
            } else {
                p[0] = 74u; p[1] = 74u; p[2] = 80u; p[3] = 220u;
            }
        }
    }
}

static inline void pwf_blend_pixel(uint8_t *dst, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (a == 0u) return;
    uint32_t nr = (uint32_t)dst[0] + (((uint32_t)r * a) >> 8);
    uint32_t ng = (uint32_t)dst[1] + (((uint32_t)g * a) >> 8);
    uint32_t nb = (uint32_t)dst[2] + (((uint32_t)b * a) >> 8);
    uint32_t na = (uint32_t)dst[3] + a;
    dst[0] = (uint8_t)(nr > 255u ? 255u : nr);
    dst[1] = (uint8_t)(ng > 255u ? 255u : ng);
    dst[2] = (uint8_t)(nb > 255u ? 255u : nb);
    dst[3] = (uint8_t)(na > 255u ? 255u : na);
}

static void pwf_paint_channel(uint8_t *out_rgba, uint32_t stride,
                              const PwfLayout *l,
                              const uint16_t *hist, uint32_t cols, uint32_t x_off,
                              uint8_t cr, uint8_t cg, uint8_t cb,
                              const uint8_t dens_lut[PWF_DENS_LUT_LEN])
{
    for (uint32_t x = 0u; x < cols; ++x) {
        const uint16_t *col = hist + x * PWF_BINS;
        uint32_t px_x = x_off + x;
        for (uint32_t b = 0u; b < PWF_BINS; ++b) {
            uint32_t c = col[b];
            if (!c) continue;
            uint8_t d = pwf_density_fast(c, dens_lut);
            uint32_t scale = 168u + (((uint32_t)d * 87u) >> 8);
            uint8_t pr = (uint8_t)(((uint32_t)cr * scale) >> 8);
            uint8_t pg = (uint8_t)(((uint32_t)cg * scale) >> 8);
            uint8_t pb = (uint8_t)(((uint32_t)cb * scale) >> 8);
            if (d > 235u) {
                uint8_t boost = (uint8_t)((d - 235u) * 2u);
                pr = pwf_clamp_u8((int32_t)pr + boost);
                pg = pwf_clamp_u8((int32_t)pg + boost);
                pb = pwf_clamp_u8((int32_t)pb + boost);
            }
            uint32_t y0 = l->bin_y0[b];
            uint32_t y1 = l->bin_y1[b];
            for (uint32_t y = y0; y <= y1; ++y)
                pwf_blend_pixel(pwf_px(out_rgba, stride, px_x, y), pr, pg, pb, d);
        }
    }
}

static inline void pwf_update_clip(PwfClipInfo *ci, uint8_t r, uint8_t g, uint8_t b)
{
    ci->total_samples++;
    if (r <= PWF_CLIP_SHADOW_THR) ci->sh_r++;
    if (g <= PWF_CLIP_SHADOW_THR) ci->sh_g++;
    if (b <= PWF_CLIP_SHADOW_THR) ci->sh_b++;
    if (r >= PWF_CLIP_HIGHLIGHT_THR) ci->hi_r++;
    if (g >= PWF_CLIP_HIGHLIGHT_THR) ci->hi_g++;
    if (b >= PWF_CLIP_HIGHLIGHT_THR) ci->hi_b++;
}

static void pwf_zero_u8(uint8_t *p, uint32_t count)
{
    for (uint32_t i = 0u; i < count; ++i)
        p[i] = 0u;
}

static inline uint8_t pwf_col_clip_intensity(uint32_t count, uint32_t max_rows)
{
    if (count == 0u || max_rows == 0u) return 0u;
    /* Saturate brightly once >= 4% of sampled rows in this column clip. */
    uint32_t v = (count * 25u * 255u) / max_rows;
    if (v > 255u) v = 255u;
    uint32_t inv = 255u - v;
    uint32_t curved = 255u - ((inv * inv) >> 8);
    return (uint8_t)(95u + ((curved * 160u + 255u) >> 8));
}

static inline uint32_t pwf_col_clip_height(uint32_t count, uint32_t max_rows, uint32_t max_bh)
{
    if (count == 0u || max_rows == 0u || max_bh == 0u) return 0u;
    /* Full bar height once >= 12% of sampled rows in this column clip. */
    uint32_t scaled = (count * 100u * max_bh + max_rows * 6u) / (max_rows * 12u);
    if (scaled < 1u) scaled = 1u;
    if (scaled > max_bh) scaled = max_bh;
    return scaled;
}

static inline void pwf_paint_col_bar(uint8_t *out_rgba, uint32_t stride,
                                     const PwfLayout *l, uint32_t x,
                                     uint8_t r, uint8_t g, uint8_t b,
                                     uint32_t bh)
{
    if (bh == 0u) return;
    uint32_t y_start = (l->clip_y1 + 1u >= bh) ? (l->clip_y1 + 1u - bh) : l->clip_y0;
    if (y_start < l->clip_y0) y_start = l->clip_y0;
    uint32_t px = pwf_pack_rgba_u32(r, g, b, 255u);
    for (uint32_t y = y_start; y <= l->clip_y1; ++y) {
        uint8_t *p = pwf_px(out_rgba, stride, x, y);
        if ((((uintptr_t)p) & 3u) == 0u) {
            *(uint32_t *)(void *)p = px;
        } else {
            p[0] = r; p[1] = g; p[2] = b; p[3] = 255u;
        }
    }
}

static void pwf_draw_col_clips(uint8_t *out_rgba, uint32_t stride,
                               const PwfLayout *l, PwfMode mode,
                               const PwfScratch *sc, uint32_t max_rows)
{
    uint32_t max_bh = l->clip_y1 - l->clip_y0 + 1u;
    if (mode == PWF_MODE_LUMA) {
        for (uint32_t c = 0u; c < l->plot_w; ++c) {
            uint32_t cr = sc->col_hi_r[c];
            uint32_t cg = sc->col_hi_g[c];
            uint32_t cb = sc->col_hi_b[c];
            uint32_t cm = cr >= cg ? (cr >= cb ? cr : cb) : (cg >= cb ? cg : cb);
            if (!cm) continue;
            uint32_t bh = pwf_col_clip_height(cm, max_rows, max_bh);
            pwf_paint_col_bar(out_rgba, stride, l, l->pad_l + c,
                              pwf_col_clip_intensity(cr, max_rows),
                              pwf_col_clip_intensity(cg, max_rows),
                              pwf_col_clip_intensity(cb, max_rows),
                              bh);
        }
    } else if (mode == PWF_MODE_RGB_PARADE) {
        for (uint32_t c = 0u; c < l->ch_w; ++c) {
            uint32_t cr = sc->col_hi_r[c];
            uint32_t cg = sc->col_hi_g[c];
            uint32_t cb = sc->col_hi_b[c];
            if (cr) {
                pwf_paint_col_bar(out_rgba, stride, l, l->pad_l + c,
                                  pwf_col_clip_intensity(cr, max_rows), 48u, 44u,
                                  pwf_col_clip_height(cr, max_rows, max_bh));
            }
            if (cg) {
                pwf_paint_col_bar(out_rgba, stride, l, l->pad_l + l->ch_w + PWF_PARADE_GAP + c,
                                  48u, pwf_col_clip_intensity(cg, max_rows), 68u,
                                  pwf_col_clip_height(cg, max_rows, max_bh));
            }
            if (cb) {
                pwf_paint_col_bar(out_rgba, stride, l,
                                  l->pad_l + 2u * (l->ch_w + PWF_PARADE_GAP) + c,
                                  60u, 140u, pwf_col_clip_intensity(cb, max_rows),
                                  pwf_col_clip_height(cb, max_rows, max_bh));
            }
        }
    } else {
        for (uint32_t c = 0u; c < l->ch_w; ++c) {
            uint32_t cr = sc->col_hi_r[c];
            uint32_t cg = sc->col_hi_g[c];
            uint32_t cb = sc->col_hi_b[c];
            uint32_t cm = cr >= cg ? (cr >= cb ? cr : cb) : (cg >= cb ? cg : cb);
            if (!cm) continue;
            uint8_t ir = pwf_col_clip_intensity(cr, max_rows);
            uint8_t ig = pwf_col_clip_intensity(cg, max_rows);
            uint8_t ib = pwf_col_clip_intensity(cb, max_rows);
            uint32_t bh = pwf_col_clip_height(cm, max_rows, max_bh);
            uint32_t dx0 = l->pad_l + c * 3u;
            for (uint32_t s = 0u; s < 3u && dx0 + s < l->pad_l + l->plot_w; ++s)
                pwf_paint_col_bar(out_rgba, stride, l, dx0 + s, ir, ig, ib, bh);
        }
    }
}

static void pwf_finalize_clips(PwfClipInfo *ci, uint8_t *out_rgba, uint32_t stride, const PwfLayout *l)
{
    ci->sh_rgb[0] = pwf_clip_intensity(ci->sh_r, ci->total_samples);
    ci->sh_rgb[1] = pwf_clip_intensity(ci->sh_g, ci->total_samples);
    ci->sh_rgb[2] = pwf_clip_intensity(ci->sh_b, ci->total_samples);
    ci->hi_rgb[0] = pwf_clip_intensity(ci->hi_r, ci->total_samples);
    ci->hi_rgb[1] = pwf_clip_intensity(ci->hi_g, ci->total_samples);
    ci->hi_rgb[2] = pwf_clip_intensity(ci->hi_b, ci->total_samples);

    pwf_draw_clip_box(out_rgba, stride, l, 2u, 2u,
                      ci->sh_rgb[0], ci->sh_rgb[1], ci->sh_rgb[2]);
    pwf_draw_clip_box(out_rgba, stride, l, l->w - l->box_w - 2u, 2u,
                      ci->hi_rgb[0], ci->hi_rgb[1], ci->hi_rgb[2]);
}

int pwf_render_rgba(const PwfFrame *frame,
                    const PwfOptions *opts,
                    PwfScratch *scratch,
                    uint8_t *out_rgba,
                    uint32_t out_stride_bytes)
{
    if (!frame || !opts || !frame->y_plane || !scratch || !out_rgba) return -1;
    if (frame->width < 2u || frame->height < 2u) return -1;
    if (frame->y_stride < frame->width) return -1;
    if (opts->mode == PWF_MODE_OFF) return 0;

    PwfLayout l = pwf_make_layout(opts->size);
    if (out_stride_bytes < l.w * 4u) return -1;

    int need_uv = (opts->mode == PWF_MODE_RGB_PARADE || opts->mode == PWF_MODE_RGB_OVERLAY);
    if (need_uv) {
        if (!frame->uv_plane || frame->uv_stride < (frame->width & ~1u)) return -1;
    }

    int have_uv = (frame->uv_plane != 0 && frame->uv_stride >= (frame->width & ~1u));
    uint32_t max_rows = opts->max_rows;
    if (max_rows == 0u) max_rows = (opts->size == PWF_SIZE_LARGE) ? 48u : 32u;
    if (max_rows > frame->height) max_rows = frame->height;

    uint8_t bg_alpha = pwf_bg_alpha(opts->transparency);
    pwf_fill_backdrop_and_grid(out_rgba, out_stride_bytes, &l, opts->mode, bg_alpha);

    PwfClipInfo *ci = &scratch->last_clip;
    ci->total_samples = 0u;
    ci->sh_r = ci->sh_g = ci->sh_b = 0u;
    ci->hi_r = ci->hi_g = ci->hi_b = 0u;

    uint32_t norm_scale = max_rows / 4u;
    if (norm_scale < 4u) norm_scale = 4u;
    uint8_t dens_lut[PWF_DENS_LUT_LEN];
    pwf_build_density_lut(dens_lut, norm_scale);

    if (opts->mode == PWF_MODE_LUMA) {
        pwf_zero_u16(scratch->hist_y, l.plot_w * PWF_BINS);
        pwf_zero_u8(scratch->col_hi_r, l.plot_w);
        pwf_zero_u8(scratch->col_hi_g, l.plot_w);
        pwf_zero_u8(scratch->col_hi_b, l.plot_w);
        uint32_t dx_fp = (uint32_t)(((uint64_t)frame->width << 16) / l.plot_w);
        for (uint32_t ry = 0u; ry < max_rows; ++ry) {
            uint32_t sy = (uint32_t)(((uint64_t)ry * frame->height) / max_rows);
            const uint8_t *yrow = frame->y_plane + (uint64_t)sy * frame->y_stride;
            const uint8_t *uvrow = have_uv
                ? (frame->uv_plane + (uint64_t)(sy >> 1) * frame->uv_stride) : 0;
            uint32_t fx = 0u;
            for (uint32_t col = 0u; col < l.plot_w; ++col, fx += dx_fp) {
                uint32_t sx = fx >> 16;
                if (sx >= frame->width) sx = frame->width - 1u;
                uint8_t yv = yrow[sx];
                uint32_t bin = (uint32_t)yv >> 2;
                scratch->hist_y[col * PWF_BINS + bin]++;
                uint8_t r, g, b;
                if (uvrow) {
                    uint32_t uv_x = (sx & ~1u);
                    uint8_t c0 = uvrow[uv_x], c1 = uvrow[uv_x + 1u];
                    uint8_t u = frame->swap_uv ? c1 : c0;
                    uint8_t v = frame->swap_uv ? c0 : c1;
                    pwf_yuv_to_rgb(yv, u, v, frame->matrix, frame->full_range, &r, &g, &b);
                } else {
                    r = g = b = yv;
                }
                if (r >= PWF_CLIP_HIGHLIGHT_THR && scratch->col_hi_r[col] < 255u) scratch->col_hi_r[col]++;
                if (g >= PWF_CLIP_HIGHLIGHT_THR && scratch->col_hi_g[col] < 255u) scratch->col_hi_g[col]++;
                if (b >= PWF_CLIP_HIGHLIGHT_THR && scratch->col_hi_b[col] < 255u) scratch->col_hi_b[col]++;
                pwf_update_clip(ci, r, g, b);
            }
        }
        pwf_paint_channel(out_rgba, out_stride_bytes, &l,
                          scratch->hist_y, l.plot_w, l.pad_l,
                          235u, 240u, 238u, dens_lut);
        pwf_draw_col_clips(out_rgba, out_stride_bytes, &l, opts->mode, scratch, max_rows);
        pwf_finalize_clips(ci, out_rgba, out_stride_bytes, &l);
        return 0;
    }

    pwf_zero_u16(scratch->hist_r, l.ch_w * PWF_BINS);
    pwf_zero_u16(scratch->hist_g, l.ch_w * PWF_BINS);
    pwf_zero_u16(scratch->hist_b, l.ch_w * PWF_BINS);
    pwf_zero_u8(scratch->col_hi_r, l.ch_w);
    pwf_zero_u8(scratch->col_hi_g, l.ch_w);
    pwf_zero_u8(scratch->col_hi_b, l.ch_w);
    uint32_t dx_ch_fp = (uint32_t)(((uint64_t)frame->width << 16) / l.ch_w);
    for (uint32_t ry = 0u; ry < max_rows; ++ry) {
        uint32_t sy = (uint32_t)(((uint64_t)ry * frame->height) / max_rows);
        const uint8_t *yrow = frame->y_plane + (uint64_t)sy * frame->y_stride;
        const uint8_t *uvrow = frame->uv_plane + (uint64_t)(sy >> 1) * frame->uv_stride;
        uint32_t fx = 0u;
        for (uint32_t col = 0u; col < l.ch_w; ++col, fx += dx_ch_fp) {
            uint32_t sx = fx >> 16;
            if (sx >= frame->width) sx = frame->width - 1u;
            uint32_t uv_x = (sx & ~1u);
            uint8_t c0 = uvrow[uv_x];
            uint8_t c1 = uvrow[uv_x + 1u];
            uint8_t u = frame->swap_uv ? c1 : c0;
            uint8_t v = frame->swap_uv ? c0 : c1;
            uint8_t r, g, b;
            pwf_yuv_to_rgb(yrow[sx], u, v, frame->matrix, frame->full_range, &r, &g, &b);
            pwf_update_clip(ci, r, g, b);
            if (r >= PWF_CLIP_HIGHLIGHT_THR && scratch->col_hi_r[col] < 255u) scratch->col_hi_r[col]++;
            if (g >= PWF_CLIP_HIGHLIGHT_THR && scratch->col_hi_g[col] < 255u) scratch->col_hi_g[col]++;
            if (b >= PWF_CLIP_HIGHLIGHT_THR && scratch->col_hi_b[col] < 255u) scratch->col_hi_b[col]++;
            uint32_t base = col * PWF_BINS;
            scratch->hist_r[base + ((uint32_t)r >> 2)]++;
            scratch->hist_g[base + ((uint32_t)g >> 2)]++;
            scratch->hist_b[base + ((uint32_t)b >> 2)]++;
        }
    }

    if (opts->mode == PWF_MODE_RGB_PARADE) {
        pwf_paint_channel(out_rgba, out_stride_bytes, &l,
                          scratch->hist_r, l.ch_w, l.pad_l,
                          255u, 72u, 64u, dens_lut);
        pwf_paint_channel(out_rgba, out_stride_bytes, &l,
                          scratch->hist_g, l.ch_w, l.pad_l + l.ch_w + PWF_PARADE_GAP,
                          72u, 255u, 96u, dens_lut);
        pwf_paint_channel(out_rgba, out_stride_bytes, &l,
                          scratch->hist_b, l.ch_w, l.pad_l + 2u * (l.ch_w + PWF_PARADE_GAP),
                          72u, 148u, 255u, dens_lut);
    } else {
        for (uint32_t col = 0u; col < l.ch_w; ++col) {
            uint32_t dx0 = l.pad_l + col * 3u;
            uint32_t base = col * PWF_BINS;
            for (uint32_t b = 0u; b < PWF_BINS; ++b) {
                uint8_t dr = pwf_density_fast(scratch->hist_r[base + b], dens_lut);
                uint8_t dg = pwf_density_fast(scratch->hist_g[base + b], dens_lut);
                uint8_t db = pwf_density_fast(scratch->hist_b[base + b], dens_lut);
                uint8_t dm = dr >= dg ? (dr >= db ? dr : db) : (dg >= db ? dg : db);
                if (!dm) continue;
                uint8_t nr = (uint8_t)(((uint32_t)dr * 255u) / dm);
                uint8_t ng = (uint8_t)(((uint32_t)dg * 255u) / dm);
                uint8_t nb = (uint8_t)(((uint32_t)db * 255u) / dm);
                uint32_t y0 = l.bin_y0[b];
                uint32_t y1 = l.bin_y1[b];
                for (uint32_t y = y0; y <= y1; ++y) {
                    for (uint32_t s = 0u; s < 3u && dx0 + s < l.pad_l + l.plot_w; ++s) {
                        uint8_t *p = pwf_px(out_rgba, out_stride_bytes, dx0 + s, y);
                        pwf_blend_pixel(p, nr, ng, nb, dm);
                    }
                }
            }
        }
    }

    pwf_draw_col_clips(out_rgba, out_stride_bytes, &l, opts->mode, scratch, max_rows);
    pwf_finalize_clips(ci, out_rgba, out_stride_bytes, &l);
    return 0;
}

static inline uint8_t pwf_luma_rgb(const uint8_t *p)
{
    return (uint8_t)((77u * p[0] + 150u * p[1] + 29u * p[2] + 128u) >> 8);
}

void pwf_blit_slot0_yuv422(const uint8_t *src_rgba,
                           uint32_t w, uint32_t h, uint32_t src_stride,
                           uint8_t *dst_color, uint32_t color_stride,
                           uint8_t *dst_alpha, uint32_t alpha_stride,
                           uint32_t ox, uint32_t oy,
                           uint32_t slot_w, uint32_t slot_h)
{
    if (!src_rgba || !dst_color || !dst_alpha) return;
    ox &= ~1u;
    if (ox >= slot_w || oy >= slot_h) return;
    uint32_t ye = (oy + h > slot_h) ? (slot_h - oy) : h;
    uint32_t xe = (ox + w > slot_w) ? ((slot_w - ox) & ~1u) : (w & ~1u);
    for (uint32_t y = 0u; y < ye; ++y) {
        const uint8_t *row = src_rgba + (uint64_t)y * src_stride;
        uint8_t *dc = dst_color + (uint64_t)(oy + y) * color_stride + (uint64_t)ox * 2u;
        uint8_t *da = dst_alpha + (uint64_t)(oy + y) * alpha_stride + ox;
        for (uint32_t x = 0u; x + 1u < xe; x += 2u) {
            const uint8_t *p0 = row + x * 4u;
            const uint8_t *p1 = p0 + 4u;
            uint8_t a0 = p0[3], a1 = p1[3];
            uint8_t *c = dc + x * 2u;
            uint8_t *a = da + x;
            if (!a0 && !a1) {
                a[0] = 0u; a[1] = 0u;
                continue;
            }
            int32_t r, g, b;
            if (a0 && a1) {
                r = (p0[0] + p1[0]) >> 1;
                g = (p0[1] + p1[1]) >> 1;
                b = (p0[2] + p1[2]) >> 1;
                c[0] = pwf_luma_rgb(p0);
                c[1] = pwf_luma_rgb(p1);
            } else if (a0) {
                r = p0[0]; g = p0[1]; b = p0[2];
                c[0] = pwf_luma_rgb(p0);
                c[1] = 0u;
            } else {
                r = p1[0]; g = p1[1]; b = p1[2];
                c[0] = 0u;
                c[1] = pwf_luma_rgb(p1);
            }
            c[2] = (uint8_t)((32768 - 43 * r - 85 * g + 128 * b) >> 8);
            c[3] = (uint8_t)((32768 + 128 * r - 107 * g - 21 * b) >> 8);
            a[0] = a0;
            a[1] = a1;
        }
    }
}

static void pwf_copy_row_fast(uint8_t *dst, const uint8_t *src, uint32_t bytes)
{
    uintptr_t both = (uintptr_t)dst | (uintptr_t)src;
    if ((both & 7u) == 0u) {
        uint64_t *d = (uint64_t *)(void *)dst;
        const uint64_t *s = (const uint64_t *)(const void *)src;
        uint32_t n = bytes >> 3;
        for (uint32_t i = 0u; i < n; ++i)
            d[i] = s[i];
        uint32_t rem = n << 3;
        for (uint32_t i = rem; i < bytes; ++i)
            dst[i] = src[i];
    } else if ((both & 3u) == 0u) {
        uint32_t *d = (uint32_t *)(void *)dst;
        const uint32_t *s = (const uint32_t *)(const void *)src;
        uint32_t n = bytes >> 2;
        for (uint32_t i = 0u; i < n; ++i)
            d[i] = s[i];
        uint32_t rem = n << 2;
        for (uint32_t i = rem; i < bytes; ++i)
            dst[i] = src[i];
    } else {
        for (uint32_t i = 0u; i < bytes; ++i)
            dst[i] = src[i];
    }
}

void pwf_pack_yuv422(const uint8_t *src_rgba,
                     uint32_t w, uint32_t h, uint32_t src_stride,
                     uint8_t *dst_color, uint32_t color_stride,
                     uint8_t *dst_alpha, uint32_t alpha_stride)
{
    if (!src_rgba || !dst_color || !dst_alpha) return;
    pwf_blit_slot0_yuv422(src_rgba, w, h, src_stride,
                          dst_color, color_stride, dst_alpha, alpha_stride,
                          0u, 0u, w, h);
}

void pwf_copy_slot0_yuv422(const uint8_t *src_color, uint32_t src_color_stride,
                           const uint8_t *src_alpha, uint32_t src_alpha_stride,
                           uint32_t w, uint32_t h,
                           uint8_t *dst_color, uint32_t dst_color_stride,
                           uint8_t *dst_alpha, uint32_t dst_alpha_stride,
                           uint32_t ox, uint32_t oy,
                           uint32_t slot_w, uint32_t slot_h)
{
    if (!src_color || !src_alpha || !dst_color || !dst_alpha) return;
    ox &= ~1u;
    if (ox >= slot_w || oy >= slot_h) return;
    uint32_t ye = (oy + h > slot_h) ? (slot_h - oy) : h;
    uint32_t xe = (ox + w > slot_w) ? ((slot_w - ox) & ~1u) : (w & ~1u);
    uint32_t cbytes = xe * 2u;
    for (uint32_t y = 0u; y < ye; ++y) {
        const uint8_t *sc = src_color + (uint64_t)y * src_color_stride;
        const uint8_t *sa = src_alpha + (uint64_t)y * src_alpha_stride;
        uint8_t *dc = dst_color + (uint64_t)(oy + y) * dst_color_stride + (uint64_t)ox * 2u;
        uint8_t *da = dst_alpha + (uint64_t)(oy + y) * dst_alpha_stride + ox;
        pwf_copy_row_fast(dc, sc, cbytes);
        pwf_copy_row_fast(da, sa, xe);
    }
}

void pwf_erase_slot0_alpha(uint8_t *dst_alpha, uint32_t alpha_stride,
                           uint32_t ox, uint32_t oy,
                           uint32_t w, uint32_t h,
                           uint32_t slot_w, uint32_t slot_h)
{
    if (!dst_alpha) return;
    ox &= ~1u;
    if (ox >= slot_w || oy >= slot_h) return;
    uint32_t ye = (oy + h > slot_h) ? (slot_h - oy) : h;
    uint32_t xe = (ox + w > slot_w) ? ((slot_w - ox) & ~1u) : (w & ~1u);
    for (uint32_t y = 0u; y < ye; ++y) {
        uint8_t *da = dst_alpha + (uint64_t)(oy + y) * alpha_stride + ox;
        for (uint32_t x = 0u; x < xe; ++x) {
            da[x] = 0u;
#if defined(__aarch64__)
            __asm__ volatile("" : : : "memory");
#endif
        }
    }
}
