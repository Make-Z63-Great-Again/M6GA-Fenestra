#include "z63_fenestra_adapter.h"
#include "../../core/extension_gate/z63_feature_catalog.h"

static int has_provider(const z63_extension_desc_t *desc)
{
    return desc && desc->provider && desc->provider[0];
}

static int adapter_feature_arm(void *ctx, const z63_extension_desc_t *desc)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;

    if (desc->kind == Z63_EXT_KIND_FONT) {
        int result;
        if (!adapter->font) {
            adapter->font_last_result = Z63_GATE_ERR_INVALID;
            return adapter->font_last_result;
        }
        result = z63_font_enable(adapter->font, adapter->font_path);
        adapter->font_last_result = result;
        if (result < 0) {
            adapter->font_armed = 0;
            return Z63_GATE_ERR_ARM;
        }
        adapter->font_armed = 1;
        return Z63_GATE_OK;
    }
    if (adapter->host.feature_arm) {
        return adapter->host.feature_arm(adapter->host.ctx, desc);
    }
    return has_provider(desc) ? Z63_GATE_ERR_ARM : Z63_GATE_OK;
}

static int restore_font(z63_fenestra_adapter_t *adapter)
{
    int result;
    if (!adapter->font) {
        adapter->font_armed = 0;
        return Z63_GATE_OK;
    }
    result = z63_font_restore_stock(adapter->font);
    if (result == Z63_FONT_OK || result == Z63_FONT_ERR_NOT_ACTIVE) {
        adapter->font_armed = 0;
        if (result == Z63_FONT_OK) {
            adapter->font_last_result = Z63_FONT_OK;
        }
        return Z63_GATE_OK;
    }
    adapter->font_last_result = result;
    return Z63_GATE_ERR_ROLLBACK;
}

static int adapter_feature_rollback(void *ctx, const z63_extension_desc_t *desc)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;

    if (desc->kind == Z63_EXT_KIND_FONT) {
        return restore_font(adapter);
    }
    if (adapter->host.feature_rollback) {
        return adapter->host.feature_rollback(adapter->host.ctx, desc);
    }
    return has_provider(desc) ? Z63_GATE_ERR_ROLLBACK : Z63_GATE_OK;
}

static int adapter_feature_reset(void *ctx, const z63_extension_desc_t *desc)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;

    if (desc->kind == Z63_EXT_KIND_FONT) {
        return Z63_GATE_OK;
    }
    if (adapter->host.feature_reset) {
        return adapter->host.feature_reset(adapter->host.ctx, desc);
    }
    return Z63_GATE_OK;
}

static int adapter_menu_register(void *ctx, const z63_extension_desc_t *desc,
                                 void **out_handle)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;
    if (!adapter->host.menu_register) {
        return Z63_GATE_ERR_MENU;
    }
    return adapter->host.menu_register(adapter->host.ctx, desc, out_handle);
}

static int adapter_menu_show(void *ctx, void *handle, int visible)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;
    if (!adapter->host.menu_show) {
        return Z63_GATE_ERR_MENU;
    }
    return adapter->host.menu_show(adapter->host.ctx, handle, visible);
}

static int adapter_menu_unregister(void *ctx, void *handle)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;
    if (!adapter->host.menu_unregister) {
        return Z63_GATE_ERR_MENU;
    }
    return adapter->host.menu_unregister(adapter->host.ctx, handle);
}

static int adapter_menu_event(void *ctx, void *handle, uint32_t event,
                              uint32_t value)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;
    if (!adapter->host.menu_event) {
        return Z63_GATE_ERR_MENU;
    }
    return adapter->host.menu_event(adapter->host.ctx, handle, event, value);
}

static int adapter_state_load(void *ctx, int *out_master_on,
                              uint32_t *out_enabled_mask)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;
    if (!adapter->host.state_load) {
        return 0;
    }
    return adapter->host.state_load(adapter->host.ctx, out_master_on,
                                    out_enabled_mask);
}

static int adapter_state_save(void *ctx, int master_on, uint32_t enabled_mask)
{
    z63_fenestra_adapter_t *adapter = (z63_fenestra_adapter_t *)ctx;
    if (!adapter->host.state_save) {
        return Z63_GATE_ERR_STORE;
    }
    return adapter->host.state_save(adapter->host.ctx, master_on,
                                    enabled_mask);
}

int z63_fenestra_adapter_init(z63_fenestra_adapter_t *adapter,
                              const z63_fenestra_host_t *host,
                              const struct z63_font_ops *font,
                              const char *font_path)
{
    z63_extension_port_ops_t port;
    const z63_extension_desc_t *catalog;
    size_t count = 0u;

    if (!adapter || !host) {
        return Z63_GATE_ERR_INVALID;
    }
    for (uint32_t i = 0u; i < (uint32_t)sizeof(*adapter); ++i) {
        ((uint8_t *)adapter)[i] = 0u;
    }
    adapter->host = *host;
    adapter->font = font;
    adapter->font_path = font_path ? font_path : Z63_FENESTRA_FONT_PATH;
    adapter->font_last_result = Z63_FONT_ERR_NOT_ACTIVE;
    adapter->init_result = Z63_GATE_OK;

    port.ctx = adapter;
    port.feature_arm = adapter_feature_arm;
    port.feature_rollback = adapter_feature_rollback;
    port.feature_reset = adapter_feature_reset;
    port.menu_register = adapter_menu_register;
    port.menu_show = adapter_menu_show;
    port.menu_unregister = adapter_menu_unregister;
    port.menu_event = adapter_menu_event;
    port.state_load = adapter_state_load;
    port.state_save = adapter_state_save;

    if (z63_extension_gate_init(&adapter->gate, &port, 1) != Z63_GATE_OK) {
        adapter->init_result = Z63_GATE_ERR_INVALID;
        return Z63_GATE_ERR_INVALID;
    }
    catalog = z63_feature_catalog(&count);
    for (size_t i = 0u; i < count; ++i) {
        if (z63_extension_gate_register(&adapter->gate, &catalog[i]) < 0) {
            adapter->last_result = Z63_GATE_ERR_INVALID;
            continue;
        }
    }
    adapter->initialized = 1;
    return Z63_GATE_OK;
}

int z63_fenestra_adapter_boot(z63_fenestra_adapter_t *adapter)
{
    if (!adapter || !adapter->initialized) {
        return Z63_GATE_ERR_INVALID;
    }
    /*
     * Individual provider/font/menu failures stay visible in gate masks and
     * font_last_result. Boot itself only fails for an invalid state machine.
     */
    adapter->last_result = z63_extension_gate_boot(&adapter->gate);
    return Z63_GATE_OK;
}

int z63_fenestra_adapter_set_master(z63_fenestra_adapter_t *adapter, int on)
{
    if (!adapter || !adapter->initialized) {
        return Z63_GATE_ERR_INVALID;
    }
    adapter->last_result = z63_extension_gate_set_master(&adapter->gate, on);
    return adapter->last_result;
}

int z63_fenestra_adapter_set_feature(z63_fenestra_adapter_t *adapter,
                                     uint32_t id_code, int on)
{
    if (!adapter || !adapter->initialized) {
        return Z63_GATE_ERR_INVALID;
    }
    adapter->last_result =
        z63_extension_gate_set_feature(&adapter->gate, id_code, on);
    return adapter->last_result;
}

int z63_fenestra_adapter_restore_factory(z63_fenestra_adapter_t *adapter)
{
    if (!adapter || !adapter->initialized) {
        return Z63_GATE_ERR_INVALID;
    }
    adapter->last_result = z63_extension_gate_restore_factory(&adapter->gate);
    return adapter->last_result;
}

int z63_fenestra_adapter_dispatch(z63_fenestra_adapter_t *adapter,
                                  void *row_handle, uint32_t event,
                                  uint32_t value)
{
    if (!adapter || !adapter->initialized) {
        return Z63_GATE_ERR_INVALID;
    }
    return z63_extension_gate_dispatch(&adapter->gate, row_handle, event,
                                       value);
}

int z63_fenestra_adapter_feature_allowed(const z63_fenestra_adapter_t *adapter,
                                         const char *id)
{
    if (!adapter || !adapter->initialized) {
        return 0;
    }
    return z63_extension_gate_feature_allowed(&adapter->gate, id);
}

int z63_fenestra_adapter_feature_enabled(const z63_fenestra_adapter_t *adapter,
                                         uint32_t id_code)
{
    if (!adapter || !adapter->initialized) {
        return 0;
    }
    return z63_extension_gate_feature_enabled(&adapter->gate, id_code);
}
