#ifndef FENESTRA_Z63_SDK_AF_OVERLAY_MENU_HOOK_H
#define FENESTRA_Z63_SDK_AF_OVERLAY_MENU_HOOK_H
#include "fenestra_native_menu.h"
#include "../port.h"
FxNativePage *fx_z63_af_overlay_menu_project(FxZ63PortState *,uint32_t);
int fx_z63_af_overlay_menu_text_project(const FxZ63PortState *,int32_t,int32_t,
                                        const uint16_t **,uint32_t *);
#endif
