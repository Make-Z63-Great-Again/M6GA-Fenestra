#ifndef FX_Z63_PHOTO_READY_H
#define FX_Z63_PHOTO_READY_H

#include "services.h"
#include "../z63_ext_abi.h"

int fx_z63_app_ready(void);
int fx_card_port_boot_aborted(void);
#ifdef FX_CARD_PORT_INPUTS
#include "../../common/port_state.h"
struct FxZ63FeatureState;
int fx_z63_gate_get_feature(struct FxZ63FeatureState *fs, uint32_t id);
#endif

static inline int photo_feature_on(uint32_t id)
{
    if (!fx_z63_app_ready() || !fx_z63_service_master_allowed() || fx_card_port_boot_aborted())
        return 0;
#ifdef FX_CARD_PORT_INPUTS
    FxPortState *s = fx_port_state();
    return s && s->feature_state && fx_z63_gate_get_feature(s->feature_state, id);
#else
    (void)id;
    return 0;
#endif
}

#endif
