#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_enhance.h"
#include "../src/platform/z63_c201/sdk_services/z63_photo_enhance.h"
#include "../src/platform/z63_c201/sdk_services/z63_gate_ops.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

uint32_t fx_test_z63_photo_enhance_stock[2];
uint32_t fx_test_z63_photo_enhance_exposure[FX_Z63_EXPOSURE_TRACKED_COUNT] =
    {100u, 200u, 300u};
uint32_t fx_test_z63_photo_enhance_release;
uint32_t fx_test_z63_photo_enhance_set_calls;
int fx_test_z63_photo_enhance_preimage_ok = 1;

static FxZ63PortState g_port;
static int g_busy;
static uint8_t g_cfg[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES];
static uint32_t g_cfg_len, g_cfg_reads, g_cfg_writes;
static uint32_t g_event_key, g_event_value, g_event_calls;

static const z63_gate_feature_ops_t *g_ops;
int z63_gate_feature_register(const z63_gate_feature_ops_t *ops)
{
    g_ops = ops;
    return 0;
}

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }
int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id)
{
    (void)port;
    return id && strcmp(id, FX_Z63_PHOTO_ENHANCE_FEATURE) == 0;
}
int fx_z63_item51_record_busy(void) { return g_busy; }
void z63_svc_gate_publish_setting(uint32_t key, uint32_t value)
{
    g_event_key = key;
    g_event_value = value;
    ++g_event_calls;
}

uint32_t fx_test_z63_photo_enhance_cfg_read(uint8_t *out, uint32_t capacity)
{
    if (!out || !capacity) return 0u;
    uint32_t bytes = g_cfg_len < capacity ? g_cfg_len : capacity;
    memcpy(out, g_cfg, bytes);
    ++g_cfg_reads;
    return bytes;
}

uint32_t fx_test_z63_photo_enhance_cfg_write(const uint8_t *data, uint32_t bytes)
{
    if (!data || bytes > sizeof(g_cfg)) return 0u;
    memcpy(g_cfg, data, bytes);
    g_cfg_len = bytes;
    ++g_cfg_writes;
    return bytes;
}

int main(void)
{
    memset(&g_port, 0, sizeof(g_port));
    fx_z63_photo_enhance_init(&g_port.photo_enhance);
    atomic_store(&g_port.fenestra_master_on, 1u);
    atomic_store(&g_port.app_ready, 1u);

    FxZ63PhotoEnhanceStatus status;
    assert(z63_svc_photo_enhance_status(&g_port, &status) == FX_OK);
    assert(status.flags == (FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED |
                            FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE |
                            FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY |
                            FX_Z63_PHOTO_ENHANCE_FLAG_READY));
    assert(status.smoothing_stock == 0u && status.lenr_stock == 0u);

    assert(z63_svc_photo_enhance_write_smoothing(&g_port, 1u) == FX_OK);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);
    assert(fx_test_z63_photo_enhance_set_calls == 1u);
    assert(z63_svc_photo_enhance_write_smoothing(&g_port, 2u) == FX_ARGUMENT);
    g_busy = 1;
    assert(z63_svc_photo_enhance_write_smoothing(&g_port, 0u) == FX_BUSY);
    g_busy = 0;

    FxZ63PhotoEnhanceReport report = {1u, 2u, 1u, 43u, 352u, 0u};
    assert(z63_svc_photo_enhance_report(&g_port, &report) == FX_OK);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 120u) == 120u);
    assert(g_event_calls == 1u && g_event_key == FX_Z63_KEY_SHUTTER_SPEED &&
           g_event_value == 120u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 140u) == 121u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 140u) == 122u);
    assert(fx_z63_photo_lenr_should_run(0u, 351u) == 0u);
    assert(fx_z63_photo_lenr_should_run(0u, 352u) == 1u);

    for (uint32_t i = 0u; i < sizeof(g_cfg); ++i)
        g_cfg[i] = (uint8_t)(i + 1u);
    g_cfg_len = sizeof(g_cfg);
    uint8_t raw[FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES];
    uint32_t bytes = 0u;
    assert(z63_svc_photo_enhance_config_read(&g_port, raw, &bytes) == FX_OK);
    assert(bytes == sizeof(raw) && memcmp(raw, g_cfg, sizeof(g_cfg)) == 0);
    raw[0] ^= 0xffu;
    assert(z63_svc_photo_enhance_config_write(&g_port, raw, sizeof(raw)) == FX_OK);
    assert(g_cfg_writes == 1u && g_cfg[0] == raw[0]);
    atomic_store(&g_port.app_ready, 0u);
    assert(z63_svc_photo_enhance_config_read(&g_port, raw, &bytes) == FX_STATE);
    assert(g_cfg_reads == 1u);
    atomic_store(&g_port.app_ready, 1u);

    assert(z63_svc_photo_enhance_clear(&g_port) == FX_OK);
    assert(atomic_load(&g_port.photo_enhance.flicker_smooth) == 0u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 140u) == 140u);
    assert(fx_z63_photo_lenr_should_run(0u, 400u) == 0u);
    /* The first write above found 0: switching off gives that back. */
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    assert(z63_svc_photo_enhance_write_smoothing(&g_port, 1u) == FX_OK);
    fx_test_z63_photo_enhance_stock[0] = 2u; /* the user, in the camera menu */
    assert(z63_svc_photo_enhance_clear(&g_port) == FX_OK);
    assert(fx_test_z63_photo_enhance_stock[0] == 2u);
    /* The menu switch only sends ROLLBACK, a factory reset only RESET. */
    const uint32_t off[2] = {Z63_GATE_OP_ROLLBACK, Z63_GATE_OP_RESET};
    for (uint32_t i = 0u; i < 2u; ++i) {
        fx_test_z63_photo_enhance_stock[0] = 0u;
        assert(z63_svc_photo_enhance_write_smoothing(&g_port, 1u) == FX_OK);
        assert(fx_test_z63_photo_enhance_stock[0] == 1u);
        atomic_store(&g_port.photo_enhance.flicker_smooth, 1u);
        assert(g_ops && z63_gate_ops_call(g_ops, &g_port, off[i]) == 0);
        assert(fx_test_z63_photo_enhance_stock[0] == 0u);
        assert(atomic_load(&g_port.photo_enhance.flicker_smooth) == 0u);
    }
    puts("PASS photo enhance service primitives and hooks");
    return 0;
}
