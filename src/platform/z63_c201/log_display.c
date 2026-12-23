/* Adapted from local/ds-fix-bugDE-hud-prores-20261219 3ae11e3
 * (J-X-C-Z, 2026-12-19). The selected Log type and its menu labels are
 * published by the video_color_lut plugin through camera.video.log_display;
 * Port only replaces the text of the two N-Log rows. The live view badge is
 * the camera's own. */
#include "port.h"
#include "sdk_services/z63_video_color.h"

extern uint64_t fx_log_stock_label(const char *, uint32_t, uint32_t);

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
