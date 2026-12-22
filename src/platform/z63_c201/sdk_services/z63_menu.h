#ifndef FENESTRA_Z63_SDK_MENU_H
#define FENESTRA_Z63_SDK_MENU_H

#include "../port.h"

/*
 * z63.menu SDK service: REGISTER/UNREGISTER/DISPATCH wrappers around the
 * existing fx_z63_menu_ext_* entry points in menu.c. The service owns the
 * FxZ63PortState *ctx (a Port-native slot allocator), so EL0 modules only
 * ever hold an opaque row token: no bare addresses are exposed. menu.c
 * routing, projection sync, and per-row event accounting stay exactly as
 * they are; this layer exists so menu.c can shrink into a registration
 * hub in follow-up PRs without changing behavior.
 */
/* ctx is the FxZ63PortState* supplied by the Port, matching the
 * z63_fenestra_host_t callback signatures so these plug straight in. */
int z63_svc_menu_register(void *ctx, const z63_extension_desc_t *desc,
                          void **out_handle);
int z63_svc_menu_show(void *ctx, void *handle, int visible);
int z63_svc_menu_unregister(void *ctx, void *handle);
int z63_svc_menu_dispatch(void *ctx, void *handle, uint32_t event,
                          uint32_t value);
int fx_z63_menu_ext_snapshot(FxZ63PortState *port, uint32_t id_code,
                             uint32_t *event, uint32_t *value,
                             uint32_t *generation);
/* Which plugin registered a v1 row, so that it goes when the plugin goes. */
void fx_z63_menu_ext_owner_set(uint32_t slot, uint32_t owner);
void fx_z63_menu_ext_release_owner(FxZ63PortState *port, uint32_t owner);

#endif
