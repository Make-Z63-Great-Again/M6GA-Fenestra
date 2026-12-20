#include "photo_enhance.h"
#include "fenestra_gate.h"
#include "item51.h"
#include "port.h"

extern void fx_z63_fn3_setting_observe(uint32_t key, uint32_t value)
    __attribute__((weak));
#include "storage_paths.h"
#include "fenestra_memory.h"
#include "save_diag.h"
#include "../../card_boot_native.h"

#define PHOTO_ENHANCE_RELEASE_ADDRESS UINT32_C(0x2026)
/* Strict FAT32 8.3 name; legacy PHOTO_ENH.CFG is ignored (fail-closed). */
#define PHOTO_ENHANCE_CFG_PATH FX_Z63_CONFIG_DIR "\\PHOTOENH.CFG"

typedef struct {
    char magic[8];
    uint8_t flicker_smooth;
    uint8_t dark_current;
    uint8_t reserved[2];
    uint32_t crc32;
} PhotoEnhanceCfg;
_Static_assert(sizeof(PhotoEnhanceCfg) == 16u, "PHOTOENH.CFG record layout");

static const char photo_cfg_magic[8] = {'F', 'X', 'P', 'H', '1', 0, 0, 0};

extern uint32_t fx_z63_photo_setting_get(uint32_t key);
extern uint32_t fx_z63_photo_setting_set(uint32_t key, uint32_t value);
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t,
                                            uint32_t *, void *);

static uint32_t photo_cfg_crc32(const void *data, size_t bytes) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = UINT32_C(0xffffffff);
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= p[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

#if defined(__aarch64__)
static uint32_t photo_cfg_read_raw(uint8_t *out, uint32_t capacity) {
    if (!out || !capacity) return 0u;
    int32_t fd = fx_card_boot_open(0, PHOTO_ENHANCE_CFG_PATH, FX_TEXT_READ);
    if (fd < 0) return 0u;
    uint32_t total = 0u;
    while (total < capacity) {
        uint32_t chunk = 0u;
        uint32_t rc = fx_card_boot_read_native(0, fd, out + total, capacity - total, &chunk);
        if (rc != 0u || chunk == 0u) break;
        if (chunk > capacity - total) chunk = capacity - total;
        total += chunk;
    }
    (void)fx_card_boot_close(0, fd);
    return total;
}

static FxResult photo_cfg_write_raw(const uint8_t *data, uint32_t bytes) {
    static FxZ63SaveDiag photo_save_diag;
    return fx_z63_cfg_store(PHOTO_ENHANCE_CFG_PATH, data, bytes,
                            &photo_save_diag) == 0 ? FX_OK : FX_IO;
}
#else
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_cfg_read(uint8_t *out,
                                                                   uint32_t capacity)
{
    (void)out; (void)capacity;
    return 0u;
}
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_cfg_write(const uint8_t *data,
                                                                    uint32_t bytes)
{
    (void)data;
    return bytes;
}
__attribute__((weak)) int fx_test_z63_photo_enhance_preimage_ok = 1;
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_stock[2];
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_exposure[FX_Z63_EXPOSURE_TRACKED_COUNT];
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_release;
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_set_calls;
extern uint32_t fx_test_z63_photo_enhance_cfg_read(uint8_t *, uint32_t);
extern uint32_t fx_test_z63_photo_enhance_cfg_write(const uint8_t *, uint32_t);

static uint32_t photo_cfg_read_raw(uint8_t *out, uint32_t capacity) {
    return fx_test_z63_photo_enhance_cfg_read(out, capacity);
}

static FxResult photo_cfg_write_raw(const uint8_t *data, uint32_t bytes) {
    return fx_test_z63_photo_enhance_cfg_write(data, bytes) == bytes ? FX_OK : FX_IO;
}
#endif

static int photo_cfg_load(PhotoEnhanceCfg *out) {
    uint8_t raw[sizeof(PhotoEnhanceCfg) + 1u];
    uint32_t total = photo_cfg_read_raw(raw, (uint32_t)sizeof(raw));
    if (total != sizeof(PhotoEnhanceCfg)) return 0;
    PhotoEnhanceCfg cfg;
    memcpy(&cfg, raw, sizeof(cfg));
    if (memcmp(cfg.magic, photo_cfg_magic, sizeof(cfg.magic)) != 0) return 0;
    if (cfg.crc32 != photo_cfg_crc32(&cfg, offsetof(PhotoEnhanceCfg, crc32))) return 0;
    if (cfg.reserved[0] || cfg.reserved[1]) return 0;
    if (cfg.flicker_smooth >= FX_Z63_FLICKER_SMOOTH_COUNT ||
        cfg.dark_current >= FX_Z63_DARK_CURRENT_THRESHOLD_COUNT)
        return 0;
    *out = cfg;
    return 1;
}

static FxResult photo_cfg_save(FxZ63PhotoEnhance *photo) {
    PhotoEnhanceCfg cfg;
    memset(&cfg, 0, sizeof(cfg));
    memcpy(cfg.magic, photo_cfg_magic, sizeof(cfg.magic));
    cfg.flicker_smooth =
        (uint8_t)atomic_load_explicit(&photo->flicker_smooth, memory_order_acquire);
    cfg.dark_current =
        (uint8_t)atomic_load_explicit(&photo->dark_current_extended, memory_order_acquire);
    cfg.crc32 = photo_cfg_crc32(&cfg, offsetof(PhotoEnhanceCfg, crc32));
    return photo_cfg_write_raw((const uint8_t *)&cfg, (uint32_t)sizeof(cfg));
}

#if defined(__aarch64__)
static uint32_t read_stock(uint32_t key) {
    return fx_z63_photo_setting_get(key);
}

static FxResult write_verified(uint32_t key, uint32_t value) {
    if ((fx_z63_photo_setting_set(key, value) & 1u) == 0u) return FX_IO;
    return fx_z63_photo_setting_get(key) == value ? FX_OK : FX_INTEGRITY;
}

static int preimage_ok(void) {
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x403ffcd0) == UINT32_C(0x14337cfb) &&
           *(const volatile uint32_t *)(uintptr_t)UINT64_C(0x410df3d0) == UINT32_C(0xf81d0ffe);
}
#else
#define preimage_ok() (fx_test_z63_photo_enhance_preimage_ok != 0)

static int exposure_index(uint32_t key) {
    if (key == FX_Z63_KEY_SHUTTER_SPEED) return 0;
    if (key == FX_Z63_KEY_ISO) return 1;
    if (key == FX_Z63_KEY_FNUMBER) return 2;
    return -1;
}

static uint32_t read_stock(uint32_t key) {
    if (key == FX_Z63_KEY_EXPOSURE_SMOOTHING) return fx_test_z63_photo_enhance_stock[0];
    if (key == FX_Z63_KEY_LONG_EXPOSURE_NR) return fx_test_z63_photo_enhance_stock[1];
    int index = exposure_index(key);
    if (index >= 0) return fx_test_z63_photo_enhance_exposure[index];
    return fx_test_z63_photo_enhance_release;
}

static FxResult write_verified(uint32_t key, uint32_t value) {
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

static int take(FxZ63PhotoEnhance *photo) {
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&photo->lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void give(FxZ63PhotoEnhance *photo) {
    atomic_store_explicit(&photo->lock, 0u, memory_order_release);
}

static int feature_allowed(const FxZ63PortState *port) {
    return port && fx_z63_fenestra_feature_allowed(port, FX_Z63_PHOTO_ENHANCE_FEATURE);
}

static int runtime_allowed(const FxZ63PortState *port) {
    return port && atomic_load_explicit(&port->fenestra_master_on, memory_order_acquire) != 0u &&
           feature_allowed(port);
}

int fx_z63_photo_enhance_menu_allowed(const FxZ63PortState *port) {
    return runtime_allowed(port) && !fx_z63_item51_record_busy();
}

static void reset_exposure_tracks(FxZ63PhotoEnhance *photo) {
    for (uint32_t i = 0u; i < FX_Z63_EXPOSURE_TRACKED_COUNT; ++i) {
        atomic_store_explicit(&photo->exposure_seen[i], 0u, memory_order_release);
        atomic_store_explicit(&photo->exposure_desired[i], 0u, memory_order_release);
        atomic_store_explicit(&photo->exposure_applied[i], 0u, memory_order_release);
        atomic_store_explicit(&photo->exposure_sample[i], 0u, memory_order_release);
    }
}

void fx_z63_photo_enhance_init(FxZ63PhotoEnhance *photo) {
    if (!photo) return;
    atomic_init(&photo->lock, 0u);
    atomic_init(&photo->stock_captured, 0u);
    atomic_init(&photo->flicker_smooth, FX_Z63_FLICKER_SMOOTH_OFF);
    atomic_init(&photo->dark_current_extended, FX_Z63_DARK_CURRENT_THRESHOLD_STOCK);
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

static int ordinary_photo_mode(void) {
    return read_stock(PHOTO_ENHANCE_RELEASE_ADDRESS) <= 2u;
}

/* Micro-step exposure smoothing: High caps a write at 1/6 EV and Low at
 * 1/3 EV, ramped over six writes.  Input/output are signed EV deltas in Q8. */
uint32_t fx_z63_photo_enhance_smooth_gradient(uint32_t level, uint32_t delta_ev_q8,
                                              uint32_t sample_index) {
    if (level >= FX_Z63_FLICKER_SMOOTH_COUNT) return 0u;
    if (level == FX_Z63_FLICKER_SMOOTH_OFF) return delta_ev_q8;
    uint32_t limit = level == FX_Z63_FLICKER_SMOOTH_HIGH ? 43u : 86u;
    uint32_t step = delta_ev_q8 > limit ? limit : delta_ev_q8;
    uint32_t gain = sample_index >= 6u ? 6u : sample_index + 1u;
    return (step * gain + 5u) / 6u;
}

/* Dark-current threshold grows with exposure time and temperature.  The
 * extended gate allows up to 2x the stock threshold, capped at 1023 DN. */
uint32_t fx_z63_photo_enhance_dark_threshold(uint32_t extended, uint32_t exposure_seconds,
                                             uint32_t sensor_c) {
    uint32_t seconds = exposure_seconds > 3600u ? 3600u : exposure_seconds;
    uint32_t temp = sensor_c > 60u ? 60u : sensor_c;
    uint32_t base = 32u + seconds / 4u + temp * 2u;
    if (!extended || base <= 128u) return base > 1023u ? 1023u : base;
    uint32_t grown = 128u + ((base - 128u) * 2u);
    return grown > 1023u ? 1023u : grown;
}

void fx_z63_photo_enhance_arm(FxZ63PortState *port) {
    if (!port) return;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    if (!take(photo)) return;
    int repeated =
        atomic_load_explicit(&photo->stock_captured, memory_order_acquire) != 0u;
    uint32_t applied_before =
        atomic_load_explicit(&photo->applied_flicker, memory_order_acquire);
    uint32_t flicker;
    uint32_t dark;
    if (repeated) {
        flicker = atomic_load_explicit(&photo->flicker_stock, memory_order_acquire);
        dark = atomic_load_explicit(&photo->dark_current_stock, memory_order_acquire);
    } else {
        flicker = read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING);
        dark = read_stock(FX_Z63_KEY_LONG_EXPOSURE_NR);
        atomic_store_explicit(&photo->flicker_stock, flicker, memory_order_release);
        atomic_store_explicit(&photo->dark_current_stock, dark, memory_order_release);
        atomic_store_explicit(&photo->stock_captured, 1u, memory_order_release);
    }
    atomic_store_explicit(&photo->applied_dark_current, dark, memory_order_release);
    atomic_store_explicit(&photo->flicker_smooth, FX_Z63_FLICKER_SMOOTH_OFF, memory_order_release);
    atomic_store_explicit(&photo->dark_current_extended,
                          FX_Z63_DARK_CURRENT_THRESHOLD_STOCK, memory_order_release);
    atomic_store_explicit(&photo->selected, 0u, memory_order_release);
    reset_exposure_tracks(photo);
    PhotoEnhanceCfg cfg;
    if (preimage_ok() && ordinary_photo_mode() && photo_cfg_load(&cfg)) {
        uint32_t stock = cfg.flicker_smooth == FX_Z63_FLICKER_SMOOTH_OFF ? 0u : 1u;
        FxResult result = FX_OK;
        if (stock != applied_before)
            result = write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, stock);
        if (result == FX_OK) {
            atomic_store_explicit(&photo->applied_flicker, stock, memory_order_release);
            atomic_store_explicit(&photo->flicker_smooth, cfg.flicker_smooth,
                                  memory_order_release);
            atomic_store_explicit(&photo->dark_current_extended, cfg.dark_current,
                                  memory_order_release);
            atomic_store_explicit(&photo->selected,
                                  cfg.flicker_smooth != FX_Z63_FLICKER_SMOOTH_OFF ||
                                      cfg.dark_current != FX_Z63_DARK_CURRENT_THRESHOLD_STOCK
                                      ? 1u : 0u,
                                  memory_order_release);
        } else {
            (void)write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, flicker);
            atomic_store_explicit(&photo->applied_flicker,
                                  read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING),
                                  memory_order_release);
        }
    } else {
        if (preimage_ok() && repeated && applied_before != flicker)
            (void)write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, flicker);
        atomic_store_explicit(&photo->applied_flicker,
                              repeated ? read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING) : flicker,
                              memory_order_release);
    }
    give(photo);
}

FxResult fx_z63_photo_enhance_rollback(FxZ63PortState *port) {
    if (!port) return FX_ARGUMENT;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    if (!atomic_load_explicit(&port->fenestra_booted, memory_order_acquire)) {
        fx_z63_photo_enhance_reset(port);
        return FX_OK;
    }
    if (!preimage_ok()) {
        fx_z63_photo_enhance_reset(port);
        return FX_INTEGRITY;
    }
    if (!take(photo)) return FX_BUSY;
    uint32_t flicker = atomic_load_explicit(&photo->flicker_stock, memory_order_acquire);
    uint32_t dark = atomic_load_explicit(&photo->dark_current_stock, memory_order_acquire);
    FxResult result = FX_OK;
    if (atomic_load_explicit(&photo->applied_flicker, memory_order_acquire) != flicker)
        result = write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, flicker);
    if (result == FX_OK &&
        atomic_load_explicit(&photo->applied_dark_current, memory_order_acquire) != dark)
        result = write_verified(FX_Z63_KEY_LONG_EXPOSURE_NR, dark);
    atomic_store_explicit(&photo->applied_flicker,
                          result == FX_OK ? flicker
                                          : read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING),
                          memory_order_release);
    atomic_store_explicit(&photo->applied_dark_current,
                          result == FX_OK ? dark
                                          : read_stock(FX_Z63_KEY_LONG_EXPOSURE_NR),
                          memory_order_release);
    atomic_store_explicit(&photo->flicker_smooth, FX_Z63_FLICKER_SMOOTH_OFF, memory_order_release);
    atomic_store_explicit(&photo->dark_current_extended,
                          FX_Z63_DARK_CURRENT_THRESHOLD_STOCK, memory_order_release);
    atomic_store_explicit(&photo->selected, 0u, memory_order_release);
    atomic_store_explicit(&photo->stock_captured, 0u, memory_order_release);
    reset_exposure_tracks(photo);
    give(photo);
    return result;
}

void fx_z63_photo_enhance_reset(FxZ63PortState *port) {
    if (!port) return;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    atomic_store_explicit(&photo->flicker_smooth, FX_Z63_FLICKER_SMOOTH_OFF, memory_order_release);
    atomic_store_explicit(&photo->dark_current_extended,
                          FX_Z63_DARK_CURRENT_THRESHOLD_STOCK, memory_order_release);
    atomic_store_explicit(&photo->flicker_stock, 0u, memory_order_release);
    atomic_store_explicit(&photo->dark_current_stock, 0u, memory_order_release);
    atomic_store_explicit(&photo->stock_captured, 0u, memory_order_release);
    atomic_store_explicit(&photo->applied_flicker, 0u, memory_order_release);
    atomic_store_explicit(&photo->applied_dark_current, 0u, memory_order_release);
    atomic_store_explicit(&photo->selected, 0u, memory_order_release);
    reset_exposure_tracks(photo);
}

FxResult fx_z63_photo_enhance_select_flicker(FxZ63PortState *port, uint32_t level) {
    if (!runtime_allowed(port) || !preimage_ok() || fx_z63_item51_record_busy() ||
        level >= FX_Z63_FLICKER_SMOOTH_COUNT || !ordinary_photo_mode())
        return FX_STATE;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    if (!take(photo)) return FX_BUSY;
    uint32_t stock = level == FX_Z63_FLICKER_SMOOTH_OFF ? 0u : 1u;
    uint32_t previous_stock = read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING);
    uint32_t previous_level =
        atomic_load_explicit(&photo->flicker_smooth, memory_order_acquire);
    uint32_t previous_selected =
        atomic_load_explicit(&photo->selected, memory_order_acquire);
    FxResult result = write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, stock);
    if (result == FX_OK) {
        atomic_store_explicit(&photo->flicker_smooth, level, memory_order_release);
        atomic_store_explicit(&photo->applied_flicker, stock, memory_order_release);
        atomic_store_explicit(&photo->selected, 1u, memory_order_release);
        result = photo_cfg_save(photo);
        if (result == FX_OK) {
            reset_exposure_tracks(photo);
        } else {
            (void)write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, previous_stock);
            atomic_store_explicit(&photo->flicker_smooth, previous_level, memory_order_release);
            atomic_store_explicit(&photo->applied_flicker,
                                  read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING),
                                  memory_order_release);
            atomic_store_explicit(&photo->selected, previous_selected, memory_order_release);
        }
    } else {
        (void)write_verified(FX_Z63_KEY_EXPOSURE_SMOOTHING, previous_stock);
        atomic_store_explicit(&photo->applied_flicker,
                              read_stock(FX_Z63_KEY_EXPOSURE_SMOOTHING),
                              memory_order_release);
    }
    give(photo);
    return result;
}

FxResult fx_z63_photo_enhance_select_dark_current(FxZ63PortState *port, uint32_t level) {
    if (!runtime_allowed(port) || !preimage_ok() || fx_z63_item51_record_busy() ||
        level >= FX_Z63_DARK_CURRENT_THRESHOLD_COUNT || !ordinary_photo_mode())
        return FX_STATE;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    if (!take(photo)) return FX_BUSY;
    uint32_t previous_level =
        atomic_load_explicit(&photo->dark_current_extended, memory_order_acquire);
    uint32_t previous_selected =
        atomic_load_explicit(&photo->selected, memory_order_acquire);
    atomic_store_explicit(&photo->dark_current_extended, level, memory_order_release);
    atomic_store_explicit(&photo->selected, 1u, memory_order_release);
    FxResult result = photo_cfg_save(photo);
    if (result != FX_OK) {
        atomic_store_explicit(&photo->dark_current_extended, previous_level,
                              memory_order_release);
        atomic_store_explicit(&photo->selected, previous_selected, memory_order_release);
    }
    give(photo);
    return result;
}

uint32_t fx_z63_photo_enhance_flicker(const FxZ63PortState *port) {
    if (!runtime_allowed(port)) return FX_Z63_FLICKER_SMOOTH_OFF;
    uint32_t level = atomic_load_explicit(&port->photo_enhance.flicker_smooth, memory_order_acquire);
    return level < FX_Z63_FLICKER_SMOOTH_COUNT ? level : FX_Z63_FLICKER_SMOOTH_OFF;
}

uint32_t fx_z63_photo_enhance_dark_current(const FxZ63PortState *port) {
    if (!runtime_allowed(port))
        return FX_Z63_DARK_CURRENT_THRESHOLD_STOCK;
    uint32_t level = atomic_load_explicit(&port->photo_enhance.dark_current_extended,
                                          memory_order_acquire);
    return level < FX_Z63_DARK_CURRENT_THRESHOLD_COUNT
        ? level : FX_Z63_DARK_CURRENT_THRESHOLD_STOCK;
}

static int exposure_track_index(uint32_t key) {
    if (key == FX_Z63_KEY_SHUTTER_SPEED) return 0;
    if (key == FX_Z63_KEY_ISO) return 1;
    if (key == FX_Z63_KEY_FNUMBER) return 2;
    return -1;
}

/* Stock interval exposure writes funnel through 0x403FFCD4.  Only writes while
 * our smoothing level is active are delayed; every other key, and the whole
 * feature when Off, returns the original value for the stock leaf. */
uint32_t fx_z63_photo_exposure_filter(uint32_t key, uint32_t value) {
    /* The common setting route also carries Fn3's native assignment keys. */
    if (fx_z63_fn3_setting_observe)
        fx_z63_fn3_setting_observe(key, value);
    int index = exposure_track_index(key);
    if (index < 0) return value;
    FxZ63PortState *port = fx_z63_port_state();
    if (!runtime_allowed(port) || !preimage_ok()) return value;
    FxZ63PhotoEnhance *photo = &port->photo_enhance;
    uint32_t level = atomic_load_explicit(&photo->flicker_smooth, memory_order_acquire);
    if (level == FX_Z63_FLICKER_SMOOTH_OFF || level >= FX_Z63_FLICKER_SMOOTH_COUNT)
        return value;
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
        uint32_t allowed_q8 =
            fx_z63_photo_enhance_smooth_gradient(level, delta_q8, sample);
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

/* Stock interval-duration path at 0x406294A8 decides whether to add the
 * dark-frame duration from the LENR setting.  When Extended is selected and
 * the stock setting is Off, admit LENR once the bounded dark-current model
 * crosses the extended floor. */
uint32_t fx_z63_photo_lenr_should_run(uint32_t stock_on, uint32_t exposure_units) {
    FxZ63PortState *port = fx_z63_port_state();
    if (!runtime_allowed(port) || !preimage_ok()) return stock_on ? 1u : 0u;
    if (stock_on ||
        atomic_load_explicit(&port->photo_enhance.dark_current_extended,
                             memory_order_acquire) != FX_Z63_DARK_CURRENT_THRESHOLD_EXTENDED)
        return stock_on ? 1u : 0u;
    uint32_t threshold =
        fx_z63_photo_enhance_dark_threshold(1u, exposure_units, 20u);
    return threshold >= FX_Z63_DARK_CURRENT_LENR_FLOOR ? 1u : 0u;
}
