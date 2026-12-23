#include <assert.h>
#include <string.h>
#include "log_display.c"

static FxZ63LogDisplayConfig config;
static uint32_t config_active;
static uint32_t display_generation = 1u;
static const char *label;
static uint32_t label_slot, label_group;

const FxZ63LogDisplayConfig *z63_svc_video_color_log_display_config(
    uint32_t *generation)
{
    if (generation)
        *generation = display_generation;
    return config_active ? &config : 0;
}

uint64_t fx_log_stock_label(const char *s, uint32_t slot, uint32_t group)
{
    label = s;
    label_slot = slot;
    label_group = group;
    return 42u;
}

static void publish(uint32_t selected, const char *left, const char *right)
{
    memset(&config, 0, sizeof(config));
    config.selected = selected;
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
    /* Without a published plugin config the stock hook sees untouched input. */
    check_label("N-Log", 2u, 70u, "N-Log");
    check_label("N-Log", 3u, 70u, "N-Log");
    check_label("N-Log", 7u, 70u, "N-Log");
    publish(0u, "S-Log3", "S-Log3");
    check_label("N-Log", 2u, 70u, "N-Log");
    publish(3u, "S-Log3", "S-Log3");
    check_label("N-Log", 2u, 70u, "N-Log");

    /* Published labels replace stock only for the two Log codec rows. */
    publish(1u, "S-Log3", "Log3G10");
    check_label("N-Log", 2u, 70u, "S-Log3");
    check_label("N-Log", 3u, 70u, "Log3G10");
    check_label("N-Log", 3u, 71u, "N-Log");
    check_label("SDR", 3u, 70u, "SDR");

    /* Unpublish clears the cache immediately. */
    config_active = 0u;
    check_label("N-Log", 2u, 70u, "N-Log");
    return 0;
}
