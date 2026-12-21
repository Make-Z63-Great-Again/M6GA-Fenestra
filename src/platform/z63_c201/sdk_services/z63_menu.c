#include "z63_menu.h"
#include "z63_menu_ids.h"
#include "fenestra_memory.h"

static int ext_slot_index(const FxZ63PortState *port, const void *handle)
{
    if (!port || !handle)
        return -1;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        if (&port->ext_rows[i] == (const FxZ63NativeExtRow *)handle)
            return (int)i;
    }
    return -1;
}

int fx_z63_menu_ext_register(void *ctx, const z63_extension_desc_t *desc,
                             void **out_handle)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    if (!port || !desc || !out_handle)
        return Z63_GATE_ERR_INVALID;
    *out_handle = 0;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        if (!port->ext_rows[i].in_use) {
            memset(&port->ext_rows[i], 0, sizeof(port->ext_rows[i]));
            port->ext_rows[i].desc = *desc;
            port->ext_rows[i].in_use = 1u;
            port->ext_rows[i].visible = 0u;
            port->ext_rows[i].dense_text_id = EXT_TEXT_BASE + i;
            *out_handle = &port->ext_rows[i];
            return Z63_GATE_OK;
        }
    }
    return Z63_GATE_ERR_FULL;
}

int fx_z63_menu_ext_show(void *ctx, void *handle, int visible)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use)
        return Z63_GATE_ERR_MENU;
    port->ext_rows[idx].visible = visible ? 1u : 0u;
    fx_z63_menu_sync_setup(port);
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_unregister(void *ctx, void *handle)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use)
        return Z63_GATE_ERR_MENU;
    memset(&port->ext_rows[idx], 0, sizeof(port->ext_rows[idx]));
    fx_z63_menu_sync_setup(port);
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_event(void *ctx, void *handle, uint32_t event,
                          uint32_t value)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use || !port->ext_rows[idx].visible)
        return Z63_GATE_ERR_GATED;
    port->ext_rows[idx].event_count++;
    port->ext_rows[idx].last_event = event;
    port->ext_rows[idx].last_value = value;
    return Z63_GATE_OK;
}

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
