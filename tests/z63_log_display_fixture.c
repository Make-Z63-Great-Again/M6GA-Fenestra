#include <assert.h>
#include <string.h>
#include "log_display.c"
#include "item51.h"

static FxZ63PortState port;
static uint32_t file = FX_Z63_LOG_FILE_H265_10;
static uint32_t tone_h265 = FX_Z63_LOG_TONE_NLOG;
static uint32_t tone_prores = FX_Z63_LOG_TONE_NLOG;
static uint32_t fallback;
static const char *label;
static uint32_t label_slot, label_group;
uint32_t fx_test_z63_movie_state;
uint8_t fx_test_log_index_ready = 1u;
_Atomic uint32_t fx_card_port_phase = 1u;

FxZ63RecordSession *fx_z63_record_session_state(void) { return 0; }
FxZ63PortState *fx_z63_port_state(void) { return &port; }

uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value)
{
    if (!value)
        return 0u;
    if (key == FX_Z63_LOG_FILE_TYPE_KEY) { *value = file; return 1u; }
    if (key == FX_Z63_LOG_TONE_KEY_H265) { *value = tone_h265; return 1u; }
    if (key == FX_Z63_LOG_TONE_KEY_PRORES) { *value = tone_prores; return 1u; }
    return 0u;
}

uint64_t fx_log_stock_label(const char *s, uint32_t slot, uint32_t group)
{
    label = s;
    label_slot = slot;
    label_group = group;
    return 42u;
}

void fx_log_stock_index(const uint32_t *id, void *out)
{
    (void)out;
    fallback = *id;
}

static void set_tone(uint32_t value)
{
    if (file == FX_Z63_LOG_FILE_H265_10)
        tone_h265 = value;
    else if (file == FX_Z63_LOG_FILE_PRORES)
        tone_prores = value;
}

static void check_label(const char *input, const char *expect)
{
    memset(&label, 0, sizeof(label));
    uint32_t slot = file == FX_Z63_LOG_FILE_PRORES ? 2u : file == FX_Z63_LOG_FILE_H265_10 ? 3u : 7u;
    assert(fx_log_label(input, slot, 70u) == 42u);
    assert(!strcmp(label, expect));
    assert(label_slot == slot && label_group == 70u);
}

int main(void)
{
    fx_z63_item51_init(&port.item51);
    atomic_store(&port.item51.master, FX_Z63_MASTER_ON);
    atomic_store(&port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_TYPE);

    for (file = FX_Z63_LOG_FILE_H265_10; file <= FX_Z63_LOG_FILE_PRORES; file++) {
        set_tone(FX_Z63_LOG_TONE_NLOG);
        assert(fx_z63_item51_select_log_type(&port, FX_Z63_LOG_SLOG3));
        check_label("N-Log", "S-Log3");
        assert(fx_log_fill() == 0x7015u);
        set_tone(FX_Z63_LOG_TONE_SDR);
        check_label("N-Log", "N-Log");
        check_label("SDR", "SDR");
        assert(fx_log_fill() == 0u);
        set_tone(FX_Z63_LOG_TONE_HLG);
        check_label("N-Log", "N-Log");
        check_label("HLG*", "HLG*");
        assert(fx_log_fill() == 0u);
        set_tone(FX_Z63_LOG_TONE_NLOG);
        assert(fx_z63_item51_select_log_type(&port, FX_Z63_LOG_LOG3G10));
        if (file == FX_Z63_LOG_FILE_H265_10)
            set_tone(FX_Z63_LOG_TONE_LOG3G10);
        check_label("N-Log", "Log3G10");
        assert(fx_log_fill() == 0x7017u);
        if (file == FX_Z63_LOG_FILE_H265_10) {
            set_tone(FX_Z63_LOG_TONE_NLOG);
        }
        assert(fx_z63_item51_select_log_type(&port, FX_Z63_LOG_NLOG));
        check_label("N-Log", "N-Log");
        assert(fx_log_fill() == 0u);
    }

    file = FX_Z63_LOG_FILE_H265_10;
    set_tone(FX_Z63_LOG_TONE_NLOG);
    assert(fx_z63_item51_select_log_type(&port, FX_Z63_LOG_SLOG3));
    file = 2u;
    check_label("N-Log", "N-Log");
    assert(fx_log_fill() == 0u);
    file = FX_Z63_LOG_FILE_H265_10;
    atomic_store(&port.item51.master, FX_Z63_MASTER_OFF);
    check_label("N-Log", "N-Log");
    assert(fx_log_fill() == 0u);
    atomic_store(&port.item51.master, FX_Z63_MASTER_ON);
    atomic_store(&port.item51.allowed, 0u);
    check_label("N-Log", "N-Log");
    assert(fx_log_fill() == 0u);
    atomic_store(&port.item51.allowed, FX_Z63_ITEM51_ALLOW_LOG_TYPE);

    tone_prores = FX_Z63_LOG_TONE_SDR;
    assert(fx_log_label("N-Log", 2u, 70u) == 42u && !strcmp(label, "N-Log"));
    assert(fx_log_label("N-Log", 3u, 70u) == 42u && !strcmp(label, "S-Log3"));
    assert(fx_log_label("N-Log", 3u, 71u) == 42u && !strcmp(label, "N-Log"));
    uint32_t expected_bytes[] = {523u, 746u, 540u, 730u};
    uint32_t expected_heights[] = {32u, 36u, 32u, 36u};
    for (uint32_t id = 0x7014u; id <= 0x7019u; id++) {
        Index idx = {0};
        fx_log_index(&id, &idx);
        if (id == 0x7014u || id == 0x7019u) {
            assert(fallback == id && !idx.data);
        } else {
            uint32_t index = id - 0x7015u;
            assert(idx.flags == 0x100u && idx.bytes == expected_bytes[index]);
            assert(idx.data && idx.data[0] == 137u && idx.data[19] == (index & 1u ? 68u : 64u));
            assert(((uint32_t)idx.data[20] << 24 | (uint32_t)idx.data[21] << 16 |
                    (uint32_t)idx.data[22] << 8 | (uint32_t)idx.data[23])
                   == expected_heights[index]);
        }
    }

    uint32_t object[64];
    Value value;
    memset(object, 0, sizeof(object));
    object[0x94u / 4u] = 1u;
    object[0x98u / 4u] = 0x7015u;
    set_tone(FX_Z63_LOG_TONE_NLOG);
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(value.data && value.bytes == 523u);
    set_tone(FX_Z63_LOG_TONE_LOG3G10);
    assert(fx_z63_item51_select_log_type(&port, FX_Z63_LOG_LOG3G10));
    object[0x98u / 4u] = 0x7017u;
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(value.data && value.bytes == 540u);
    set_tone(FX_Z63_LOG_TONE_NLOG);
    assert(fx_z63_item51_select_log_type(&port, FX_Z63_LOG_NLOG));
    object[0x98u / 4u] = 0x7015u;
    set_tone(FX_Z63_LOG_TONE_SDR);
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(!value.data && !value.bytes);
    set_tone(FX_Z63_LOG_TONE_NLOG);
    fx_test_log_index_ready = 0u;
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(!value.data && !value.bytes);
    return 0;
}
