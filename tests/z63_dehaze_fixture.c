#include "../src/platform/z63_c201/sdk_services/z63_dehaze.h"
#include "../src/platform/z63_c201/preimage.h"
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define DEHAZE_BASE UINT64_C(0x40160000)

static int mapped = 1;
static uint32_t setting_value;
int fx_test_z63_dehaze_setting_preimage_ok = 1;

uint32_t fx_z63_photo_setting_get(uint32_t key)
{
    return key == FX_Z63_DEHAZE_PICTURE_CONTROL_KEY ? setting_value : 0u;
}

uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value)
{
    if (key != FX_Z63_DEHAZE_PICTURE_CONTROL_KEY) return 0u;
    setting_value = value;
    return 1u;
}

static uint8_t classifier[0x40];
static uint8_t limit[0x24];
static uint8_t dispatch_table[0x4c];
static uint8_t ceva_table[0x100];
static uint8_t ceva_nop[0x0e];

static const struct {
    uint64_t address;
    uint32_t bytes;
    uint8_t *buf;
} k_windows[] = {
    {UINT64_C(0x40C9076C), sizeof(classifier), classifier},
    {UINT64_C(0x40C90B94), sizeof(limit), limit},
    {UINT64_C(0x41878FC4), sizeof(dispatch_table), dispatch_table},
    {UINT64_C(0x41884988), sizeof(ceva_table), ceva_table},
    {UINT64_C(0x418F2790), sizeof(ceva_nop), ceva_nop},
};

FxZ63Preimage fx_z63_dehaze_preimages[6];
FxZ63Preimage fx_z63_item51_preimages[1] = {{0u, 0u, 0u, {0}}};
FxZ63Preimage fx_z63_raw_precapture_preimages[1] = {{0u, 0u, 0u, {0}}};
FxZ63Preimage fx_z63_wav_shutter_preimages[1] = {{0u, 0u, 0u, {0}}};
FxZ63Preimage fx_z63_c6_preimages[1] = {{0u, 0u, 0u, {0}}};
FxZ63Preimage fx_z63_c24_preimages[1] = {{0u, 0u, 0u, {0}}};

int fx_z63_test_preimage_mapped(uint64_t address, uint32_t bytes)
{
    if (!mapped)
        return 0;
    for (unsigned i = 0u; i < sizeof(k_windows) / sizeof(k_windows[0]); ++i) {
        if (address == (uint64_t)(uintptr_t)k_windows[i].buf &&
            bytes == k_windows[i].bytes)
            return 1;
    }
    return 0;
}

void *fx_memset(void *dst, int value, size_t bytes)
{
    return memset(dst, value, bytes);
}

void *fx_memcpy(void *dst, const void *src, size_t bytes)
{
    return memcpy(dst, src, bytes);
}

int fx_memcmp(const void *left, const void *right, size_t bytes)
{
    return memcmp(left, right, bytes);
}

static void load_windows(const char *path)
{
    FILE *file = fopen(path, "rb");
    assert(file);
    for (unsigned i = 0u; i < sizeof(k_windows) / sizeof(k_windows[0]); ++i) {
        uint64_t offset = k_windows[i].address - DEHAZE_BASE;
        assert(offset <= (uint64_t)LONG_MAX);
        assert(fseek(file, (long)offset, SEEK_SET) == 0);
        assert(fread(k_windows[i].buf, 1u, k_windows[i].bytes, file) ==
               k_windows[i].bytes);
        fx_z63_dehaze_preimages[i].address =
            (uint64_t)(uintptr_t)k_windows[i].buf;
        fx_z63_dehaze_preimages[i].bytes = k_windows[i].bytes;
        fx_z63_dehaze_preimages[i].flags = 0u;
        fx_sha256(k_windows[i].buf, k_windows[i].bytes,
                  fx_z63_dehaze_preimages[i].digest);
    }
    fclose(file);
    memset(&fx_z63_dehaze_preimages[5], 0, sizeof(fx_z63_dehaze_preimages[5]));
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    load_windows(argv[1]);
    assert(fx_z63_dehaze_preimage_check() == FX_OK);
    assert(z63_svc_dehaze_preimage_check() == FX_OK);
    int preimage = 99, provider = 99, error = 99;
    uint32_t strength = 99u;
    const char *route = 0;
    fx_z63_dehaze_diag(&preimage, &provider, &error, &strength, &route);
    assert(preimage == 0 && provider == 0 && error == FX_CAPABILITY &&
           strength == FX_Z63_DEHAZE_STRENGTH_OFF &&
           route && strcmp(route, "picture_control") == 0);
    assert(fx_z63_dehaze_request_toggle() == 0);
    z63_svc_dehaze_attach();
    assert(fx_z63_dehaze_request_toggle() == 1);
    assert(fx_z63_dehaze_request_toggle() == 1);
    assert(z63_svc_dehaze_take_toggle() == 1u);
    assert(z63_svc_dehaze_take_toggle() == 1u);
    assert(z63_svc_dehaze_take_toggle() == 0u);
    assert(z63_svc_dehaze_setting_preimage_ok() == 1);
    setting_value = 0u;
    assert(z63_svc_dehaze_setting_get() == 0u);
    uint32_t set_result = 0u, readback = 0u;
    z63_svc_dehaze_setting_write(FX_Z63_DEHAZE_STRENGTH_HIGH,
                                 &set_result, &readback);
    assert(set_result == 1u && readback == FX_Z63_DEHAZE_STRENGTH_HIGH);
    assert(z63_svc_dehaze_setting_get() == FX_Z63_DEHAZE_STRENGTH_HIGH);
    FxZ63DehazeReport report = {1u, FX_Z63_DEHAZE_STRENGTH_HIGH, 1u, 1u, FX_OK, 0};
    z63_svc_dehaze_report(&report);
    fx_z63_dehaze_diag(&preimage, &provider, &error, &strength, &route);
    assert(preimage == 1 && provider == 1 && error == FX_OK &&
           strength == FX_Z63_DEHAZE_STRENGTH_HIGH);
    z63_svc_dehaze_detach();
    assert(fx_z63_dehaze_strength() == FX_Z63_DEHAZE_STRENGTH_OFF);
    fx_z63_dehaze_diag(&preimage, &provider, &error, &strength, &route);
    assert(preimage == 0 && provider == 0 && error == FX_CAPABILITY &&
           strength == FX_Z63_DEHAZE_STRENGTH_OFF);
    z63_svc_dehaze_attach();
    fx_z63_dehaze_reset();
    fx_test_z63_dehaze_setting_preimage_ok = 0;
    assert(z63_svc_dehaze_setting_preimage_ok() == 0);
    fx_test_z63_dehaze_setting_preimage_ok = 1;

    for (unsigned i = 0u; i < sizeof(k_windows) / sizeof(k_windows[0]); ++i) {
        uint8_t old = *k_windows[i].buf;
        *k_windows[i].buf = (uint8_t)(old ^ 0x5au);
        assert(fx_z63_dehaze_preimage_check() == FX_INTEGRITY);
        assert(z63_svc_dehaze_preimage_check() == FX_INTEGRITY);
        *k_windows[i].buf = old;
        assert(fx_z63_dehaze_preimage_check() == FX_OK);
    }

    mapped = 0;
    assert(fx_z63_dehaze_preimage_check() == FX_INTEGRITY);
    mapped = 1;
    fx_z63_dehaze_preimages[0].flags = 1u;
    assert(fx_z63_dehaze_preimage_check() == FX_INTEGRITY);
    fx_z63_dehaze_preimages[0].flags = 0u;
    assert(fx_z63_dehaze_preimage_check() == FX_OK);
    assert(fx_z63_preimage_check_table(NULL, 1) == FX_INTEGRITY);
    puts("PASS dehaze: Port preimages, pinned-setting primitives and WLM bridge verified");
    return 0;
}
