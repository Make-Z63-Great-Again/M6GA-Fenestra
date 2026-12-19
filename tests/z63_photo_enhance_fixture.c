#define FX_Z63_PHOTO_ENHANCE_HOST 1
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_enhance.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

uint32_t fx_test_z63_photo_enhance_stock[2] = {0u, 0u};
uint32_t fx_test_z63_photo_enhance_exposure[FX_Z63_EXPOSURE_TRACKED_COUNT] = {
    100u, 200u, 300u,
};
uint32_t fx_test_z63_photo_enhance_release = 0u;
uint32_t fx_test_z63_photo_enhance_set_calls = 0u;
int fx_test_z63_photo_enhance_preimage_ok = 1;
static int g_feature_allowed = 1;
static int g_record_busy = 0;
static FxZ63PortState g_port;
static uint8_t g_cfg[32];
static uint32_t g_cfg_len;
static int g_cfg_write_fail;

static uint32_t fixture_crc32(const void *data, size_t bytes) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & (0u - (crc & 1u)));
    }
    return ~crc;
}

static void fixture_seal_cfg(void) {
    uint32_t crc = fixture_crc32(g_cfg, 12u);
    memcpy(g_cfg + 12u, &crc, sizeof(crc));
}

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port;
    return id && strcmp(id, FX_Z63_PHOTO_ENHANCE_FEATURE) == 0 && g_feature_allowed;
}

int fx_z63_item51_record_busy(void) { return g_record_busy; }

uint32_t fx_test_z63_photo_enhance_cfg_read(uint8_t *out, uint32_t capacity) {
    if (!out || !capacity) return 0u;
    uint32_t bytes = g_cfg_len < capacity ? g_cfg_len : capacity;
    memcpy(out, g_cfg, bytes);
    return bytes;
}

uint32_t fx_test_z63_photo_enhance_cfg_write(const uint8_t *data, uint32_t bytes) {
    if (g_cfg_write_fail || !data || bytes > sizeof(g_cfg)) return 0u;
    memcpy(g_cfg, data, bytes);
    g_cfg_len = bytes;
    return bytes;
}

static void reset_fixture(void) {
    memset(&g_port, 0, sizeof(g_port));
    fx_z63_photo_enhance_init(&g_port.photo_enhance);
    atomic_store(&g_port.fenestra_master_on, 1u);
    atomic_store(&g_port.fenestra_booted, 1u);
    fx_test_z63_photo_enhance_stock[0] = 0u;
    fx_test_z63_photo_enhance_stock[1] = 0u;
    fx_test_z63_photo_enhance_exposure[0] = 100u;
    fx_test_z63_photo_enhance_exposure[1] = 200u;
    fx_test_z63_photo_enhance_exposure[2] = 300u;
    fx_test_z63_photo_enhance_release = 0u;
    fx_test_z63_photo_enhance_set_calls = 0u;
    fx_test_z63_photo_enhance_preimage_ok = 1;
    g_feature_allowed = 1;
    g_record_busy = 0;
    memset(g_cfg, 0, sizeof(g_cfg));
    g_cfg_len = 0u;
    g_cfg_write_fail = 0;
}

static void reset_port_keep_cfg(void) {
    memset(&g_port, 0, sizeof(g_port));
    fx_z63_photo_enhance_init(&g_port.photo_enhance);
    atomic_store(&g_port.fenestra_master_on, 1u);
    atomic_store(&g_port.fenestra_booted, 1u);
    fx_test_z63_photo_enhance_stock[0] = 0u;
    fx_test_z63_photo_enhance_stock[1] = 0u;
    fx_test_z63_photo_enhance_exposure[0] = 100u;
    fx_test_z63_photo_enhance_exposure[1] = 200u;
    fx_test_z63_photo_enhance_exposure[2] = 300u;
    fx_test_z63_photo_enhance_release = 0u;
    fx_test_z63_photo_enhance_set_calls = 0u;
    fx_test_z63_photo_enhance_preimage_ok = 1;
    g_feature_allowed = 1;
    g_record_busy = 0;
}

static void test_ramp(void) {
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_OFF, 300u, 0u) == 300u);
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_HIGH, 300u, 5u) == 43u);
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_LOW, 300u, 5u) == 86u);
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_HIGH, 20u, 5u) == 20u);
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_HIGH, 43u, 0u) == 8u);
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_HIGH, 64u, 0u) == 8u);
    assert(fx_z63_photo_enhance_smooth_gradient(FX_Z63_FLICKER_SMOOTH_COUNT, 64u, 5u) == 0u);
}

static void test_threshold(void) {
    assert(fx_z63_photo_enhance_dark_threshold(0u, 0u, 20u) == 72u);
    assert(fx_z63_photo_enhance_dark_threshold(0u, 400u, 20u) == 172u);
    assert(fx_z63_photo_enhance_dark_threshold(1u, 400u, 20u) == 216u);
    assert(fx_z63_photo_enhance_dark_threshold(1u, 9999u, 99u) == 1023u);
}

static void test_runtime_filter_lenr_and_rollback(void) {
    reset_fixture();
    FxZ63PortState *p = &g_port;
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_menu_allowed(p) == 1);
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_HIGH) == FX_OK);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);
    assert(fx_z63_photo_enhance_select_dark_current(p, FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED) ==
           FX_OK);
    assert(fx_test_z63_photo_enhance_stock[1] == 0u);

    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 120u) == 120u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 140u) == 121u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 140u) == 122u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 122u) == 122u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_ISO, 201u) == 201u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_ISO, 205u) == 202u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_FNUMBER, 300u) == 300u);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_EXPOSURE_SMOOTHING, 1u) == 1u);

    assert(fx_z63_photo_lenr_should_run(0u, 0u) == 0u);
    assert(fx_z63_photo_lenr_should_run(0u, 400u) == 1u);
    assert(fx_z63_photo_lenr_should_run(1u, 0u) == 1u);
    assert(fx_z63_photo_enhance_select_dark_current(p, FX_Z63_DARK_CURRENT_THRESHOLD_STOCK) ==
           FX_OK);
    assert(fx_z63_photo_lenr_should_run(0u, 400u) == 0u);

    g_record_busy = 1;
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_OFF) == FX_STATE);
    g_record_busy = 0;
    g_feature_allowed = 0;
    assert(fx_z63_photo_enhance_menu_allowed(p) == 0);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 120u) == 120u);
    assert(fx_z63_photo_lenr_should_run(1u, 400u) == 1u);
    g_feature_allowed = 1;

    fx_test_z63_photo_enhance_preimage_ok = 0;
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 120u) == 120u);
    assert(fx_z63_photo_lenr_should_run(0u, 400u) == 0u);
    fx_test_z63_photo_enhance_preimage_ok = 1;

    assert(fx_z63_photo_enhance_select_dark_current(p, FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED) ==
           FX_OK);
    assert(fx_z63_photo_enhance_rollback(p) == FX_OK);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    assert(fx_test_z63_photo_enhance_stock[1] == 0u);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 120u) == 120u);

    fx_z63_photo_enhance_reset(p);
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_COUNT) == FX_STATE);
    assert(fx_z63_photo_enhance_select_dark_current(p, FX_Z63_DARK_CURRENT_THRESHOLD_COUNT) ==
           FX_STATE);

    reset_fixture();
    atomic_store(&p->fenestra_master_on, 0u);
    assert(fx_z63_photo_enhance_menu_allowed(p) == 0);
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_HIGH) == FX_STATE);
    assert(fx_z63_photo_exposure_filter(FX_Z63_KEY_SHUTTER_SPEED, 140u) == 140u);
    assert(fx_z63_photo_lenr_should_run(1u, 400u) == 1u);
    assert(fx_z63_photo_lenr_should_run(0u, 400u) == 0u);
}

static void test_persistence_and_fail_closed(void) {
    reset_fixture();
    FxZ63PortState *p = &g_port;
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_HIGH) == FX_OK);
    assert(fx_z63_photo_enhance_select_dark_current(p, FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED) ==
           FX_OK);
    assert(g_cfg_len == 16u && memcmp(g_cfg, "FXPH1\0\0\0", 8u) == 0);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);

    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_HIGH);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_HIGH);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);
    assert(fx_z63_photo_enhance_rollback(p) == FX_OK);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    assert(g_cfg_len == 16u);

    reset_port_keep_cfg();
    fx_test_z63_photo_enhance_release = 3u;
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    fx_test_z63_photo_enhance_release = 0u;
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_HIGH);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);

    g_cfg[10] = 1u;
    fixture_seal_cfg();
    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    g_cfg[10] = 0u;
    g_cfg[8] = (uint8_t)FX_Z63_FLICKER_SMOOTH_COUNT;
    fixture_seal_cfg();
    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    g_cfg[8] = FX_Z63_FLICKER_SMOOTH_HIGH;
    fixture_seal_cfg();

    g_cfg[g_cfg_len - 1u] ^= 0xffu;
    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);

    /* Recovery after corruption: a menu selection rewrites a sealed record. */
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_LOW) == FX_OK);
    assert(fx_z63_photo_enhance_select_dark_current(
               p, FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED) == FX_OK);
    assert(g_cfg_len == 16u);
    uint32_t recovered_crc = fixture_crc32(g_cfg, 12u);
    assert(memcmp(g_cfg + 12u, &recovered_crc, sizeof(recovered_crc)) == 0);
    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_LOW);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED);
    assert(fx_test_z63_photo_enhance_stock[0] == 1u);

    reset_fixture();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_LOW) == FX_OK);
    g_cfg[0] = 'X';
    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);

    g_cfg_len = 15u;
    reset_port_keep_cfg();
    fx_z63_photo_enhance_arm(p);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);

    reset_fixture();
    fx_z63_photo_enhance_arm(p);
    g_cfg_write_fail = 1;
    assert(fx_z63_photo_enhance_select_flicker(p, FX_Z63_FLICKER_SMOOTH_HIGH) == FX_IO);
    assert(fx_z63_photo_enhance_flicker(p) == FX_Z63_FLICKER_SMOOTH_OFF);
    assert(fx_test_z63_photo_enhance_stock[0] == 0u);
    assert(fx_z63_photo_enhance_select_dark_current(p, FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED) ==
           FX_IO);
    assert(fx_z63_photo_enhance_dark_current(p) == FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    printf("PASS photo enhance: ramp, threshold, DSID filter, LENR gate, cfg persist, rollback\n");
}

int main(void) {
    test_ramp();
    test_threshold();
    test_runtime_filter_lenr_and_rollback();
    test_persistence_and_fail_closed();
    return 0;
}
