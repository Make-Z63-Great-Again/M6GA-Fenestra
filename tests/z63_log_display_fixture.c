#include <assert.h>
#include <string.h>
#include "log_display.c"

static FxZ63LogDisplayConfig config;
static uint32_t config_active;
static uint32_t display_generation = 1u;
static uint8_t assets[4][FX_Z63_VIDEO_LOG_DISPLAY_DATA_BYTES];
static uint32_t asset_bytes[4] = {523u, 746u, 540u, 730u};
static uint32_t fallback;
static const char *label;
static uint32_t label_slot, label_group;
uint8_t fx_test_log_index_ready = 1u;

const FxZ63LogDisplayConfig *z63_svc_video_color_log_display_config(
    uint32_t *generation)
{
    if (generation)
        *generation = display_generation;
    return config_active ? &config : 0;
}

const uint8_t *z63_svc_video_color_log_display_asset(uint32_t index,
                                                     uint32_t *bytes,
                                                     uint32_t *generation)
{
    if (generation)
        *generation = display_generation;
    if (!config_active || index >= 4u)
        return 0;
    if (bytes)
        *bytes = asset_bytes[index];
    return assets[index];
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

static void publish(uint32_t selected, uint32_t fill,
                    const char *left, const char *right)
{
    memset(&config, 0, sizeof(config));
    config.selected = selected;
    config.fill = fill;
    strcpy((char *)config.label[0], left);
    strcpy((char *)config.label[1], right);
    config_active = 1u;
}

static void check_label(const char *input, uint32_t slot, uint32_t group,
                        const char *expect)
{
    memset(&label, 0, sizeof(label));
    assert(fx_log_label(input, slot, group) == 42u);
    assert(!strcmp(label, expect));
    assert(label_slot == slot && label_group == group);
}

int main(void)
{
    uint32_t id;
    Index idx;
    Value value;
    uint32_t object[64];

    /* Without a published plugin config the stock hook sees untouched input. */
    check_label("N-Log", 2u, 70u, "N-Log");
    check_label("N-Log", 3u, 70u, "N-Log");
    check_label("N-Log", 7u, 70u, "N-Log");
    assert(fx_log_fill() == 0u);
    for (id = 0x7014u; id <= 0x7019u; id++) {
        memset(&idx, 0, sizeof(idx));
        fallback = 0u;
        fx_log_index(&id, &idx);
        assert(fallback == id && !idx.data && !idx.bytes);
    }
    publish(0u, 0x7015u, "S-Log3", "S-Log3");
    assert(fx_log_fill() == 0u);
    publish(3u, 0x7015u, "S-Log3", "S-Log3");
    assert(fx_log_fill() == 0u);

    /* Published labels/fill replace stock only for the two Log codec rows. */
    publish(1u, 0x7015u, "S-Log3", "Log3G10");
    check_label("N-Log", 2u, 70u, "S-Log3");
    check_label("N-Log", 3u, 70u, "Log3G10");
    check_label("N-Log", 3u, 71u, "N-Log");
    check_label("SDR", 3u, 70u, "SDR");
    assert(fx_log_fill() == 0x7015u);

    /* Cached IDs resolve all four published assets even across selection. */
    assets[0][0] = 0x89u;
    assets[1][0] = 0x89u;
    assets[2][0] = 0x89u;
    assets[3][0] = 0x89u;
    uint32_t expected_bytes[] = {523u, 746u, 540u, 730u};
    for (id = 0x7014u; id <= 0x7019u; id++) {
        memset(&idx, 0, sizeof(idx));
        fallback = 0u;
        fx_log_index(&id, &idx);
        if (id == 0x7014u || id == 0x7019u) {
            assert(fallback == id && !idx.data && !idx.bytes);
        } else {
            uint32_t index = id - 0x7015u;
            assert(idx.flags == 0x100u && idx.bytes == expected_bytes[index]);
            assert(idx.data == assets[index]);
        }
    }

    memset(object, 0, sizeof(object));
    object[0x94u / 4u] = 1u;
    object[0x98u / 4u] = 0x7015u;
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(value.data == assets[0] && value.bytes == 523u);

    /* Both custom Logs ride the N-Log carrier (tone 2): the icon is selected
     * from the published fill pair, never from a tone-3 key. */
    publish(2u, 0x7017u, "Log3G10", "Log3G10");
    object[0x98u / 4u] = 0x7017u;
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(value.data == assets[2] && value.bytes == 540u);
    object[0x98u / 4u] = 0x7015u;
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(!value.data && !value.bytes);

    /* Unpublish clears the cache immediately. */
    config_active = 0u;
    assert(fx_log_fill() == 0u);
    check_label("N-Log", 2u, 70u, "N-Log");

    publish(1u, 0x7015u, "S-Log3", "S-Log3");
    fx_test_log_index_ready = 0u;
    object[0x98u / 4u] = 0x7015u;
    memset(&value, 0, sizeof(value));
    fx_log_value(object, 0xe700u, &value);
    assert(!value.data && !value.bytes);
    return 0;
}
