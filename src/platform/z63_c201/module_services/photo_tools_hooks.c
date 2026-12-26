/* camera.photo.tools v2 Route B production hooks (JPEG/HEIF/LV/AF). */
#include "photo_tools_internal.h"

#if FX_Z63_ROUTE_B_PRODUCTION
typedef struct { uint32_t x, y, w, h; } PtRoiRect;
typedef struct { uint32_t pitch, row_bytes; uint64_t base, capacity; } PtRouteBDesc;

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

static int rb_desc_read(const uint8_t *d, uint32_t fmt, PtRouteBDesc *out)
{
    if (!d || !out || (fmt != FX_Z63_ROUTE_B_JPEG && fmt != FX_Z63_ROUTE_B_HEIF))
        return 0;
    if (rb_rd32(d, 0x04u) != (fmt == FX_Z63_ROUTE_B_HEIF ? 3u : 0u))
        return 0;
    const uint32_t w = rb_rd16(d, 0x0cu);
    const uint32_t h = rb_rd16(d, 0x0eu);
    if (w != FX_Z63_PHOTO_ROI_FX_L_W || h != FX_Z63_PHOTO_ROI_FX_L_H ||
        rb_rd16(d, 0x10u) != w || rb_rd16(d, 0x12u) != h ||
        rb_rd16(d, 0x14u) != FX_Z63_PHOTO_ROI_FX_BASE_X ||
        rb_rd16(d, 0x16u) != FX_Z63_PHOTO_ROI_FX_BASE_Y)
        return 0;
    if (rb_rd16(d, 0x08u) != rb_rd16(d, 0x0au))
        return 0;
    const uint32_t pitch = rb_rd16(d, 0x08u);
    const uint64_t row = fmt == FX_Z63_ROUTE_B_HEIF ? ((uint64_t)w * 3u) / 2u : (uint64_t)w;
    const uint64_t aligned = (row + 31u) & ~(uint64_t)31u;
    if (row > UINT16_MAX || aligned > UINT16_MAX || (uint64_t)pitch != aligned)
        return 0;
    const uint64_t base = rb_rd64(d, 0x18u);
    const uint64_t end = rb_rd64(d, 0x20u);
    if (!base || end <= base || end - base < (uint64_t)pitch * h)
        return 0;
    out->pitch = pitch;
    out->row_bytes = (uint32_t)row;
    out->base = base;
    out->capacity = end - base;
    return 1;
}

static int rb_copy_crop(const PtRouteBDesc *desc, const PtRoiRect *roi, uint8_t *dst, uint64_t dst_bytes)
{
    if (!desc || !roi || !dst || roi->x != 0u || roi->w != FX_Z63_PHOTO_ROI_FX_L_W)
        return 0;
    const uint64_t first = (uint64_t)roi->y * desc->pitch;
    if (first > desc->capacity || (uint64_t)roi->h * desc->pitch > desc->capacity - first ||
        dst_bytes < (uint64_t)roi->h * desc->pitch)
        return 0;
    const uintptr_t src_addr = (uintptr_t)desc->base;
    const uintptr_t dst_addr = (uintptr_t)dst;
    if (desc->base > UINTPTR_MAX || dst_bytes > UINTPTR_MAX - dst_addr ||
        desc->capacity > UINTPTR_MAX - src_addr ||
        (dst_addr < src_addr + desc->capacity && src_addr < dst_addr + dst_bytes))
        return 0;
    for (uint32_t y = 0u; y < roi->h; ++y) {
        memcpy(dst + (uint64_t)y * desc->pitch,
               (const uint8_t *)(src_addr + first + (uint64_t)y * desc->pitch),
               desc->pitch);
    }
    return 1;
}

static int rb_slot_reserve(void)
{
    uintptr_t exp = 0u;
    return atomic_compare_exchange_strong_explicit(
        &fx_z63_pt_state.routeb_buffer, &exp, (uintptr_t)1u, memory_order_acq_rel, memory_order_acquire) != 0;
}
static void rb_slot_cancel(void)
{
    uintptr_t exp = (uintptr_t)1u;
    (void)atomic_compare_exchange_strong_explicit(
        &fx_z63_pt_state.routeb_buffer, &exp, 0u, memory_order_acq_rel, memory_order_acquire);
}
static int rb_slot_publish(void *buf)
{
    uintptr_t exp = (uintptr_t)1u;
    return atomic_compare_exchange_strong_explicit(
        &fx_z63_pt_state.routeb_buffer, &exp, (uintptr_t)buf | (uintptr_t)2u,
        memory_order_acq_rel, memory_order_acquire) != 0;
}

static void rb_stage_mark(uint32_t stage)
{
    atomic_fetch_or_explicit(&fx_z63_pt_state.wide_stage, stage, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_rollback, 0u, memory_order_release);
}
static void rb_runtime_fail(uint32_t stage)
{
    atomic_store_explicit(&fx_z63_pt_state.routeb_valid, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.selected_custom, 0u, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_failed_stage, stage, memory_order_release);
    atomic_store_explicit(&fx_z63_pt_state.wide_rollback, 1u, memory_order_release);
}

static int rb_selected(FxZ63PhotoToolsRouteB *out)
{
    if (!fx_z63_photo_tools_admitted() || !fx_z63_photo_tools_menu_preimage_ok() ||
        !fx_z63_photo_tools_routeb_preimage_ok())
        return 0;
    const FxZ63PhotoToolsRouteB *r = fx_z63_photo_tools_routeb();
    if (!r || !pt_i_routeb_area_valid(r->selector) ||
        r->roi_x != 0u || r->roi_w != FX_Z63_PHOTO_ROI_FX_L_W ||
        r->roi_h == 0u || r->roi_y > FX_Z63_PHOTO_ROI_FX_L_H ||
        r->roi_h > FX_Z63_PHOTO_ROI_FX_L_H - r->roi_y ||
        (r->roi_y & 1u) != 0u || (r->roi_h % FX_Z63_PHOTO_ROI_ALIGN) != 0u ||
        r->lv_num == 0u || r->lv_den == 0u)
        return 0;
    const uint64_t lhs = (uint64_t)r->roi_w * r->lv_den;
    const uint64_t rhs = (uint64_t)r->roi_h * r->lv_num;
    const uint64_t tol = (uint64_t)FX_Z63_PHOTO_ROI_ALIGN * (lhs >= rhs ? r->lv_num : r->lv_den);
    if ((lhs >= rhs ? lhs - rhs : rhs - lhs) >= tol)
        return 0;
    if (out)
        *out = *r;
    return 1;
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
        (rb_rd32(c, 0x294u) != 0u && rb_rd32(c, 0x294u) != 3u) ||
        rb_rd32(c, 0x71u) != 0u || rb_rd32(c, 0x2578u) == 0x11u)
        return 0;
    rb_stage_mark(FX_Z63_WIDE_STAGE_SHOT_RECORD);
    return 1;
}

static int rb_prepare(uint32_t fmt, const uint8_t *descriptor, uint8_t **out_buf, uint8_t **out_desc)
{
    FxZ63PhotoToolsRouteB cfg;
    PtRouteBDesc desc;
    if (!rb_selected(&cfg) || !out_buf || !out_desc || !rb_desc_read(descriptor, fmt, &desc))
        return 0;
    const PtRoiRect roi = {cfg.roi_x, cfg.roi_y, cfg.roi_w, cfg.roi_h};
    const uint64_t bytes = (uint64_t)roi.h * desc.pitch;
    const uint64_t total = bytes + 0x28u;
    if (total > UINT32_MAX || !rb_slot_reserve())
        return 0;
    uint8_t *buf = (uint8_t *)fx_z63_photo_tools_alloc((uint32_t)total, 0u);
    if (!buf) {
        rb_slot_cancel();
        return 0;
    }
    if (((uintptr_t)buf & 3u) != 0u || !rb_copy_crop(&desc, &roi, buf, bytes)) {
        fx_z63_photo_tools_release(buf);
        rb_slot_cancel();
        return 0;
    }
    uint8_t *copy = buf + bytes;
    memcpy(copy, descriptor, 0x28u);
    rb_wr16(copy, 0x0cu, (uint16_t)roi.w);
    rb_wr16(copy, 0x0eu, (uint16_t)roi.h);
    rb_wr16(copy, 0x10u, (uint16_t)roi.w);
    rb_wr16(copy, 0x12u, (uint16_t)roi.h);
    rb_wr16(copy, 0x14u, 0u);
    rb_wr16(copy, 0x16u, 0u);
    rb_wr64(copy, 0x18u, (uint64_t)(uintptr_t)buf);
    rb_wr64(copy, 0x20u, (uint64_t)(uintptr_t)buf + bytes);
    if (!rb_slot_publish(buf)) {
        fx_z63_photo_tools_release(buf);
        return 0;
    }
    rb_stage_mark(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
    *out_buf = buf;
    *out_desc = copy;
    return 1;
}

uint64_t fx_z63_photo_tools_routeb_jpeg(uint64_t channel, uint64_t request,
                                        uint64_t job, uint64_t primary, uint64_t file)
{
    if (!request || !rb_selected(0))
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
    uint8_t *buf = 0, *copy = 0;
    if (!rb_prepare(FX_Z63_ROUTE_B_JPEG, (const uint8_t *)(uintptr_t)original, &buf, &copy)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
        return rb_stock_jpeg(channel, request);
    }
    rb_wr64(req, 0x08u, (uint64_t)(uintptr_t)copy);
    const uint64_t result = rb_stock_jpeg(channel, request);
    rb_wr64(req, 0x08u, original);
    return result;
}

uint64_t fx_z63_photo_tools_routeb_heif(uint64_t request, uint64_t callback, uint64_t job)
{
    if (!request || !rb_selected(0))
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
    uint8_t *buf = 0, *copy = 0;
    if (!rb_prepare(FX_Z63_ROUTE_B_HEIF, (const uint8_t *)(uintptr_t)original, &buf, &copy)) {
        rb_runtime_fail(FX_Z63_WIDE_STAGE_ENCODER_CONFIG);
        return rb_stock_heif(request, callback);
    }
    rb_wr64(req, 0x0u, (uint64_t)(uintptr_t)copy);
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
