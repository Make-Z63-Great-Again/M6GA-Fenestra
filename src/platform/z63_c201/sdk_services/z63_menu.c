#include "z63_menu.h"
#include "z63_menu_ids.h"
#include "fenestra_memory.h"

/* Zero for rows no plugin registered through z63.menu v1. */
static uint32_t s_row_owner[Z63_GATE_MAX_FEATURES];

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
            atomic_store_explicit(&port->menu_ext_generation[i], 0u,
                                  memory_order_release);
            s_row_owner[i] = 0u;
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
    s_row_owner[idx] = 0u;
    memset(&port->ext_rows[idx], 0, sizeof(port->ext_rows[idx]));
    atomic_store_explicit(&port->menu_ext_generation[idx], 0u,
                          memory_order_release);
    fx_z63_menu_sync_setup(port);
    return Z63_GATE_OK;
}

void fx_z63_menu_ext_owner_set(uint32_t slot, uint32_t owner)
{
    if (slot < Z63_GATE_MAX_FEATURES) s_row_owner[slot] = owner;
}

void fx_z63_menu_ext_release_owner(FxZ63PortState *port, uint32_t owner)
{
    for (uint32_t i = 0u; port && owner && i < Z63_GATE_MAX_FEATURES; ++i) {
        if (s_row_owner[i] != owner) continue;
        s_row_owner[i] = 0u;
        (void)fx_z63_menu_ext_unregister(port, &port->ext_rows[i]);
    }
}

int fx_z63_menu_ext_event(void *ctx, void *handle, uint32_t event,
                          uint32_t value)
{
    FxZ63PortState *port = (FxZ63PortState *)ctx;
    int idx = ext_slot_index(port, handle);
    if (idx < 0 || !port->ext_rows[idx].in_use || !port->ext_rows[idx].visible)
        return Z63_GATE_ERR_GATED;
    FxZ63NativeExtRow *slot = &port->ext_rows[idx];
    uint32_t old_event = __atomic_load_n(&slot->last_event, __ATOMIC_ACQUIRE);
    uint32_t old_value = __atomic_load_n(&slot->last_value, __ATOMIC_ACQUIRE);
    __atomic_add_fetch(&slot->event_count, 1u, __ATOMIC_ACQ_REL);
    if (old_event != event || old_value != value) {
        __atomic_store_n(&slot->last_event, event, __ATOMIC_RELEASE);
        __atomic_store_n(&slot->last_value, value, __ATOMIC_RELEASE);
        atomic_fetch_add_explicit(&port->menu_ext_generation[idx], 1u,
                                  memory_order_release);
    }
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_snapshot(FxZ63PortState *port, uint32_t id_code,
                             uint32_t *event, uint32_t *value,
                             uint32_t *generation) {
    if (!port || !id_code) return 0;
    for (uint32_t i = 0u; i < Z63_GATE_MAX_FEATURES; ++i) {
        FxZ63NativeExtRow *slot = &port->ext_rows[i];
        if (!slot->in_use || slot->desc.id_code != id_code) continue;
        uint32_t g = atomic_load_explicit(&port->menu_ext_generation[i],
                                          memory_order_acquire);
        uint32_t e = __atomic_load_n(&slot->last_event, __ATOMIC_ACQUIRE);
        uint32_t v = __atomic_load_n(&slot->last_value, __ATOMIC_ACQUIRE);
        if (event) *event = e;
        if (value) *value = v;
        if (generation) *generation = g;
        return 1;
    }
    return 0;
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
