#ifndef FENESTRA_Z63_BLACKLEVEL_BRIDGE_H
#define FENESTRA_Z63_BLACKLEVEL_BRIDGE_H

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

FxResult fx_z63_blacklevel_resource(uint32_t op, FxPlatformOwner *owner,
                                    uint64_t token, uint64_t *cookie,
                                    const FxServiceRequest *request,
                                    FxServiceReply *reply);
void fx_z63_blacklevel_clear_policy(void);
uint32_t fx_z63_blacklevel_gain(uint32_t type, uint64_t ctx);
uint32_t fx_z63_blacklevel_publish(uint32_t sel, uint32_t flags);
uint32_t fx_z63_blacklevel_pass(void);
uint32_t fx_z63_blacklevel_start(uint32_t type, uint64_t ctx);
uint32_t fx_z63_blacklevel_capture(uint32_t type, uint64_t ctx);
uint64_t fx_z63_bl_menu_row_show(uint64_t window, uint32_t index, uint32_t state);
void *fx_z63_bl_menu_row_value(uint64_t window, uint32_t id, uint32_t widget);
void fx_z63_bl_menu_offset(uint32_t group, uint32_t offset);
uint32_t fx_z63_bl_menu_addable(uint32_t code);

#endif
