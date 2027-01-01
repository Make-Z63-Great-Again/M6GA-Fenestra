/* Read the C2.01 rear LCD's native menu surface, with no display writes. */
#include "z63_debug_internal.h"
#include "module_services/firmware.h"
#include "module_services/ms_addrs.h"
#include "module_services/recording_state.h"
#include "module_services/port_abi/port_module_memory.h"
#include "fenestra_weak.h"

FX_WEAK_DECL(FxZ63RecordingSnapshot, fx_z63_recording_snapshot, (void));
FX_WEAK_DECL(void, module_memory_pool, (uint32_t *, uint32_t *));

#define SCREEN_PIXELS (DBG_SCREEN_WIDTH * DBG_SCREEN_HEIGHT)
#define SCREEN_EXTENT (DBG_SCREEN_WIDTH | (DBG_SCREEN_HEIGHT << 16u))

uint32_t fx_z63_dbg_screen_idle(void) {
    if (!FX_WEAK_HOOK_PRESENT(fx_z63_recording_snapshot)) return FX_Z63_DEBUG_NOT_READY;
    FxZ63RecordingSnapshot take = fx_z63_recording_snapshot();
    return take.phase == FX_Z63_RECORDING_IDLE && !take.session ? FX_Z63_DEBUG_OK : FX_Z63_DEBUG_BUSY;
}

/* The general pool is shared with stock recording. Keep the same allocator
 * overhead and free-space margins as the camera's motion capture service. */
uint32_t fx_z63_dbg_screen_budget(uint32_t bytes) {
    uint32_t status = fx_z63_dbg_screen_idle();
    if (status != FX_Z63_DEBUG_OK) return status;
    if (!FX_WEAK_HOOK_PRESENT(module_memory_pool)) return FX_Z63_DEBUG_NOT_READY;
    uint32_t left = 0u, largest = 0u;
    module_memory_pool(&left, &largest);
    if (!left || largest > left) return FX_Z63_DEBUG_NOT_READY;
    uint32_t charge = bytes ? bytes + 32u : 0u;
    if (left < PORT_MEMORY_RESERVE + charge || largest < PORT_MEMORY_RESERVE_PIECE + charge)
        return FX_Z63_DEBUG_NO_SPACE;
    return fx_z63_dbg_screen_idle();
}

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
    if (!evf || *evf || !fw_register(Z63_DS_REAR + 0x1200u) ||
        !fw_register(Z63_DS_REAR + 0x2200u))
        return 0;
    /* Capture the full-size menu layer. Live-view input belongs to a separate plane. */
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
    for (uint32_t i = 0u; i < SCREEN_PIXELS * 2u; ++i) dst[i] = c[i];
    uint8_t coverage = 0u;
    for (uint32_t i = 0u; i < SCREEN_PIXELS; ++i) {
        uint8_t visible = a[i];
        dst[SCREEN_PIXELS * 2u + i] = visible;
        coverage |= visible;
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
    return FX_Z63_DEBUG_OK;
}
