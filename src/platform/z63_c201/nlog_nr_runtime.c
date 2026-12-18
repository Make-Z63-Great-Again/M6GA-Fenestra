#include "nlog_nr_runtime.h"
#include "item51.h"
#include "port.h"
#include <stdatomic.h>

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
extern uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key);
extern uint32_t fx_z63_nlog_nr_stock_level(uint32_t key);

uint32_t fx_z63_nlog_nr_r115(uint32_t key)
{
    uint32_t result = fx_z63_nlog_nr_stock_r115(key);
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t level = 0u;
    if (result == 2u &&
        (key == FX_Z63_NLOG_NR_TONE_H265 || key == FX_Z63_NLOG_NR_TONE_PRORES) &&
        port && fx_z63_item51_nlog_nr(port, &level))
        return 0u;
    return result;
}

void fx_z63_nlog_nr_frame_c(uint64_t frame, uint64_t snap, uint32_t base)
{
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t menu_level = 0u;
    if (!frame || !snap ||
        *(const volatile uint32_t *)(uintptr_t)(snap + 0x70u) != 2u ||
        !port || !fx_z63_item51_nlog_nr(port, &menu_level))
        return;
    uint32_t level = fx_z63_nlog_nr_stock_level(base + 0x201u);
    if (level >= FX_Z63_NLOG_NR_COUNT)
        level = menu_level;
    *(volatile uint32_t *)(uintptr_t)(frame + 0x5c0u) = level;
    *(volatile uint8_t *)(uintptr_t)(frame + 0x5bcu) = (uint8_t)(level != 0u);
}

int fx_z63_nlog_nr_apply(FxZ63PortState *port, uint32_t level)
{
    if (!port || level >= FX_Z63_NLOG_NR_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_NLOG_NR) ||
        fx_z63_item51_record_busy())
        return -1;
    uint32_t current = 0u;
    if (fx_z63_video_native_get(FX_Z63_NLOG_NR_LEVEL_KEY, &current) != 1u)
        return -1;
    if (!atomic_load_explicit(&port->item51.nlog_nr_saved_valid, memory_order_acquire)) {
        atomic_store_explicit(&port->item51.nlog_nr_saved, current, memory_order_release);
        atomic_store_explicit(&port->item51.nlog_nr_saved_valid, 1u, memory_order_release);
    }
    if (fx_z63_video_native_set(FX_Z63_NLOG_NR_LEVEL_KEY, level) != 1u) {
        (void)fx_z63_video_native_set(FX_Z63_NLOG_NR_LEVEL_KEY, current);
        return -1;
    }
    uint32_t readback = 0u;
    if (fx_z63_video_native_get(FX_Z63_NLOG_NR_LEVEL_KEY, &readback) != 1u ||
        readback != level) {
        (void)fx_z63_video_native_set(FX_Z63_NLOG_NR_LEVEL_KEY, current);
        return -1;
    }
    if (!fx_z63_item51_select_nlog_nr(port, level)) {
        (void)fx_z63_video_native_set(FX_Z63_NLOG_NR_LEVEL_KEY, current);
        return -1;
    }
    return 0;
}

int fx_z63_nlog_nr_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    if (!atomic_load_explicit(&port->item51.nlog_nr_saved_valid, memory_order_acquire))
        return 0;
    uint32_t saved = atomic_load_explicit(&port->item51.nlog_nr_saved, memory_order_acquire);
    uint32_t readback = 0u;
    if (fx_z63_video_native_set(FX_Z63_NLOG_NR_LEVEL_KEY, saved) != 1u ||
        fx_z63_video_native_get(FX_Z63_NLOG_NR_LEVEL_KEY, &readback) != 1u ||
        readback != saved)
        return -1;
    atomic_store_explicit(&port->item51.nlog_nr_saved_valid, 0u, memory_order_release);
    return 0;
}
