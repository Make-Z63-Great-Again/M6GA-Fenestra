#ifndef FENESTRA_Z63_SDK_AF_OVERLAY_H
#define FENESTRA_Z63_SDK_AF_OVERLAY_H
#include "../../../../include/fenestra_z63_sdk.h"
#include "../port.h"
extern FxZ63AfConfig fx_z63_af_overlay_config_state;
FxResult z63_svc_af_call(FxZ63PortState *,FxPlatformOwner *,const FxServiceRequest *,FxServiceReply *);
void z63_svc_af_detach(FxZ63PortState *);
int fx_z63_af_overlay_allowed_port(const FxZ63PortState *);
uint32_t fx_z63_af_overlay_selected_port(const FxZ63PortState *);
int fx_z63_af_overlay_request(FxZ63PortState *,uint32_t);
void fx_z63_af_overlay_port_reset(FxZ63PortState *);
const uint16_t *fx_z63_af_overlay_text(uint32_t,uint32_t,uint32_t *);
uint32_t fx_z63_af_overlay_gate_context(uint32_t,void *);
uint32_t fx_z63_af_overlay_stock_context(uint32_t,void *);
uint32_t fx_z63_af_overlay_stock_setting_get(uint32_t);
#endif
