#include "z63_photo_enhance.h"

#include "../photo_enhance.h"

FxResult z63_svc_photo_enhance_status(struct FxZ63PortState *port,
                                      FxZ63PhotoEnhanceStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;
    status->menu_allowed = fx_z63_photo_enhance_menu_allowed(port) ? 1u : 0u;
    status->flicker = fx_z63_photo_enhance_flicker(port);
    status->dark_current = fx_z63_photo_enhance_dark_current(port);
    status->reserved = 0u;
    return FX_OK;
}

FxResult z63_svc_photo_enhance_select_flicker(struct FxZ63PortState *port, uint32_t level)
{
    if (!port || level > FX_Z63_PHOTO_ENHANCE_FLICKER_HIGH)
        return FX_ARGUMENT;
    return fx_z63_photo_enhance_select_flicker(port, level);
}

FxResult z63_svc_photo_enhance_select_dark_current(struct FxZ63PortState *port, uint32_t level)
{
    if (!port || level > FX_Z63_PHOTO_ENHANCE_DARK_EXTENDED)
        return FX_ARGUMENT;
    return fx_z63_photo_enhance_select_dark_current(port, level);
}

FxResult z63_svc_photo_enhance_restore(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return fx_z63_photo_enhance_rollback(port);
}
