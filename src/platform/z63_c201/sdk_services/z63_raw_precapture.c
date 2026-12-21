#include "z63_raw_precapture.h"

#include "../fenestra_gate.h"
#include "../item51.h"
#include "../port.h"
#include "../raw_precapture.h"

FxResult z63_svc_raw_precapture_status(struct FxZ63PortState *port,
                                       FxZ63RawPrecaptureStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;

    uint32_t release = fx_z63_raw_setting_get(FX_Z63_PC_KEY_RELEASE);
    uint32_t quality = fx_z63_raw_setting_get(FX_Z63_PC_KEY_QUALITY);
    uint32_t compression = fx_z63_raw_setting_get(FX_Z63_PC_KEY_COMPRESSION);
    uint32_t frame_mode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;
    if (!fx_z63_pc_selection(release, quality, compression, &frame_mode))
        frame_mode = FX_Z63_RAW_PRECAPTURE_FRAME_JPEG;

    const FxZ63PcRing *ring = &port->precapture;
    status->allowed = fx_z63_item51_master(&port->item51) &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_RAW_PRECAPTURE_FEATURE_ID)
        ? 1u : 0u;
    status->release = release;
    status->quality = quality;
    status->compression = compression;
    status->frame_mode = frame_mode;
    status->hsfc = fx_z63_pc_hsfc();
    status->ring_used = ring->used;
    status->ring_rejected = ring->rejected;
    status->admitted = ring->admitted;
    status->kept = ring->kept;
    status->published = ring->published;
    status->refused = ring->refused;
    status->last_refused = ring->last_refused;
    return FX_OK;
}
