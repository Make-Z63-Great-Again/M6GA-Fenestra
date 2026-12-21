#include "z63_menu.h"

int z63_svc_menu_register(void *ctx, const z63_extension_desc_t *desc,
                          void **out_handle)
{
    return fx_z63_menu_ext_register(ctx, desc, out_handle);
}

int z63_svc_menu_show(void *ctx, void *handle, int visible)
{
    return fx_z63_menu_ext_show(ctx, handle, visible);
}

int z63_svc_menu_unregister(void *ctx, void *handle)
{
    return fx_z63_menu_ext_unregister(ctx, handle);
}

int z63_svc_menu_dispatch(void *ctx, void *handle, uint32_t event,
                          uint32_t value)
{
    return fx_z63_menu_ext_event(ctx, handle, event, value);
}
