/* Adapted from local/astra-log-hud 8eb13a3 and
 * local/ds-fix-bugDE-hud-prores-20261219 3ae11e3 (J-X-C-Z, 2026-12-19).
 * Log display selection, labels and PNG assets are published by the
 * video_color_lut plugin through camera.video.log_display; Port keeps only
 * the stock hook and the published-cache readback. */
#include "port.h"
#include "sdk_services/z63_video_color.h"

extern uint64_t fx_log_stock_label(const char *, uint32_t, uint32_t);
extern void fx_log_stock_index(const uint32_t *, void *);

#if defined(__aarch64__)
#define FX_LOG_INDEX_READY \
    (*(const volatile uintptr_t *)(uintptr_t)UINT64_C(0xa02fc0d78) == 0x40339b30u)
#else
extern uint8_t fx_test_log_index_ready;
#define FX_LOG_INDEX_READY (fx_test_log_index_ready != 0u)
#endif

static const FxZ63LogDisplayConfig *display_config(void)
{
    uint32_t generation = 0u;
    const FxZ63LogDisplayConfig *config =
        z63_svc_video_color_log_display_config(&generation);
    if (!config || !config->selected || config->selected > 2u)
        return 0;
    return config;
}

uint64_t fx_log_label(const char *s, uint32_t slot, uint32_t group)
{
    /* The stock refresh draws both codecs, even when the other is active. */
    if (group == 70u && (slot == 2u || slot == 3u) && s &&
        s[0] == 'N' && s[1] == '-' && s[2] == 'L' && s[3] == 'o' &&
        s[4] == 'g' && !s[5]) {
        const FxZ63LogDisplayConfig *config = display_config();
        if (config)
            s = (const char *)config->label[slot == 2u ? 0u : 1u];
    }
    return fx_log_stock_label(s, slot, group);
}

uint32_t fx_log_fill(void)
{
    const FxZ63LogDisplayConfig *config = display_config();
    return config ? config->fill : 0u;
}

/* Cached IDs can outlive the selection. Always resolve all four. */
static const unsigned char *png(uint32_t id, uint32_t *bytes)
{
    const FxZ63LogDisplayConfig *config = display_config();
    if (!config || id - 0x7015u > 3u)
        return 0;
    return z63_svc_video_color_log_display_asset(id - 0x7015u, bytes, 0);
}

typedef struct {
    uint16_t flags, pad;
    uint32_t bytes;
    uint64_t reserved;
    const unsigned char *data;
} Index;
typedef struct {
    const unsigned char *data;
    uint32_t bytes;
} Value;

void fx_log_index(const uint32_t *id, Index *out)
{
    const unsigned char *data = png(*id, &out->bytes);
    if (!data)
        return fx_log_stock_index(id, out);
    out->flags = 0x100u;
    out->data = data;
}

void fx_log_value(const uint32_t *obj, uint32_t kind, Value *out)
{
    if (!obj || !out || kind - 0xe700u > 2u)
        return;
    const uint32_t *field = obj + 0x94u / 4u + 3u * (kind - 0xe700u);
    if (field[0] != 1u || field[1] - 0x7015u > 3u)
        return;
    if (!FX_LOG_INDEX_READY)
        return;
    uint32_t fill = fx_log_fill();
    if (field[1] != fill && field[1] != fill + 1u) return;
    out->data = png(field[1], &out->bytes);
}
