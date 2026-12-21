#include "../item51.h"
#include "../nlog_nr_runtime.h"
#include "../port.h"
#include <stdatomic.h>

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
extern uint32_t fx_z63_nlog_nr_stock_r115(uint32_t key);
extern uint32_t fx_z63_nlog_nr_stock_level(uint32_t key);

static int nlog_nr_active(const FxZ63PortState *port)
{
    if (!port ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_NLOG_NR))
        return 0;
    uint32_t log = FX_Z63_LOG_NLOG;
    if (fx_z63_item51_log_type(port, &log) && log != FX_Z63_LOG_NLOG)
        return 0;
    return 1;
}

uint32_t fx_z63_nlog_nr_r115(uint32_t key)
{
    uint32_t result = fx_z63_nlog_nr_stock_r115(key);
    FxZ63PortState *port = fx_z63_port_state();
    if (result == 2u &&
        (key == FX_Z63_NLOG_NR_TONE_H265 || key == FX_Z63_NLOG_NR_TONE_PRORES) &&
        nlog_nr_active(port))
        return 0u;
    return result;
}

void fx_z63_nlog_nr_frame_c(uint64_t frame, uint64_t snap, uint32_t base)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!frame || !snap ||
        *(const volatile uint32_t *)(uintptr_t)(snap + 0x70u) != 2u ||
        !nlog_nr_active(port))
        return;
    uint32_t file_type = 0u;
    if (fx_z63_video_native_get(FX_Z63_NLOG_NR_FILE_TYPE_KEY, &file_type) != 1u ||
        (file_type != FX_Z63_NLOG_NR_FILE_H265 &&
         file_type != FX_Z63_NLOG_NR_FILE_PRORES))
        return;
    uint32_t level = fx_z63_nlog_nr_stock_level(base + 0x201u);
    if (level >= FX_Z63_NLOG_NR_COUNT)
        level = 0u;
    *(volatile uint32_t *)(uintptr_t)(frame + 0x5c0u) = level;
    *(volatile uint8_t *)(uintptr_t)(frame + 0x5bcu) = (uint8_t)(level != 0u);
}

static int nlog_nr_apply(struct FxZ63PortState *port, uint32_t level)
{
    if (level >= FX_Z63_NLOG_NR_COUNT || !nlog_nr_active(port) ||
        fx_z63_item51_record_busy())
        return -1;
    uint32_t current = 0u;
    if (fx_z63_video_native_get(FX_Z63_NLOG_NR_LEVEL_KEY, &current) != 1u)
        return -1;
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
    if (!atomic_load_explicit(&port->item51.nlog_nr_saved_valid, memory_order_acquire)) {
        atomic_store_explicit(&port->item51.nlog_nr_saved, current, memory_order_release);
        atomic_store_explicit(&port->item51.nlog_nr_saved_valid, 1u, memory_order_release);
    }
    return 0;
}

static int nlog_nr_restore(struct FxZ63PortState *port)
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

FxResult z63_svc_nlog_nr_apply(struct FxZ63PortState *port, uint32_t level)
{
    if (!port || level > FX_Z63_NLOG_NR_LEVEL_HIGH)
        return FX_ARGUMENT;
    return nlog_nr_apply(port, level) == 0 ? FX_OK : FX_CAPABILITY;
}

FxResult z63_svc_nlog_nr_restore(struct FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    return nlog_nr_restore(port) == 0 ? FX_OK : FX_CAPABILITY;
}

int fx_z63_nlog_nr_apply(struct FxZ63PortState *port, uint32_t level)
{
    return z63_svc_nlog_nr_apply(port, level) == FX_OK ? 0 : -1;
}

int fx_z63_nlog_nr_restore(struct FxZ63PortState *port)
{
    return z63_svc_nlog_nr_restore(port) == FX_OK ? 0 : -1;
}
