#ifndef Z63_VIDEO_COLOR_READY_H
#define Z63_VIDEO_COLOR_READY_H

#include "firmware.h"
#include "ms_addrs.h"
#include "services.h"

int fx_z63_app_ready(void);
#ifdef FX_CARD_PORT_INPUTS
#include "../../common/port_state.h"
struct FxZ63FeatureState;
int fx_z63_gate_get_feature(struct FxZ63FeatureState *fs, uint32_t id_code);
#else
int fx_test_video_gate(uint32_t id);
#endif

static inline int video_feature_on(uint32_t id)
{
    if (!fx_z63_app_ready() || !fx_z63_service_master_allowed())
        return 0;
#ifdef FX_CARD_PORT_INPUTS
    FxPortState *s = fx_port_state();
    return s && fx_z63_gate_get_feature(s->feature_state, id);
#else
    return fx_test_video_gate(id);
#endif
}

static inline int video_recorder_ready(void)
{
    return fx_z63_app_ready() &&
           fw_route(Z63_REC_START_SITE, Z63_REC_START_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_RESOLVE_SITE, Z63_REC_RESOLVE_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_DRAIN_SITE, Z63_REC_DRAIN_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_CANCEL_SITE, Z63_REC_CANCEL_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_ERROR_SITE, Z63_REC_ERROR_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_H26X_WAIT_SITE, Z63_REC_H26X_WAIT_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_PRORES_WAIT_SITE, Z63_REC_PRORES_WAIT_STOCK) == FW_ROUTE_READY &&
           fw_route(Z63_REC_STOP_SITE, Z63_REC_STOP_STOCK) == FW_ROUTE_READY;
}

#endif
