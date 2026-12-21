#include "z63_photo_tools.h"

#include "../photo_tools.h"

FxResult z63_svc_photo_tools_status(struct FxZ63PortState *port,
                                    FxZ63PhotoToolsStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;
    status->menu_allowed = fx_z63_photo_tools_menu_allowed(port) ? 1u : 0u;
    status->sdr_heif = fx_z63_photo_tools_sdr_heif(port) ? 1u : 0u;
    status->raw_uncropped = fx_z63_photo_tools_raw_uncropped(port) ? 1u : 0u;
    status->image_area = fx_z63_photo_tools_image_area(port);
    status->ordinary_mode = fx_z63_photo_tools_ordinary_mode(port) ? 1u : 0u;
    status->routeb_active = fx_z63_photo_tools_routeb_active(port) ? 1u : 0u;
    status->sdr_route_ready = fx_z63_photo_tools_sdr_route_ready(port) ? 1u : 0u;
    status->reserved = 0u;
    return FX_OK;
}

FxResult z63_svc_photo_tools_select_sdr(struct FxZ63PortState *port, uint32_t mode)
{
    if (!port || mode > FX_Z63_PHOTO_TOOLS_SDR_HEIF)
        return FX_ARGUMENT;
    return fx_z63_photo_tools_select_sdr(port, mode == FX_Z63_PHOTO_TOOLS_SDR_HEIF);
}

FxResult z63_svc_photo_tools_select_area(struct FxZ63PortState *port, uint32_t area)
{
    if (!port)
        return FX_ARGUMENT;
    if (area == FX_Z63_PHOTO_AREA_43 || area == FX_Z63_PHOTO_AREA_239 ||
        area == FX_Z63_PHOTO_AREA_6524)
        return FX_CAPABILITY;
    if (area != FX_Z63_PHOTO_TOOLS_AREA_FX && area != FX_Z63_PHOTO_TOOLS_AREA_DX &&
        area != FX_Z63_PHOTO_TOOLS_AREA_16_9 && area != FX_Z63_PHOTO_TOOLS_AREA_1_1)
        return FX_ARGUMENT;
    return fx_z63_photo_tools_select_area(port, area);
}

FxResult z63_svc_photo_tools_toggle_raw(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return fx_z63_photo_tools_toggle_raw(port);
}

FxResult z63_svc_photo_tools_restore(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return fx_z63_photo_tools_rollback(port);
}
