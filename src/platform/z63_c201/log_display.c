/* Adapted from local/astra-log-hud 8eb13a3 and
 * local/ds-fix-bugDE-hud-prores-20261219 3ae11e3 (J-X-C-Z, 2026-12-19).
 * Added the shared file-type/tone==2 Log interlock. */
#include "port.h"
#include "item51.h"
#include "log_interlock.h"
#include "log_png.h"

extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);
extern _Atomic uint32_t fx_card_port_phase;
extern uint64_t fx_log_stock_label(const char *, uint32_t, uint32_t);
extern void fx_log_stock_index(const uint32_t *, void *);

#if defined(__aarch64__)
#define FX_LOG_INDEX_READY \
    (*(const volatile uintptr_t *)(uintptr_t)UINT64_C(0xa02fc0d78) == 0x40339b30u)
#else
extern uint8_t fx_test_log_index_ready;
#define FX_LOG_INDEX_READY (fx_test_log_index_ready != 0u)
#endif

static uint32_t selected(uint32_t file)
{
    uint32_t tone = 0u, type = 0u;
    uint32_t tone_key = 0u;
    if (!atomic_load_explicit(&fx_card_port_phase, memory_order_acquire) ||
        !fx_z63_item51_log_type(fx_z63_port_state(), &type) || !type ||
        (!file && fx_z63_video_native_get(FX_Z63_LOG_FILE_TYPE_KEY, &file) != 1u) ||
        (tone_key = fx_z63_log_tone_key(file)) == 0u ||
        fx_z63_video_native_get(tone_key, &tone) != 1u ||
        !fx_z63_log_custom_allowed(file, tone, type))
        return 0u;
    return type;
}

uint64_t fx_log_label(const char *s, uint32_t slot, uint32_t group)
{
    /* The stock refresh draws both codecs, even when the other is active. */
    if (group == 70u && (slot == 2u || slot == 3u) && s &&
        s[0] == 'N' && s[1] == '-' && s[2] == 'L' && s[3] == 'o' &&
        s[4] == 'g' && !s[5]) {
        uint32_t type = selected(slot == 2u ? FX_Z63_LOG_FILE_PRORES : FX_Z63_LOG_FILE_H265_10);
        if (type == FX_Z63_LOG_SLOG3)
            s = "S-Log3";
        if (type == FX_Z63_LOG_LOG3G10)
            s = "Log3G10";
    }
    return fx_log_stock_label(s, slot, group);
}

uint32_t fx_log_fill(void)
{
    uint32_t type = selected(0u);
    return type ? 0x7013u + 2u * type : 0u;
}

/* Cached IDs can outlive the selection. Always resolve all four. */
static const unsigned char *png(uint32_t id, uint32_t *bytes)
{
#define ICON(n, data) case n: *bytes = sizeof(data); return data
    switch (id) {
    ICON(0x7015, slog3_fill);
    ICON(0x7016, slog3_outline);
    ICON(0x7017, log3g10_fill);
    ICON(0x7018, log3g10_outline);
    default: return 0;
    }
#undef ICON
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
