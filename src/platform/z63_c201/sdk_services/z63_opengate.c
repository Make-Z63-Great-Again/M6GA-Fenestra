#include "z63_opengate.h"
#include "../item51.h"
#include "../opengate.h"

int z63_svc_opengate_file_allowed(struct FxZ63PortState *port, uint32_t file_type,
                                  uint32_t kind, uint32_t rate) {
    if (!port || !fx_z63_item51_opengate_available(port, file_type))
        return 0;
    if (!kind)
        return 1;
    return fx_z63_item51_opengate_rate_allowed(file_type, kind, rate);
}

/* The ProRes numbers depend on the type, the plan kind and the switches but
 * not on the frame rate: the stock rate row itself is what the caller is
 * about to rewrite. The 6K 30p closure for ProRes RAW stays with SELECT and
 * FILE_ALLOWED, which do look at the rate. */
static int plan_allowed(struct FxZ63PortState *port, uint32_t file_type, uint32_t kind) {
    return port && fx_z63_item51_opengate_available(port, file_type) &&
           fx_z63_item51_opengate_kind_allowed(file_type, kind);
}

uint64_t z63_svc_opengate_prores_row_bps(struct FxZ63PortState *port, uint32_t file_type,
                                         uint32_t kind, uint64_t stock_bps) {
    uint32_t stock_w = 0u, stock_h = 0u, open_h = 0u;
    if (!stock_bps || !plan_allowed(port, file_type, kind) ||
        !fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open_h))
        return stock_bps;
    uint64_t scaled = stock_bps / stock_h * open_h + (stock_bps % stock_h) * open_h / stock_h;
    return scaled ? scaled : stock_bps;
}

uint32_t z63_svc_opengate_record_height(struct FxZ63PortState *port, uint32_t file_type,
                                        uint32_t kind) {
    uint32_t stock_w = 0u, stock_h = 0u, open_h = 0u;
    if (!plan_allowed(port, file_type, kind) ||
        !fx_z63_opengate_prores_geometry(file_type, kind, &stock_w, &stock_h, &open_h))
        return 0u;
    return open_h;
}

FxResult z63_svc_opengate_select(struct FxZ63PortState *port, uint32_t file_type,
                                 uint32_t kind, uint32_t rate) {
    if (!port)
        return FX_ARGUMENT;
    if (!z63_svc_opengate_file_allowed(port, file_type, kind, rate))
        return FX_CAPABILITY;
    if (fx_z63_item51_record_busy())
        return FX_BUSY;
    return fx_z63_item51_select_opengate_for_file(port, file_type, kind, rate)
        ? FX_OK : FX_CAPABILITY;
}

FxResult z63_svc_opengate_clear(struct FxZ63PortState *port) {
    if (!port)
        return FX_ARGUMENT;
    if (fx_z63_item51_record_busy())
        return FX_BUSY;
    fx_z63_item51_clear_opengate(port);
    return FX_OK;
}

FxResult z63_svc_opengate_status(struct FxZ63PortState *port, uint32_t file_type,
                                 FxZ63OpenGateStatus *status) {
    if (!port || !status)
        return FX_ARGUMENT;
    uint32_t kind = 0u, rate = 0u;
    int chosen = fx_z63_item51_opengate(port, file_type, &kind, &rate);
    status->file_type = file_type;
    status->allowed = (uint32_t)z63_svc_opengate_file_allowed(port, file_type, 0u, 0u);
    status->kind = chosen ? kind : 0u;
    status->rate = chosen ? rate : 0u;
    status->plan_kind = fx_z63_opengate_plan_kind();
    status->latched_file_type = fx_z63_opengate_latched_file_type();
    status->reserved = 0u;
    status->revision = 0u;
    return FX_OK;
}
