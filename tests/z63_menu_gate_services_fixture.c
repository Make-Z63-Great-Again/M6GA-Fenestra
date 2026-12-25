#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/platform/z63_c201/port.h"
#include "fenestra_z63_sdk.h"
#include "../src/platform/z63_c201/sdk_services/z63_menu.h"
#include "../src/platform/z63_c201/sdk_services/z63_gate.h"

void fx_z63_af_overlay_port_reset(FxZ63PortState *port)
{
    if (port)
        atomic_store_explicit(&port->item51.af_overlay, 0u, memory_order_release);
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
static int menu_sync_calls;

void fx_z63_menu_sync_setup(FxZ63PortState *port)
{
    assert(port == &g_port);
    menu_sync_calls++;
}

static void test_menu_service(void)
{
    memset(&g_port, 0, sizeof(g_port));
    z63_extension_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.id_code = 0x5A5Au;
    desc.row_id = 7u;
    void *handle = 0;

    menu_sync_calls = 0;
    assert(z63_svc_menu_register(&g_port, &desc, &handle) == Z63_GATE_OK);
    assert(handle == &g_port.ext_rows[0]);
    assert(g_port.ext_rows[0].in_use == 1u);
    assert(g_port.ext_rows[0].desc.id_code == 0x5A5Au);
    assert(g_port.ext_rows[0].dense_text_id == 3368u);

    assert(z63_svc_menu_dispatch(&g_port, handle, 3u, 9u) ==
           Z63_GATE_ERR_GATED);
    assert(g_port.ext_rows[0].event_count == 0u);

    assert(z63_svc_menu_show(&g_port, handle, 1) == Z63_GATE_OK);
    assert(g_port.ext_rows[0].visible == 1u);
    assert(menu_sync_calls == 1);

    assert(z63_svc_menu_dispatch(&g_port, handle, 3u, 9u) == Z63_GATE_OK);
    assert(g_port.ext_rows[0].event_count == 1u);
    assert(g_port.ext_rows[0].last_event == 3u);
    assert(g_port.ext_rows[0].last_value == 9u);

    assert(z63_svc_menu_unregister(&g_port, handle) == Z63_GATE_OK);
    assert(g_port.ext_rows[0].in_use == 0u);
    assert(menu_sync_calls == 2);

    assert(z63_svc_menu_register(0, 0, 0) == Z63_GATE_ERR_INVALID);
    assert(z63_svc_menu_register(&g_port, 0, 0) == Z63_GATE_ERR_INVALID);
}

static void test_gate_record_codec(void)
{
    static const uint8_t v4[] = {
        0x46,0x58,0x47,0x54,0x34,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
        0xf0,0xde,0x9c,0x9a,0x78,0x56,0x34,0x12,0xb5,0x55,0x79,0x4e,
    };
    static const uint8_t v4_with_dev_bits[] = {
        0x46,0x58,0x47,0x54,0x34,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
        0xf0,0xde,0xbc,0xda,0x78,0x56,0x34,0x12,0xca,0x08,0x26,0x11,
    };
    static const uint8_t v3_old_bits[] = {
        0x46,0x58,0x47,0x54,0x33,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
        0x00,0x00,0x20,0x40,0x00,0x00,0x00,0x00,0xaa,0x2d,0x73,0x97,
    };
    static const uint8_t v2[] = {
        0x46,0x58,0x47,0x54,0x32,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
        0x78,0x56,0x34,0x12,0xe3,0x0c,0x92,0x87,
    };
    static const uint8_t v1[] = {
        0x46,0x58,0x47,0x54,0x31,0x00,0x00,0x00,0x01,0x00,0x00,0x00,
        0x3b,0xd0,0xf5,0xc4,
    };
    uint8_t raw[Z63_GATE_RECORD_BYTES];
    int master = 0;
    uint64_t mask = 0u;

    assert(z63_gate_record_encode(1, UINT64_C(0x12345678dabcdef0), raw) ==
           Z63_GATE_OK);
    assert(memcmp(raw, v4, sizeof(v4)) == 0);
    assert(z63_gate_record_decode(raw, sizeof(v4), &master, &mask) ==
           Z63_GATE_OK);
    assert(master == 1);
    assert(mask == UINT64_C(0x123456789a9cdef0));
    assert(z63_gate_record_decode(v4_with_dev_bits, sizeof(v4_with_dev_bits),
                                  &master, &mask) == Z63_GATE_OK);
    assert(master == 1);
    assert(mask == UINT64_C(0x123456789a9cdef0));

    assert(z63_gate_record_decode(v3_old_bits, sizeof(v3_old_bits), &master, &mask) ==
           Z63_GATE_OK);
    assert(master == 1 && mask == 0u);
    assert(z63_gate_record_decode(v2, sizeof(v2), &master, &mask) ==
           Z63_GATE_OK);
    assert(master == 1 && mask == UINT64_C(0x12145678));
    assert(z63_gate_record_decode(v1, sizeof(v1), &master, &mask) ==
           Z63_GATE_OK);
    assert(master == 1 && mask == UINT64_C(0x01dfffff));

    raw[sizeof(raw) - 1u] ^= 1u;
    assert(z63_gate_record_decode(raw, sizeof(raw), &master, &mask) ==
           Z63_GATE_ERR_STATE);
    assert(z63_gate_record_decode(v4, 19u, &master, &mask) ==
           Z63_GATE_ERR_STATE);
    assert(z63_gate_record_decode(0, sizeof(v4), &master, &mask) ==
           Z63_GATE_ERR_INVALID);
}

static void test_gate_port_mirrors(void)
{
    memset(&g_port, 0, sizeof(g_port));
    g_port.fenestra_adapter.font_armed = 1;
    g_port.fenestra_adapter.gate.master_on = 1;
    atomic_store_explicit(&g_port.item51.af_overlay, 1u, memory_order_release);
    z63_gate_sync_port_mirrors(&g_port);
    assert(atomic_load_explicit(&g_port.font_active, memory_order_acquire) == 1u);
    assert(atomic_load_explicit(&g_port.fenestra_master_on,
                                memory_order_acquire) == 1u);
    assert(atomic_load_explicit(&g_port.item51.master,
                                memory_order_acquire) == FX_Z63_MASTER_ON);
    assert(atomic_load_explicit(&g_port.item51.af_overlay,
                                memory_order_acquire) == 1u);

    g_port.fenestra_adapter.gate.master_on = 0;
    z63_gate_sync_port_mirrors(&g_port);
    assert(atomic_load_explicit(&g_port.fenestra_master_on,
                                memory_order_acquire) == 0u);
    assert(atomic_load_explicit(&g_port.item51.master,
                                memory_order_acquire) == FX_Z63_MASTER_OFF);
    assert(atomic_load_explicit(&g_port.item51.af_overlay,
                                memory_order_acquire) == 0u);
}

static void test_gate_service(void)
{
    memset(&g_port, 0, sizeof(g_port));

    /* Before the saved switches are loaded there is no answer to give. */
    gate_enabled_result = 1;
    assert(z63_svc_gate_get(&g_port, 0x22u) == Z63_GATE_ERR_STATE);
    assert(gate_enabled_calls == 0);
    atomic_store_explicit(&g_port.fenestra_booted, 1u, memory_order_release);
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

static void test_gate_event_queue(void)
{
    uint32_t sequence = 0u, kind = 0u, key = 0u, value = 0u;
    while (z63_svc_gate_take_event(&sequence, &kind, &key, &value))
        ;
    z63_svc_gate_publish_setting(0x2000437u, 140u);
    assert(z63_svc_gate_take_event(&sequence, &kind, &key, &value));
    assert(sequence != 0u && kind == FX_Z63_GATE_EVENT_SETTING &&
           key == 0x2000437u && value == 140u);
    assert(!z63_svc_gate_take_event(&sequence, &kind, &key, &value));
}

int main(void)
{
    test_menu_service();
    test_gate_record_codec();
    test_gate_port_mirrors();
    test_gate_service();
    test_gate_persist_app_ready_guard();
    test_gate_event_queue();
    printf("z63 menu/gate services: all assertions passed\n");
    return 0;
}
