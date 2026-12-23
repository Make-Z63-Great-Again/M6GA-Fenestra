#include "z63_photo_enhance.h"

#include "../fenestra_gate.h"
#include "../item51.h"
#include "../photo_enhance.h"
#include "../port.h"
#include "../save_diag.h"
#include "../storage_paths.h"
#include "../../../card_boot_native.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include "fenestra_weak.h"

#define PHOTO_ENHANCE_RELEASE_ADDRESS UINT32_C(0x2026)
#define PHOTO_ENHANCE_CFG_PATH FX_Z63_CONFIG_DIR "\\PHOTOENH.CFG"

extern uint32_t fx_z63_photo_setting_get(uint32_t key);
extern uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value);
FX_WEAK_DECL(void, z63_svc_gate_publish_setting, (uint32_t key, uint32_t value));

#if defined(__aarch64__)
static uint32_t photo_cfg_read_raw(uint8_t *out, uint32_t capacity)
{
    if (!out || !capacity) return 0u;
    int32_t fd = fx_card_boot_open(0, PHOTO_ENHANCE_CFG_PATH, FX_TEXT_READ);
    if (fd < 0) return 0u;
    uint32_t total = 0u;
    while (total < capacity) {
        uint32_t chunk = 0u;
        uint32_t rc = fx_card_boot_read_native(
            0, fd, out + total, capacity - total, &chunk);
        if (rc != 0u || chunk == 0u) break;
        if (chunk > capacity - total) chunk = capacity - total;
        total += chunk;
    }
    (void)fx_card_boot_close(0, fd);
    return total;
}

static FxResult photo_cfg_write_raw(const uint8_t *data, uint32_t bytes)
{
    static FxZ63SaveDiag photo_save_diag;
    return fx_z63_cfg_store(PHOTO_ENHANCE_CFG_PATH, data, bytes,
                            &photo_save_diag) == 0 ? FX_OK : FX_IO;
}
#else
FX_WEAK_DEF(uint32_t, fx_test_z63_photo_enhance_cfg_read, (
    uint8_t *out, uint32_t capacity))
{
    (void)out;
    (void)capacity;
    return 0u;
}
FX_WEAK_DEF(uint32_t, fx_test_z63_photo_enhance_cfg_write, (
    const uint8_t *data, uint32_t bytes))
{
    (void)data;
    return bytes;
}
__attribute__((weak)) int fx_test_z63_photo_enhance_preimage_ok = 1;
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_stock[2];
__attribute__((weak)) uint32_t
    fx_test_z63_photo_enhance_exposure[FX_Z63_EXPOSURE_TRACKED_COUNT];
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_release;
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_set_calls;

static uint32_t photo_cfg_read_raw(uint8_t *out, uint32_t capacity)
{
    return fx_test_z63_photo_enhance_cfg_read(out, capacity);
}

static FxResult photo_cfg_write_raw(const uint8_t *data, uint32_t bytes)
{
    return fx_test_z63_photo_enhance_cfg_write(data, bytes) == bytes
        ? FX_OK : FX_IO;
}
#endif

static int feature_allowed(const FxZ63PortState *port)
{
    return port && fx_z63_fenestra_feature_allowed(
        port, FX_Z63_PHOTO_ENHANCE_FEATURE);
}

static int runtime_allowed(const FxZ63PortState *port)
{
    return port &&
        atomic_load_explicit(&port->fenestra_master_on,
                             memory_order_acquire) != 0u &&
        feature_allowed(port);
}

static int exposure_index(uint32_t key)
{
    if (key == FX_Z63_KEY_SHUTTER_SPEED) return 0;
    if (key == FX_Z63_KEY_ISO) return 1;
    if (key == FX_Z63_KEY_FNUMBER) return 2;
    return -1;
}

#if defined(__aarch64__)
static int preimage_ok(void)
{
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd0) ==
               UINT32_C(0x14337cfb) &&
           *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410df3d0) ==
               UINT32_C(0xf81d0ffe);
}

static uint32_t read_stock(uint32_t key)
{
    return fx_z63_photo_setting_get(key);
}

static FxResult write_verified(uint32_t key, uint32_t value)
{
    if ((fx_z63_photo_setting_set(key, value) & 1u) == 0u)
        return FX_IO;
    return fx_z63_photo_setting_get(key) == value ? FX_OK : FX_INTEGRITY;
}
#else
#define preimage_ok() (fx_test_z63_photo_enhance_preimage_ok != 0)

static uint32_t read_stock(uint32_t key)
{
    if (key == FX_Z63_KEY_EXPOSURE_SMOOTHING)
        return fx_test_z63_photo_enhance_stock[0];
    if (key == FX_Z63_KEY_LONG_EXPOSURE_NR)
        return fx_test_z63_photo_enhance_stock[1];
    int index = exposure_index(key);
    if (index >= 0)
        return fx_test_z63_photo_enhance_exposure[index];
    return fx_test_z63_photo_enhance_release;
}

static FxResult write_verified(uint32_t key, uint32_t value)
{
    if (key == FX_Z63_KEY_EXPOSURE_SMOOTHING) {
        fx_test_z63_photo_enhance_stock[0] = value;
    } else if (key == FX_Z63_KEY_LONG_EXPOSURE_NR) {
        fx_test_z63_photo_enhance_stock[1] = value;
    } else if (exposure_index(key) >= 0) {
        fx_test_z63_photo_enhance_exposure[exposure_index(key)] = value;
    } else {
        fx_test_z63_photo_enhance_release = value;
    }
    ++fx_test_z63_photo_enhance_set_calls;
    return FX_OK;
}
#endif

static int ordinary_photo_mode(void)
{
    return read_stock(PHOTO_ENHANCE_RELEASE_ADDRESS) <= 2u;
}

static int take(FxZ63PhotoEnhance *photo)
{
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(
                &photo->lock, &expected, 1u,
                memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void give(FxZ63PhotoEnhance *photo)
{
    atomic_store_explicit(&photo->lock, 0u, memory_order_release);
}

static void reset_exposure_tracks(FxZ63PhotoEnhance *photo)
{
    for (uint32_t i = 0u; i < FX_Z63_EXPOSURE_TRACKED_COUNT; ++i) {
        atomic_store_explicit(&photo->exposure_seen[i], 0u,
                              memory_order_release);
        atomic_store_explicit(&photo->exposure_desired[i], 0u,
                              memory_order_release);
        atomic_store_explicit(&photo->exposure_applied[i], 0u,
                              memory_order_release);
        atomic_store_explicit(&photo->exposure_sample[i], 0u,
                              memory_order_release);
    }
}

void fx_z63_photo_enhance_init(FxZ63PhotoEnhance *photo)
{
    if (!photo) return;
    atomic_init(&photo->lock, 0u);
    atomic_init(&photo->stock_captured, 0u);
    atomic_init(&photo->flicker_smooth, FX_Z63_FLICKER_SMOOTH_OFF);
    atomic_init(&photo->dark_current_extended,
                FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
    atomic_init(&photo->flicker_stock, 0u);
    atomic_init(&photo->dark_current_stock, 0u);
    atomic_init(&photo->applied_flicker, 0u);
    atomic_init(&photo->applied_dark_current, 0u);
    atomic_init(&photo->selected, 0u);
    for (uint32_t i = 0u; i < FX_Z63_EXPOSURE_TRACKED_COUNT; ++i) {
        atomic_init(&photo->exposure_seen[i], 0u);
        atomic_init(&photo->exposure_desired[i], 0u);
        atomic_init(&photo->exposure_applied[i], 0u);
        atomic_init(&photo->exposure_sample[i], 0u);
    }
}

void fx_z63_photo_enhance_reset(FxZ63PortState *port)
{
    if (!port) return;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    atomic_store_explicit(&photo->flicker_smooth,
                          FX_Z63_FLICKER_SMOOTH_OFF, memory_order_release);
    atomic_store_explicit(&photo->dark_current_extended,
                          FX_Z63_DARK_CURRENT_THRESHOLD_STOCK,
                          memory_order_release);
    atomic_store_explicit(&photo->flicker_stock, 0u, memory_order_release);
    atomic_store_explicit(&photo->dark_current_stock, 0u,
                          memory_order_release);
    atomic_store_explicit(&photo->stock_captured, 0u, memory_order_release);
    atomic_store_explicit(&photo->applied_flicker, 0u, memory_order_release);
    atomic_store_explicit(&photo->applied_dark_current, 0u,
                          memory_order_release);
    atomic_store_explicit(&photo->selected, 0u, memory_order_release);
    reset_exposure_tracks(photo);
}

/* The camera's own smoothing setting from before the first write, plus one, and
 * the value written last, plus one. */
static _Atomic uint32_t s_smoothing_own, s_smoothing_set;

/* Runs when the switch goes off, where the plugin may no longer write. A value
 * the user has picked since then stays. */
static void restore_smoothing(void)
{
    const uint32_t own = atomic_exchange_explicit(&s_smoothing_own, 0u, memory_order_acq_rel);
    const uint32_t set = atomic_exchange_explicit(&s_smoothing_set, 0u, memory_order_acq_rel);
    if (own && set && own != set && preimage_ok() &&
        read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING) == set - 1u)
        (void)write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, own - 1u);
}

FxResult z63_svc_photo_enhance_status(FxZ63PortState *port,
                                      FxZ63PhotoEnhanceStatus *status)
{
    if (!port || !status)
        return FX_ARGUMENT;
    uint32_t flags = 0u;
    int ready = preimage_ok();
    int ordinary = ordinary_photo_mode();
    int busy = fx_z63_item51_record_busy();
    if (runtime_allowed(port) && ready && ordinary && !busy)
        flags |= FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED;
    if (ready) flags |= FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE;
    if (ordinary) flags |= FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY;
    if (busy) flags |= FX_Z63_PHOTO_ENHANCE_FLAG_BUSY;
    if (atomic_load_explicit(&port->app_ready, memory_order_acquire))
        flags |= FX_Z63_PHOTO_ENHANCE_FLAG_READY;
    status->flags = flags;
    status->smoothing_stock =
        read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING);
    status->lenr_stock = read_stock(FX_Z63_KEY_LONG_EXPOSURE_NR);
    status->release_stock = read_stock(PHOTO_ENHANCE_RELEASE_ADDRESS);
    return FX_OK;
}

FxResult z63_svc_photo_enhance_write_smoothing(FxZ63PortState *port,
                                               uint32_t stock_value)
{
    if (!port || stock_value > 1u)
        return FX_ARGUMENT;
    if (!runtime_allowed(port))
        return FX_CAPABILITY;
    if (!preimage_ok())
        return FX_INTEGRITY;
    if (fx_z63_item51_record_busy())
        return FX_BUSY;
    if (!ordinary_photo_mode())
        return FX_STATE;
    uint32_t none = 0u;
    (void)atomic_compare_exchange_strong_explicit(
        &s_smoothing_own, &none, read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING) + 1u,
        memory_order_acq_rel, memory_order_acquire);
    atomic_store_explicit(&s_smoothing_set, stock_value + 1u, memory_order_release);
    return write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, stock_value);
}

FxResult z63_svc_photo_enhance_report(FxZ63PortState *port,
                                      const FxZ63PhotoEnhanceReport *report)
{
    if (!port || !report || report->reserved ||
        report->active > 1u ||
        report->flicker_level >= FX_Z63_FLICKER_SMOOTH_COUNT ||
        report->dark_level >= FX_Z63_DARK_CURRENT_THRESHOLD_COUNT ||
        report->flicker_limit_q8 > 256u ||
        report->lenr_units_floor > 1024u)
        return FX_ARGUMENT;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    uint32_t previous_level =
        atomic_load_explicit(&photo->flicker_smooth, memory_order_acquire);
    if (previous_level != report->flicker_level)
        reset_exposure_tracks(photo);
    atomic_store_explicit(&photo->flicker_smooth, report->flicker_level,
                          memory_order_release);
    atomic_store_explicit(&photo->dark_current_extended, report->dark_level,
                          memory_order_release);
    atomic_store_explicit(&photo->flicker_stock, report->flicker_limit_q8,
                          memory_order_release);
    atomic_store_explicit(&photo->dark_current_stock,
                          report->lenr_units_floor, memory_order_release);
    atomic_store_explicit(&photo->selected, report->active,
                          memory_order_release);
    return FX_OK;
}

FxResult z63_svc_photo_enhance_clear(FxZ63PortState *port)
{
    if (!port)
        return FX_ARGUMENT;
    restore_smoothing();
    fx_z63_photo_enhance_reset(port);
    return FX_OK;
}

FxResult z63_svc_photo_enhance_config_read(FxZ63PortState *port,
                                           uint8_t *out, uint32_t *bytes)
{
    if (!port || !out || !bytes)
        return FX_ARGUMENT;
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_STATE;
    *bytes = photo_cfg_read_raw(out, FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES);
    return *bytes == FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES ? FX_OK : FX_EMPTY;
}

FxResult z63_svc_photo_enhance_config_write(FxZ63PortState *port,
                                            const uint8_t *raw, uint32_t bytes)
{
    if (!port || !raw || bytes != FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES)
        return FX_ARGUMENT;
    if (!atomic_load_explicit(&port->app_ready, memory_order_acquire))
        return FX_STATE;
    return photo_cfg_write_raw(raw, bytes);
}

uint32_t fx_z63_photo_exposure_filter(uint32_t key, uint32_t value)
{
    if (FX_WEAK_HOOK_PRESENT(z63_svc_gate_publish_setting))
        z63_svc_gate_publish_setting(key, value);
    int index = exposure_index(key);
    if (index < 0) return value;
    FxZ63PortState *port = fx_z63_port_state();
    if (!runtime_allowed(port) || !preimage_ok()) return value;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    uint32_t level = atomic_load_explicit(&photo->flicker_smooth,
                                          memory_order_acquire);
    if (level == FX_Z63_FLICKER_SMOOTH_OFF || level >= FX_Z63_FLICKER_SMOOTH_COUNT)
        return value;
    uint32_t limit = atomic_load_explicit(&photo->flicker_stock,
                                          memory_order_acquire);
    if (!limit) return value;
    if (!take(photo)) return value;
    if (!atomic_load_explicit(&photo->exposure_seen[index], memory_order_acquire)) {
        atomic_store_explicit(&photo->exposure_seen[index], 1u, memory_order_release);
        atomic_store_explicit(&photo->exposure_desired[index], value, memory_order_release);
        atomic_store_explicit(&photo->exposure_applied[index], value, memory_order_release);
        atomic_store_explicit(&photo->exposure_sample[index], 6u, memory_order_release);
        give(photo);
        return value;
    }
    uint32_t applied =
        atomic_load_explicit(&photo->exposure_applied[index], memory_order_acquire);
    uint32_t desired_before =
        atomic_load_explicit(&photo->exposure_desired[index], memory_order_acquire);
    uint32_t sample = atomic_load_explicit(&photo->exposure_sample[index], memory_order_acquire);
    if (desired_before == applied ||
        (desired_before > applied) != (value > applied) ||
        (desired_before < applied) != (value < applied))
        sample = 0u;
    uint32_t delta = value > applied ? value - applied : applied - value;
    uint32_t next = value;
    if (delta) {
        uint32_t delta_q8 = (uint32_t)(((uint64_t)delta * 256u) / 6u);
        uint32_t step = delta_q8 > limit ? limit : delta_q8;
        uint32_t gain = sample >= 6u ? 6u : sample + 1u;
        uint32_t allowed_q8 = (step * gain + 5u) / 6u;
        uint32_t ticks = (allowed_q8 * 6u) / 256u;
        if (!ticks) ticks = 1u;
        if (ticks > delta) ticks = delta;
        next = value > applied ? applied + ticks : applied - ticks;
        if (sample < 6u) ++sample;
    } else {
        sample = 6u;
    }
    atomic_store_explicit(&photo->exposure_seen[index], 1u, memory_order_release);
    atomic_store_explicit(&photo->exposure_desired[index], value, memory_order_release);
    atomic_store_explicit(&photo->exposure_applied[index], next, memory_order_release);
    atomic_store_explicit(&photo->exposure_sample[index], sample, memory_order_release);
    give(photo);
    return next;
}

uint32_t fx_z63_photo_lenr_should_run(uint32_t stock_on, uint32_t exposure_units)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!runtime_allowed(port) || !preimage_ok())
        return stock_on ? 1u : 0u;
    if (stock_on)
        return 1u;
    uint32_t floor = atomic_load_explicit(
        &port->photo_enhance.dark_current_stock, memory_order_acquire);
    return floor && exposure_units >= floor ? 1u : 0u;
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

static int photo_enhance_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    (void)op;
    restore_smoothing();
    fx_z63_photo_enhance_reset(port);
    return 0;
}

Z63_GATE_REGISTER_FEATURE(photo_enhance, {
    .id_code = Z63_FEATURE_PHOTO_ENHANCE,
    /* The menu switch rolls back; only a factory reset sends RESET. */
    .ops_mask = Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_RESET,
    .control = photo_enhance_gate_ctrl,
});
