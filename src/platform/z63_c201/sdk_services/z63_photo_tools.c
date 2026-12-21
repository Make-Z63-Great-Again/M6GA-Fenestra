#include "z63_photo_tools.h"

#include "../photo_tools.h"
#include "../item51.h"
#include "../port.h"

extern uint32_t fx_z63_photo_setting_get(uint32_t);

static int admitted(const FxZ63PortState *port)
{
    return fx_z63_photo_tools_menu_allowed(port);
}

FxResult z63_svc_photo_tools_status(struct FxZ63PortState *port,
                                    FxZ63PhotoToolsStatus *status)
{
    uint32_t flags = 0u;
    if (!port || !status)
        return FX_ARGUMENT;
    if (admitted(port)) flags |= FX_Z63_PT_F_ADMITTED;
    if (fx_z63_photo_tools_menu_preimage_ok()) flags |= FX_Z63_PT_F_PREIMAGE;
    if (fx_z63_photo_tools_sdr_preimage_ok()) flags |= FX_Z63_PT_F_SDR_PREIMAGE;
    if (fx_z63_photo_tools_routeb_preimage_ok()) flags |= FX_Z63_PT_F_ROUTEB_PREIMAGE;
    if (fx_z63_photo_tools_release_mode() <= 2u) flags |= FX_Z63_PT_F_ORDINARY;
    if (fx_z63_item51_record_busy()) flags |= FX_Z63_PT_F_RECORD_BUSY;
    if (atomic_load_explicit(&port->photo.routeb_buffer, memory_order_acquire) != 0u)
        flags |= FX_Z63_PT_F_ROUTEB_BUFFER_BUSY;
    if (atomic_load_explicit(&port->fenestra_booted, memory_order_acquire))
        flags |= FX_Z63_PT_F_BOOTED;
    if (fx_z63_photo_tools_sdr_wired()) flags |= FX_Z63_PT_F_SDR_WIRED;
    status->flags = flags;
    status->stock_area = fx_z63_photo_tools_stock_area();
    status->tone_mode = fx_z63_photo_setting_get(FX_Z63_PHOTO_KEY_TONE_MODE);
    status->release_mode = fx_z63_photo_tools_release_mode();
    status->stock_sdr_heif = 0u;
    status->reserved = 0u;
    return FX_OK;
}

FxResult z63_svc_photo_tools_write_area(struct FxZ63PortState *port, uint32_t area)
{
    if (!port) return FX_ARGUMENT;
    if (area != FX_Z63_PHOTO_TOOLS_AREA_FX && area != FX_Z63_PHOTO_TOOLS_AREA_DX &&
        area != FX_Z63_PHOTO_TOOLS_AREA_16_9 && area != FX_Z63_PHOTO_TOOLS_AREA_1_1)
        return FX_CAPABILITY;
    if (!admitted(port) || fx_z63_item51_record_busy())
        return FX_CAPABILITY;
    fx_z63_photo_tools_xmp_clear();
    return fx_z63_photo_tools_write_area(area);
}

FxResult z63_svc_photo_tools_write_tone(struct FxZ63PortState *port, uint32_t mode)
{
    if (!port) return FX_ARGUMENT;
    if (mode > 1u) return FX_ARGUMENT;
    if (!admitted(port) || fx_z63_item51_record_busy()) return FX_CAPABILITY;
    return fx_z63_photo_tools_write_tone(mode);
}

FxResult z63_svc_photo_tools_restore(struct FxZ63PortState *port)
{
    FxResult result;
    if (!port) return FX_ARGUMENT;
    /* Clear any pre-committed XMP immediately on exit, even if stock area
     * restoration below hits a preimage or IO error. */
    fx_z63_photo_tools_xmp_clear();
    /* Restore is the exit path and must work after the feature gate has
     * already been withdrawn; it only needs preimage and APP_READY. */
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire)) {
        fx_z63_photo_tools_reset(port);
        return FX_OK;
    }
    if (!fx_z63_photo_tools_menu_preimage_ok()) {
        fx_z63_photo_tools_reset(port);
        return FX_INTEGRITY;
    }
    /* Stock write primitive restores a valid ordinary area if the key holds a
     * retired value; otherwise the key is already stock and stays untouched. */
    result = fx_z63_photo_tools_write_area(fx_z63_photo_tools_stock_area());
    if (result != FX_OK) return result;
    fx_z63_photo_tools_reset(port);
    return FX_OK;
}

FxResult z63_svc_photo_tools_report(struct FxZ63PortState *port,
                                    const FxZ63PhotoToolsReport *report)
{
    if (!port || !report) return FX_ARGUMENT;
    if (report->reserved) return FX_ARGUMENT;
    if ((report->flags & ~(uint32_t)(FX_Z63_PT_R_SDR_HEIF | FX_Z63_PT_R_RAW_UNCROPPED |
            FX_Z63_PT_R_ROUTEB_ACTIVE | FX_Z63_PT_R_WIDE_DIRTY | FX_Z63_PT_R_SDR_READY)))
        return FX_ARGUMENT;
    if (report->selected_custom != 0u &&
        report->selected_custom != FX_Z63_PHOTO_TOOLS_AREA_239 &&
        report->selected_custom != FX_Z63_PHOTO_TOOLS_AREA_6524)
        return FX_ARGUMENT;
    fx_z63_photo_tools_publish_report(report);
    fx_z63_photo_tools_mirror_report(report);
    if (!(report->flags & FX_Z63_PT_R_RAW_UNCROPPED) ||
        (report->selected_custom != FX_Z63_PHOTO_TOOLS_AREA_239 &&
         report->selected_custom != FX_Z63_PHOTO_TOOLS_AREA_6524)) {
        fx_z63_photo_tools_xmp_clear();
    }
    return FX_OK;
}

FxResult z63_svc_photo_tools_routeb_config(struct FxZ63PortState *port,
                                           const FxZ63PhotoToolsRouteB *config)
{
    if (!port || !config) return FX_ARGUMENT;
    if (config->selector != 0u && config->selector != FX_Z63_PHOTO_TOOLS_AREA_239 &&
        config->selector != FX_Z63_PHOTO_TOOLS_AREA_6524)
        return FX_ARGUMENT;
    if (config->selector == 0u) {
        fx_z63_photo_tools_xmp_clear();
        fx_z63_photo_tools_publish_routeb(config);
        return FX_OK;
    }
    /* Trust boundary: the published geometry must be a real FX-frame crop
     * and the live-view ratio must agree with it (within one 8-row step), so
     * the hooks never see a configuration they would have to refuse. */
    {
        uint64_t lhs = (uint64_t)config->roi_w * config->lv_den;
        uint64_t rhs = (uint64_t)config->roi_h * config->lv_num;
        uint64_t tol = (uint64_t)FX_Z63_PHOTO_ROI_ALIGN *
                       (lhs >= rhs ? config->lv_num : config->lv_den);
        if (config->lv_num == 0u || config->lv_den == 0u ||
            (lhs >= rhs ? lhs - rhs : rhs - lhs) >= tol)
            return FX_ARGUMENT;
    }
    if (config->roi_x != 0u || config->roi_w != FX_Z63_PHOTO_ROI_FX_L_W ||
        config->roi_h == 0u || config->roi_y > FX_Z63_PHOTO_ROI_FX_L_H ||
        config->roi_h > FX_Z63_PHOTO_ROI_FX_L_H - config->roi_y ||
        (config->roi_y & 1u) != 0u || (config->roi_h % FX_Z63_PHOTO_ROI_ALIGN) != 0u ||
        config->af_x != config->roi_x || config->af_y != config->roi_y ||
        config->af_w != config->roi_w || config->af_h != config->roi_h)
        return FX_ARGUMENT;
    if (!admitted(port) || !fx_z63_photo_tools_routeb_preimage_ok())
        return FX_CAPABILITY;
    fx_z63_photo_tools_publish_routeb(config);
    atomic_store_explicit(&port->photo.selected_custom, config->selector,
                          memory_order_release);
    atomic_store_explicit(&port->photo.wide_roi_x, config->roi_x, memory_order_release);
    atomic_store_explicit(&port->photo.wide_roi_y, config->roi_y, memory_order_release);
    atomic_store_explicit(&port->photo.wide_roi_w, config->roi_w, memory_order_release);
    atomic_store_explicit(&port->photo.wide_roi_h, config->roi_h, memory_order_release);
    return FX_OK;
}

FxResult z63_svc_photo_tools_xmp_chunk(struct FxZ63PortState *port,
                                       const FxZ63PhotoToolsXmpChunk *chunk,
                                       uint32_t bytes)
{
    if (!port || !chunk || !bytes || bytes > FX_Z63_PHOTO_TOOLS_XMP_CHUNK)
        return FX_ARGUMENT;
    if (!admitted(port)) return FX_CAPABILITY;
    return fx_z63_photo_tools_xmp_chunk(chunk->offset, chunk->total, chunk->data, bytes);
}

FxResult z63_svc_photo_tools_xmp_commit(struct FxZ63PortState *port,
                                        const FxZ63PhotoToolsXmpChunk *commit)
{
    if (!port || !commit) return FX_ARGUMENT;
    if (!admitted(port)) return FX_CAPABILITY;
    return fx_z63_photo_tools_xmp_commit(commit->aspect, commit->width, commit->height);
}
