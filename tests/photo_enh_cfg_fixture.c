#define FX_Z63_PHOTO_ENHANCE_HOST 1
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/photo_enhance.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t fx_test_z63_photo_enhance_stock[2] = {0u, 0u};
uint32_t fx_test_z63_photo_enhance_exposure[FX_Z63_EXPOSURE_TRACKED_COUNT] = {
    100u, 200u, 300u,
};
uint32_t fx_test_z63_photo_enhance_release = 0u;
uint32_t fx_test_z63_photo_enhance_set_calls = 0u;
int fx_test_z63_photo_enhance_preimage_ok = 1;
static FxZ63PortState g_port;
static uint8_t g_cfg[64];
static uint32_t g_cfg_len;

FxZ63PortState *fx_z63_port_state(void) { return &g_port; }

int fx_z63_fenestra_feature_allowed(const FxZ63PortState *port, const char *id) {
    (void)port;
    return id && strcmp(id, FX_Z63_PHOTO_ENHANCE_FEATURE) == 0;
}

int fx_z63_item51_record_busy(void) { return 0; }

uint32_t fx_test_z63_photo_enhance_cfg_read(uint8_t *out, uint32_t capacity) {
    if (!out || !capacity) return 0u;
    uint32_t bytes = g_cfg_len < capacity ? g_cfg_len : capacity;
    memcpy(out, g_cfg, bytes);
    return bytes;
}

uint32_t fx_test_z63_photo_enhance_cfg_write(const uint8_t *data, uint32_t bytes) {
    if (!data || bytes > sizeof(g_cfg)) return 0u;
    memcpy(g_cfg, data, bytes);
    g_cfg_len = bytes;
    return bytes;
}

static int read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    size_t bytes = fread(g_cfg, 1u, sizeof(g_cfg), file);
    fclose(file);
    g_cfg_len = (uint32_t)bytes;
    return 1;
}

static int write_file(const char *path) {
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    size_t bytes = fwrite(g_cfg, 1u, g_cfg_len, file);
    fclose(file);
    return bytes == g_cfg_len;
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 5) {
        fprintf(stderr, "usage: %s <in.cfg> <out.cfg> [flicker dark]\n", argv[0]);
        return 2;
    }
    if (!read_file(argv[1])) {
        fprintf(stderr, "cannot read %s\n", argv[1]);
        return 2;
    }
    memset(&g_port, 0, sizeof(g_port));
    fx_z63_photo_enhance_init(&g_port.photo_enhance);
    atomic_store(&g_port.fenestra_master_on, 1u);
    atomic_store(&g_port.fenestra_booted, 1u);
    fx_z63_photo_enhance_arm(&g_port);
    printf("arm flicker=%u dark=%u stock0=%u stock1=%u\n",
           fx_z63_photo_enhance_flicker(&g_port),
           fx_z63_photo_enhance_dark_current(&g_port),
           fx_test_z63_photo_enhance_stock[0],
           fx_test_z63_photo_enhance_stock[1]);
    if (argc == 5) {
        unsigned long flicker = strtoul(argv[3], 0, 0);
        unsigned long dark = strtoul(argv[4], 0, 0);
        FxResult flicker_result =
            fx_z63_photo_enhance_select_flicker(&g_port, (uint32_t)flicker);
        FxResult dark_result =
            fx_z63_photo_enhance_select_dark_current(&g_port, (uint32_t)dark);
        printf("select flicker_rc=%d dark_rc=%d cfg_len=%u stock0=%u flicker=%u dark=%u\n",
               (int)flicker_result, (int)dark_result, g_cfg_len,
               fx_test_z63_photo_enhance_stock[0],
               fx_z63_photo_enhance_flicker(&g_port),
               fx_z63_photo_enhance_dark_current(&g_port));
        if (!write_file(argv[2])) {
            fprintf(stderr, "cannot write %s\n", argv[2]);
            return 2;
        }
    }
    return 0;
}
