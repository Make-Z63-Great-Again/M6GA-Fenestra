#ifndef FENESTRA_Z63_SDK_PLUGIN_TEXT_H
#define FENESTRA_Z63_SDK_PLUGIN_TEXT_H
#include "../../../../include/fenestra_z63_sdk.h"
#define Z63_PLUGIN_TEXT_DOMAINS 2u
#define Z63_PLUGIN_TEXT_SLOTS 18u
#define Z63_PLUGIN_TEXT_WORDS 340u
FxResult z63_svc_text_store(uint32_t,const FxServiceRequest *,FxServiceReply *);
void z63_svc_text_clear(uint32_t);
const uint16_t *z63_svc_text_get(uint32_t,uint32_t,uint32_t,uint32_t *);
#endif
