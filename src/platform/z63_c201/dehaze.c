#include "dehaze.h"
#include "fenestra_gate.h"
#include "port.h"

extern FxResult fx_z63_dehaze_preimage_check(void) __attribute__((weak));
extern uint32_t fx_z63_photo_setting_get(uint32_t key);
extern uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value);

#if defined(__aarch64__)
static int setting_preimage_ok(void)
{
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd4) ==
           UINT32_C(0x14337dbf);
}
#else
extern int fx_test_z63_dehaze_setting_preimage_ok __attribute__((weak));
static int setting_preimage_ok(void)
{
    return !&fx_test_z63_dehaze_setting_preimage_ok ||
           fx_test_z63_dehaze_setting_preimage_ok != 0;
}
#endif

/* Route B uses the stock C2.01 Picture Control setter.  The DSP Haze ABI is
 * intentionally absent.  Values 1/2/3 are the verified selector domain,
 * while their stock names remain firmware-owned. */
static int s_preimage_checked;
static int s_preimage_ok;
static int s_setting_preimage_ok;
static uint32_t s_original_value;
static uint32_t s_applied_value;
static uint32_t s_strength;
static int s_active;
static int s_last_error = FX_CAPABILITY;

static uint32_t strength_value(uint32_t strength)
{
    return strength;
}

static FxResult write_verify(uint32_t value)
{
    if (fx_z63_photo_setting_set(FX_Z63_DEHAZE_PICTURE_CONTROL_KEY, value) != 1u)
        return FX_IO;
    return fx_z63_photo_setting_get(FX_Z63_DEHAZE_PICTURE_CONTROL_KEY) == value
        ? FX_OK : FX_INTEGRITY;
}

FxResult fx_z63_dehaze_arm(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    if (!fx_z63_dehaze_preimage_check) {
        s_preimage_checked = 1;
        s_preimage_ok = 0;
        s_last_error = FX_CAPABILITY;
        return FX_CAPABILITY;
    }
    FxResult preimages = fx_z63_dehaze_preimage_check();
    s_preimage_checked = 1;
    s_preimage_ok = preimages == FX_OK;
    if (preimages != FX_OK) {
        s_last_error = (int)preimages;
        return preimages;
    }
    s_setting_preimage_ok = setting_preimage_ok();
    if (!s_setting_preimage_ok) {
        s_last_error = FX_INTEGRITY;
        return FX_INTEGRITY;
    }
    uint32_t original = fx_z63_photo_setting_get(FX_Z63_DEHAZE_PICTURE_CONTROL_KEY);
    if (original >= FX_Z63_DEHAZE_STRENGTH_COUNT) {
        s_last_error = FX_STATE;
        return FX_STATE;
    }
    s_original_value = original;
    s_strength = FX_Z63_DEHAZE_STRENGTH_LOW;
    s_applied_value = strength_value(s_strength);
    FxResult result = write_verify(s_applied_value);
    if (result != FX_OK) {
        (void)write_verify(s_original_value);
        s_applied_value = s_original_value;
        s_strength = FX_Z63_DEHAZE_STRENGTH_OFF;
        s_last_error = (int)result;
        return result;
    }
    s_active = 1;
    s_last_error = FX_OK;
    return FX_OK;
}

FxResult fx_z63_dehaze_select(struct FxZ63PortState *port, uint32_t strength)
{
    if (!port || !s_active || strength < FX_Z63_DEHAZE_STRENGTH_LOW ||
        strength >= FX_Z63_DEHAZE_STRENGTH_COUNT)
        return FX_STATE;
    if (!s_setting_preimage_ok || !setting_preimage_ok()) {
        s_last_error = FX_INTEGRITY;
        return FX_INTEGRITY;
    }
    uint32_t previous = s_applied_value;
    FxResult result = write_verify(strength_value(strength));
    if (result != FX_OK) {
        (void)write_verify(previous);
        s_last_error = (int)result;
        return result;
    }
    s_applied_value = strength_value(strength);
    s_strength = strength;
    s_last_error = FX_OK;
    return FX_OK;
}

FxResult fx_z63_dehaze_rollback(struct FxZ63PortState *port)
{
    if (!port) return FX_ARGUMENT;
    if (!s_active) return FX_OK;
    if (!s_setting_preimage_ok || !setting_preimage_ok()) {
        s_last_error = FX_INTEGRITY;
        return FX_INTEGRITY;
    }
    FxResult result = write_verify(s_original_value);
    if (result != FX_OK) {
        s_last_error = (int)result;
        return result;
    }
    s_applied_value = s_original_value;
    s_strength = FX_Z63_DEHAZE_STRENGTH_OFF;
    s_active = 0;
    s_last_error = FX_OK;
    return FX_OK;
}

uint32_t fx_z63_dehaze_strength(void)
{
    return s_active ? s_strength : FX_Z63_DEHAZE_STRENGTH_OFF;
}

const char *fx_z63_dehaze_route(void)
{
    return "picture_control";
}

int fx_z63_dehaze_allowed(const struct FxZ63PortState *port)
{
    return port &&
        fx_z63_fenestra_feature_allowed(port, FX_Z63_DEHAZE_FEATURE);
}

void fx_z63_dehaze_diag(int *preimage, int *provider, int *error,
                        uint32_t *strength, const char **route)
{
    if (preimage)
        *preimage = s_preimage_checked ? (s_preimage_ok ? 1 : -1) : 0;
    if (provider)
        *provider = s_active ? 1 : 0;
    if (error)
        *error = s_last_error;
    if (strength)
        *strength = fx_z63_dehaze_strength();
    if (route)
        *route = fx_z63_dehaze_route();
}

void fx_z63_dehaze_reset(void)
{
    s_preimage_checked = 0;
    s_preimage_ok = 0;
    s_setting_preimage_ok = 0;
    s_original_value = 0u;
    s_applied_value = 0u;
    s_strength = FX_Z63_DEHAZE_STRENGTH_OFF;
    s_active = 0;
    s_last_error = FX_CAPABILITY;
}
