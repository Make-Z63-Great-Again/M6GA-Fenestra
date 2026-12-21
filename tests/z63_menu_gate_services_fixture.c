#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/sdk_services/z63_menu.h"
#include "../src/platform/z63_c201/sdk_services/z63_gate.h"

/* ---- z63.menu passthrough mocks ---- */
static void *menu_ctx_seen;
static z63_extension_desc_t menu_desc_seen;
static void *menu_handle_seen;
static int menu_visible_seen;
static uint32_t menu_event_seen, menu_value_seen;
static int menu_register_calls, menu_show_calls, menu_unregister_calls;
static int menu_dispatch_calls;

static void *const MENU_HANDLE = (void *)(uintptr_t)0x1234u;

int fx_z63_menu_ext_register(void *ctx, const z63_extension_desc_t *desc,
                             void **out_handle)
{
    menu_register_calls++;
    menu_ctx_seen = ctx;
    if (desc)
        menu_desc_seen = *desc;
    if (out_handle)
        *out_handle = MENU_HANDLE;
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_show(void *ctx, void *handle, int visible)
{
    menu_show_calls++;
    menu_ctx_seen = ctx;
    menu_handle_seen = handle;
    menu_visible_seen = visible;
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_unregister(void *ctx, void *handle)
{
    menu_unregister_calls++;
    menu_ctx_seen = ctx;
    menu_handle_seen = handle;
    return Z63_GATE_OK;
}

int fx_z63_menu_ext_event(void *ctx, void *handle, uint32_t event,
                          uint32_t value)
{
    menu_dispatch_calls++;
    menu_ctx_seen = ctx;
    menu_handle_seen = handle;
    menu_event_seen = event;
    menu_value_seen = value;
    return Z63_GATE_ERR_GATED;
}

/* ---- z63.gate mocks ---- */
static FxZ63PortState *gate_port_seen;
static uint32_t gate_id_seen;
static int gate_on_seen;
static int gate_enabled_result;
static int gate_set_result;
static int gate_restore_result;
static int gate_enabled_calls, gate_set_calls, gate_restore_calls;
static int gate_save_calls, gate_save_master, gate_save_result;
static uint64_t gate_save_mask;

int fx_z63_fenestra_gate_set_master(FxZ63PortState *port, int on)
{
    (void)port; (void)on;
    assert(0 && "gate service must not call set_master");
    return Z63_GATE_ERR_INVALID;
}

int fx_z63_fenestra_gate_set_feature(FxZ63PortState *port, uint32_t id_code,
                                     int on)
{
    gate_set_calls++;
    gate_port_seen = port;
    gate_id_seen = id_code;
    gate_on_seen = on;
    return gate_set_result;
}

int fx_z63_fenestra_gate_feature_enabled(const FxZ63PortState *port,
                                         uint32_t id_code)
{
    gate_enabled_calls++;
    gate_port_seen = (FxZ63PortState *)port;
    gate_id_seen = id_code;
    return gate_enabled_result;
}

int fx_z63_fenestra_gate_restore_factory(FxZ63PortState *port)
{
    gate_restore_calls++;
    gate_port_seen = port;
    return gate_restore_result;
}

static int mock_state_save(void *ctx, int master_on, uint64_t enabled_mask)
{
    assert(ctx == (void *)&gate_save_master);
    gate_save_calls++;
    gate_save_master = master_on;
    gate_save_mask = enabled_mask;
    return gate_save_result;
}

static FxZ63PortState g_port;

static void test_menu_service(void)
{
    int ctx_sentinel = 0;
    z63_extension_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.id_code = 0x5A5Au;
    desc.row_id = 7u;
    void *handle = 0;

    assert(z63_svc_menu_register(&ctx_sentinel, &desc, &handle) == Z63_GATE_OK);
    assert(menu_register_calls == 1);
    assert(menu_ctx_seen == &ctx_sentinel);
    assert(menu_desc_seen.id_code == 0x5A5Au);
    assert(handle == MENU_HANDLE);

    assert(z63_svc_menu_show(&ctx_sentinel, handle, 1) == Z63_GATE_OK);
    assert(menu_show_calls == 1);
    assert(menu_handle_seen == MENU_HANDLE);
    assert(menu_visible_seen == 1);

    assert(z63_svc_menu_dispatch(&ctx_sentinel, handle, 3u, 9u) ==
           Z63_GATE_ERR_GATED);
    assert(menu_dispatch_calls == 1);
    assert(menu_event_seen == 3u && menu_value_seen == 9u);

    assert(z63_svc_menu_unregister(&ctx_sentinel, handle) == Z63_GATE_OK);
    assert(menu_unregister_calls == 1);
    assert(menu_handle_seen == MENU_HANDLE);

    /* Service passes NULL through to the existing validation. */
    assert(z63_svc_menu_register(0, 0, 0) == Z63_GATE_OK);
    assert(menu_ctx_seen == 0);
    assert(menu_register_calls == 2);
}

static void test_gate_service(void)
{
    memset(&g_port, 0, sizeof(g_port));

    gate_enabled_result = 1;
    assert(z63_svc_gate_get(&g_port, 0x22u) == 1);
    assert(gate_enabled_calls == 1 && gate_port_seen == &g_port);
    assert(gate_id_seen == 0x22u);

    gate_set_result = Z63_GATE_ERR_STATE;
    assert(z63_svc_gate_set(&g_port, 0x33u, 1) == Z63_GATE_ERR_STATE);
    assert(gate_set_calls == 1 && gate_id_seen == 0x33u && gate_on_seen == 1);

    gate_restore_result = Z63_GATE_OK;
    assert(z63_svc_gate_restore_factory(&g_port) == Z63_GATE_OK);
    assert(gate_restore_calls == 1 && gate_port_seen == &g_port);
}

static void test_gate_persist_app_ready_guard(void)
{
    memset(&g_port, 0, sizeof(g_port));
    g_port.fenestra_adapter.initialized = 1;
    g_port.fenestra_adapter.host.ctx = &gate_save_master;
    g_port.fenestra_adapter.host.state_save = mock_state_save;
    g_port.fenestra_adapter.gate.master_on = 1;
    g_port.fenestra_adapter.gate.enabled_mask = UINT64_C(0x5);

    assert(z63_svc_gate_persist(0) == Z63_GATE_ERR_INVALID);

    /* Before APP_READY: rejected, card write never attempted. */
    gate_save_calls = 0;
    assert(z63_svc_gate_persist(&g_port) == Z63_GATE_ERR_STATE);
    assert(gate_save_calls == 0);

    /* APP_READY but gate not booted yet: still no write. */
    atomic_store_explicit(&g_port.app_ready, 1u, memory_order_release);
    assert(z63_svc_gate_persist(&g_port) == Z63_GATE_ERR_INVALID);
    assert(gate_save_calls == 0);

    atomic_store_explicit(&g_port.fenestra_booted, 1u, memory_order_release);
    gate_save_result = 0;
    assert(z63_svc_gate_persist(&g_port) == Z63_GATE_OK);
    assert(gate_save_calls == 1);
    assert(gate_save_master == 1);
    assert(gate_save_mask == UINT64_C(0x5));

    gate_save_result = -8;
    assert(z63_svc_gate_persist(&g_port) == Z63_GATE_ERR_STORE);
    assert(gate_save_calls == 2);

    /* Missing host callback reports store error, not success. */
    g_port.fenestra_adapter.host.state_save = 0;
    assert(z63_svc_gate_persist(&g_port) == Z63_GATE_ERR_STORE);
}

int main(void)
{
    test_menu_service();
    test_gate_service();
    test_gate_persist_app_ready_guard();
    printf("z63 menu/gate services: all assertions passed\n");
    return 0;
}
