#ifndef FX_Z63_LIVE_VIEW_H
#define FX_Z63_LIVE_VIEW_H
#include "firmware.h"
#include "ms_addrs.h"

/* The selector alone also reports a mode while the camera is in playback. */
enum { Z63_VIEW_UNKNOWN, Z63_VIEW_PHOTO, Z63_VIEW_VIDEO };
static inline uint32_t fx_z63_live_view(void) {
    const volatile uint8_t *screen = fw_view(Z63_DS_SHOOTING_SCREEN, 1u);
    const volatile uint8_t *pipe = fw_view(Z63_DS_PIPE_STATE, sizeof(uint32_t));
    const volatile uint8_t *mode = fw_view(Z63_GRID_MODE_ADDR, 1u);
    if (!screen || !pipe || !mode || *screen != 1u ||
        *(const volatile uint32_t *)(const volatile void *)pipe != 2u) return Z63_VIEW_UNKNOWN;
    const uint8_t movie = *mode;
    return movie == 0u ? Z63_VIEW_PHOTO : movie == 1u ? Z63_VIEW_VIDEO : Z63_VIEW_UNKNOWN;
}
#endif
