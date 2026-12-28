/* Read the C2.01 rear LCD's native menu surface, with no display writes. */
#include "z63_debug_internal.h"
#include "module_services/firmware.h"
#include "module_services/ms_addrs.h"

#define SCREEN_PIXELS (DBG_SCREEN_WIDTH * DBG_SCREEN_HEIGHT)
#define SCREEN_EXTENT (DBG_SCREEN_WIDTH | (DBG_SCREEN_HEIGHT << 16u))

void fx_z63_dbg_release_screen(FxZ63DebugControlState *d) {
    if (d->screen_pixels) {
        fx_port_release(d->screen_pixels);
        d->screen_pixels = 0;
    }
}

static uint32_t lcd_word(uint32_t offset) {
    return FW_AT(uint32_t, Z63_DS_REAR + offset);
}

static uint64_t plane_address(uint32_t offset, uint32_t bytes) {
    uint64_t bus = lcd_word(offset) | ((uint64_t)(lcd_word(offset + 4u) & 15u) << 32u);
    if (bus < Z63_DS_BUS_MIN || (bus & 63u)) return 0u;
    uint64_t addr = bus - Z63_DS_BUS;
    return addr <= FX_Z63_DEBUG_RAM_END - bytes ? addr : 0u;
}

static int menu_planes(uint64_t *color, uint64_t *alpha) {
    const volatile uint8_t *evf = fw_view(Z63_DS_EVF_SELECTED, 1u);
    if (!evf || *evf || !fw_register(Z63_DS_REAR + 0x100u) ||
        !fw_register(Z63_DS_REAR + 0x1200u) || !fw_register(Z63_DS_REAR + 0x2200u))
        return 0;
    /* One full-size Y0/Y1/U/V + A8 layer over black. Reject other composition modes. */
    uint32_t mode = lcd_word(0x15ccu) & 1u;
    if ((lcd_word(0x1200u) & 3u) != 3u ||
        lcd_word(mode ? 0x13acu : 0x132cu) != DBG_SCREEN_WIDTH ||
        lcd_word(mode ? 0x13a8u : 0x1328u) != DBG_SCREEN_HEIGHT ||
        (lcd_word(0x2100u) & 3u) != 3u || (lcd_word(0x2200u) & 7u) != 6u ||
        lcd_word(0x2204u) != SCREEN_EXTENT || lcd_word(0x2400u) != SCREEN_EXTENT ||
        lcd_word(0x2208u) || lcd_word(0x2600u) || (lcd_word(0x2640u) & 1023u) != 1u ||
        (lcd_word(0x2580u) & 65535u) != DBG_SCREEN_WIDTH * 2u ||
        (lcd_word(0x25c0u) & 65535u) != DBG_SCREEN_WIDTH ||
        (lcd_word(0x2864u) & 0xffffffu) != 0x5a0040u ||
        (lcd_word(0x2868u) & 0xffffffu) != 0xd2ea40u ||
        (lcd_word(0x286cu) & 0xffffffu) != 0x007140u)
        return 0;
    *color = plane_address(0x2440u, SCREEN_PIXELS * 2u);
    *alpha = plane_address(0x2500u, SCREEN_PIXELS);
    return *color && *alpha && (*color + SCREEN_PIXELS * 2u <= *alpha ||
                               *alpha + SCREEN_PIXELS <= *color);
}

uint32_t fx_z63_dbg_screen_pixels(uint8_t *dst) {
    uint64_t color, alpha, color_after, alpha_after;
    if (!menu_planes(&color, &alpha) || lcd_word(0x2684u)) return FX_Z63_DEBUG_NOT_READY;
    const volatile uint8_t *c = fw_view(color, SCREEN_PIXELS * 2u);
    const volatile uint8_t *a = fw_view(alpha, SCREEN_PIXELS);
    if (!c || !a) return FX_Z63_DEBUG_INTEGRITY;
    uint32_t input = lcd_word(0x100u) & 3u;
    for (uint32_t i = 0u; i < SCREEN_PIXELS * 2u; ++i) dst[i] = c[i];
    uint8_t coverage = 0u, opacity = 255u;
    for (uint32_t i = 0u; i < SCREEN_PIXELS; ++i) {
        uint8_t visible = a[i];
        dst[SCREEN_PIXELS * 2u + i] = visible;
        coverage |= visible;
        opacity &= visible;
    }
    if (!coverage) return FX_Z63_DEBUG_NOT_READY;
    /* A producer can redraw in place before switching its plane address. */
    for (uint32_t i = 0u; i < SCREEN_PIXELS * 2u; ++i)
        if (dst[i] != c[i]) return FX_Z63_DEBUG_BUSY;
    for (uint32_t i = 0u; i < SCREEN_PIXELS; ++i)
        if (dst[SCREEN_PIXELS * 2u + i] != a[i]) return FX_Z63_DEBUG_BUSY;
    if (!menu_planes(&color_after, &alpha_after) || lcd_word(0x2684u) ||
        color_after != color || alpha_after != alpha)
        return FX_Z63_DEBUG_BUSY;
    /* A fully opaque menu layer hides the direct input even when it is enabled. */
    if (opacity != 255u && (input || (lcd_word(0x100u) & 3u)))
        return FX_Z63_DEBUG_NOT_READY;
    return FX_Z63_DEBUG_OK;
}
