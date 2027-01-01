/* camera.photo.tools v2 Route B production hooks (JPEG/HEIF/LV/AF). */
#include "photo_tools_internal.h"

#if FX_Z63_ROUTE_B_PRODUCTION
#include "photo_descriptor.h"

static uint16_t rb_rd16(const void *base, size_t off)
{
    uint16_t v = 0u;
    memcpy(&v, (const uint8_t *)base + off, sizeof(v));
    return v;
}
static uint32_t rb_rd32(const void *base, size_t off)
{
    uint32_t v = 0u;
    memcpy(&v, (const uint8_t *)base + off, sizeof(v));
    return v;
}
static uint64_t rb_rd64(const void *base, size_t off)
{
    uint64_t v = 0u;
    memcpy(&v, (const uint8_t *)base + off, sizeof(v));
    return v;
}
static void rb_wr16(void *base, size_t off, uint16_t v)
{
    memcpy((uint8_t *)base + off, &v, sizeof(v));
}
static void rb_wr64(void *base, size_t off, uint64_t v)
{
    memcpy((uint8_t *)base + off, &v, sizeof(v));
}

static uint64_t rb_stock_jpeg(uint64_t ch, uint64_t req)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t, uint64_t))(uintptr_t)Z63_PT_RB_STOCK_JPEG)(ch, req);
#else
    extern uint64_t fx_z63_photo_routeb_stock_jpeg(uint64_t, uint64_t);
    return fx_z63_photo_routeb_stock_jpeg(ch, req);
#endif
}
static uint64_t rb_stock_heif(uint64_t req, uint64_t cb)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t, uint64_t))(uintptr_t)Z63_PT_RB_STOCK_HEIF)(req, cb);
#else
    extern uint64_t fx_z63_photo_routeb_stock_heif(uint64_t, uint64_t);
    return fx_z63_photo_routeb_stock_heif(req, cb);
#endif
}
static uint32_t rb_stock_lv(uint64_t sess, uint64_t out)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint32_t (*)(uint64_t, uint64_t))(uintptr_t)Z63_PT_RB_STOCK_LV)(sess, out);
#else
    extern uint32_t fx_z63_photo_routeb_stock_lv(uint64_t, uint64_t);
    return fx_z63_photo_routeb_stock_lv(sess, out);
#endif
}
static uint64_t rb_stock_af(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3, uint64_t x4)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    return ((uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))(uintptr_t)Z63_PT_RB_STOCK_AF)(a0, a1, a2, a3, x4);
#else
    extern uint64_t fx_z63_photo_routeb_stock_af(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
    return fx_z63_photo_routeb_stock_af(a0, a1, a2, a3, x4);
#endif
}

static void rb_stage_mark(uint32_t stage)
{
    atomic_fetch_or_explicit(&fx_z63_pt_state.wide_stage, stage, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_rollback, 0u, memory_order_release);
}
static void rb_runtime_fail(uint32_t stage)
{
    atomic_store_explicit(&fx_z63_pt_state.wide_failed_stage, stage, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_rollback, 1u, memory_order_release);
}

static int rb_combo_allowed(uint32_t combo)
{
    /* 3 = compressed only, 0 = NEF plus compressed. Never touch a RAW-only job. */
    return combo == 3u || (combo == 0u && fx_z63_pt_state.raw_uncropped);
}

static int rb_selected(FxZ63PhotoToolsRouteB *out)
{
    return pt_i_active_crop(out) && fx_z63_photo_tools_admitted() &&
           !fx_z63_photo_tools_record_busy() && fx_z63_photo_tools_release_mode() <= 2u &&
           pt_i_full_fx() && rb_combo_allowed(pt_i_setting_get(Z63_PT_KEY_QUALITY)) &&
           fx_z63_photo_tools_menu_preimage_ok() && fx_z63_photo_tools_routeb_preimage_ok();
}

static int rb_job_context(uint64_t job, uint64_t primary, uint64_t file,
                          uint32_t fmt, uint64_t descriptor)
{
    const uint8_t *k = (const uint8_t *)(uintptr_t)job;
    if (!job || !primary || !file || descriptor != primary + 0x30u)
        return 0;
    if (rb_rd64(k, 0x600u) != primary || rb_rd64(k, 0x620u) != file || !rb_rd64(k, 0x710u))
        return 0;
    const uint8_t *c = (const uint8_t *)(uintptr_t)rb_rd64(k, 0x710u);
    if (rb_rd32(c, 0x26cu) != FX_Z63_PHOTO_TOOLS_AREA_FX ||
        rb_rd32(c, 0x2fcu) != fmt ||
        !rb_combo_allowed(rb_rd32(c, FX_Z63_PHOTO_CTX_COMBO_OFFSET)) ||
        c[0x71u] != 0u || rb_rd32(c, 0x2578u) == 0x11u)
        return 0;
    rb_stage_mark(FX_Z63_WIDE_STAGE_SHOT_RECORD);
    return 1;
}

/* Both C2.01 queues copy the 40-byte descriptor before submitting work.
 * Keep both original 4:2:2 planes alive in their original owner. */
static int rb_prepare(uint32_t fmt, const void *source,
                      const FxZ63PhotoToolsRouteB *cfg, FxPhotoDescriptor *d)
{
    memcpy(d, source, sizeof(*d));
    if (d->type != 1u || d->format != (fmt == FX_Z63_ROUTE_B_HEIF ? 3u : 0u) ||
        d->w != FX_Z63_PHOTO_ROI_FX_L_W || d->h != FX_Z63_PHOTO_ROI_FX_L_H ||
        d->in_w != d->w || d->in_h != d->h ||
        ((d->in_x || d->in_y) && (d->in_x != FX_Z63_PHOTO_ROI_FX_BASE_X ||
                                   d->in_y != FX_Z63_PHOTO_ROI_FX_BASE_Y)))
        return 0;
    const uint32_t row = d->format ? d->w * 3u / 2u : d->w;
    if (d->y_stride != ((row + 31u) & ~31u) || d->c_stride != d->y_stride)
        return 0;
    const uint64_t span = (uint64_t)d->y_stride * d->h;
    if (((d->y | d->c) & 15u) || !picture_memory(d->y, span) || !picture_memory(d->c, span) ||
        (d->y < d->c + span && d->c < d->y + span)) return 0;
    d->y += (uint64_t)cfg->roi_y * d->y_stride;
    d->c += (uint64_t)cfg->roi_y * d->c_stride;
    d->h = d->in_h = (uint16_t)cfg->roi_h;
    d->in_x = d->in_y = 0u;
    return 1;
}

uint64_t fx_z63_photo_tools_routeb_jpeg(uint64_t channel, uint64_t request,
                                        uint64_t job, uint64_t primary, uint64_t file)
{
    FxZ63PhotoToolsRouteB cfg;
    if (!request || !rb_selected(&cfg))
        return rb_stock_jpeg(channel, request);
    uint8_t *req = (uint8_t *)(uintptr_t)request;
    const uint64_t original = rb_rd64(req, 0x08u);
    if (!original || !job || !primary || !file ||
        !rb_rd64((const void *)(uintptr_t)job, 0u) ||
        rb_rd64(req, 0x10u) != file + 0x38u ||
        !rb_job_context(job, primary, file, FX_Z63_ROUTE_B_JPEG, original)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_SHOT_RECORD);
        return rb_stock_jpeg(channel, request);
    }
    FxPhotoDescriptor copy;
    if (!rb_prepare(FX_Z63_ROUTE_B_JPEG, (const void *)(uintptr_t)original, &cfg, &copy)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
        return rb_stock_jpeg(channel, request);
    }
    rb_wr64(req, 0x08u, (uint64_t)(uintptr_t)&copy);
    rb_stage_mark(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
    const uint64_t result = rb_stock_jpeg(channel, request);
    rb_wr64(req, 0x08u, original);
    return result;
}

uint64_t fx_z63_photo_tools_routeb_heif(uint64_t request, uint64_t callback, uint64_t job)
{
    FxZ63PhotoToolsRouteB cfg;
    if (!request || !rb_selected(&cfg))
        return rb_stock_heif(request, callback);
    uint8_t *req = (uint8_t *)(uintptr_t)request;
    const uint64_t original = rb_rd64(req, 0x0u);
    const uint64_t primary = job ? rb_rd64((const void *)(uintptr_t)job, 0x600u) : 0u;
    const uint64_t file = job ? rb_rd64((const void *)(uintptr_t)job, 0x620u) : 0u;
    if (!original || !job || !primary || !file ||
        !rb_rd64((const void *)(uintptr_t)job, 0u) ||
        !rb_job_context(job, primary, file, FX_Z63_ROUTE_B_HEIF, original)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_SHOT_RECORD);
        return rb_stock_heif(request, callback);
    }
    FxPhotoDescriptor copy;
    if (!rb_prepare(FX_Z63_ROUTE_B_HEIF, (const void *)(uintptr_t)original, &cfg, &copy)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
        return rb_stock_heif(request, callback);
    }
    rb_wr64(req, 0x0u, (uint64_t)(uintptr_t)&copy);
    rb_stage_mark(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
    const uint64_t result = rb_stock_heif(request, callback);
    rb_wr64(req, 0x0u, original);
    return result;
}

uint32_t fx_z63_photo_tools_routeb_lv_route(uint64_t session, uint64_t out)
{
    const uint32_t result = rb_stock_lv(session, out);
    FxZ63PhotoToolsRouteB cfg;
    if (!result || !session || !out || !rb_selected(&cfg))
        return result;
    const uint8_t *s = (const uint8_t *)(uintptr_t)session;
    if (rb_rd32(s, 0x390u) != FX_Z63_PHOTO_TOOLS_AREA_FX ||
        !rb_rd32(s, 0x380u) || !rb_rd32(s, 0x388u))
        return result;
    const uint32_t width = rb_rd16((const void *)(uintptr_t)out, 0x10u);
    const uint32_t height = rb_rd16((const void *)(uintptr_t)out, 0x12u);
    const uint16_t orig_x = rb_rd16((const void *)(uintptr_t)out, 0x14u);
    const uint16_t orig_y = rb_rd16((const void *)(uintptr_t)out, 0x16u);
    if (width < 2u || height < 2u) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_LIVEVIEW);
        return result;
    }
    uint64_t fit_w = (uint64_t)(width & ~UINT32_C(1));
    uint64_t fit_h = ((fit_w * cfg.lv_den) / cfg.lv_num) & ~(uint64_t)1u;
    if (fit_h > (uint64_t)(height & ~UINT32_C(1))) {
        fit_h = (uint64_t)(height & ~UINT32_C(1));
        fit_w = ((fit_h * cfg.lv_num) / cfg.lv_den) & ~(uint64_t)1u;
    }
    if (!fit_w || !fit_h || fit_w > width || fit_h > height) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_LIVEVIEW);
        return result;
    }
    rb_wr16((void *)(uintptr_t)out, 0x10u, (uint16_t)fit_w);
    rb_wr16((void *)(uintptr_t)out, 0x12u, (uint16_t)fit_h);
    rb_wr16((void *)(uintptr_t)out, 0x14u, (uint16_t)(orig_x + (width - fit_w) / 2u));
    rb_wr16((void *)(uintptr_t)out, 0x16u, (uint16_t)(orig_y + (height - fit_h) / 2u));
    rb_stage_mark(FX_Z63_WIDE_STAGE_LIVEVIEW);
    return result;
}

uint64_t fx_z63_photo_tools_routeb_af_route(uint64_t a0, uint64_t a1, uint64_t a2,
                                            uint64_t a3, uint64_t x4)
{
    const uint64_t result = rb_stock_af(a0, a1, a2, a3, x4);
    FxZ63PhotoToolsRouteB cfg;
    if (!a2 || !rb_selected(&cfg))
        return result;
    int32_t in_c[4], out_c[4];
    memcpy(in_c, (const void *)(uintptr_t)a2, sizeof(in_c));
    const int64_t values[4] = {in_c[0], in_c[1], in_c[2], in_c[3]};
    if (values[0] < 0 || values[2] < 0 || values[1] < 0 || values[3] < 0 ||
        (uint64_t)values[0] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_W << 8) ||
        (uint64_t)values[2] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_W << 8) ||
        (uint64_t)values[1] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_H << 8) ||
        (uint64_t)values[3] > ((uint64_t)FX_Z63_PHOTO_ROI_FX_L_H << 8)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_AF);
        return result;
    }
    const int64_t origin[4] = {
        (int64_t)cfg.af_x << 8, (int64_t)cfg.af_y << 8,
        (int64_t)cfg.af_x << 8, (int64_t)cfg.af_y << 8
    };
    const int64_t limit[4] = {
        (int64_t)cfg.af_w << 8, (int64_t)cfg.af_h << 8,
        (int64_t)cfg.af_w << 8, (int64_t)cfg.af_h << 8
    };
    for (uint32_t i = 0u; i < 4u; ++i) {
        int64_t shifted = values[i] - origin[i];
        if (shifted < 0) shifted = 0;
        if (shifted > limit[i]) shifted = limit[i];
        if (shifted > INT32_MAX) {
            rb_runtime_fail(FX_Z63_WIDE_STAGE_AF);
            return result;
        }
        out_c[i] = (int32_t)shifted;
    }
    memcpy((void *)(uintptr_t)a2, out_c, sizeof(out_c));
    rb_stage_mark(FX_Z63_WIDE_STAGE_AF);
    return result;
}
#else
/* Keep translation unit non-empty when Route B production hooks are disabled. */
typedef int pt_hooks_disabled_placeholder;
#endif
