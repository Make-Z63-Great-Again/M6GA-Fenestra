/* camera.photo.enhance v2 on Z6III C2.01 (PIE-safe FxZ63ModuleService).
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_photo_enhance.c.
 * Raw firmware addresses live solely in photo_enhance_addrs.h (R-ARCH-11). */
#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "photo_enhance_addrs.h"
#include "photo_ready.h"
#include "port_photo_enhance.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

extern const FxZ63ModuleService fx_z63_photo_enhance_service;

/* Optional weak callbacks supplied by the Port shell or host test fixtures. */
__attribute__((weak)) extern void z63_svc_gate_publish_setting(uint32_t key, uint32_t value);
__attribute__((weak)) extern int fx_z63_item51_record_busy(void);
extern FxResult fx_z63_photo_config_io(uint32_t cmd, FxZ63CardConfigRecord rec, FxServiceReply *a);

typedef struct {
    _Atomic uint32_t lock;
    _Atomic uint32_t feature_on;
    _Atomic uint32_t flicker_smooth;
    _Atomic uint32_t dark_current_extended;
    _Atomic uint32_t flicker_stock;
    _Atomic uint32_t dark_current_stock;
    _Atomic uint32_t selected;
    _Atomic uint32_t smoothing_own; /* stock value + 1, or 0 if uncaptured */
    _Atomic uint32_t smoothing_set; /* last written value + 1, or 0 if none */
    _Atomic uint32_t exposure_seen[FX_Z63_EXPOSURE_TRACKED_COUNT];
    _Atomic uint32_t exposure_desired[FX_Z63_EXPOSURE_TRACKED_COUNT];
    _Atomic uint32_t exposure_applied[FX_Z63_EXPOSURE_TRACKED_COUNT];
    _Atomic uint32_t exposure_sample[FX_Z63_EXPOSURE_TRACKED_COUNT];
} PhotoEnhanceState;

static PhotoEnhanceState s_pe = {
    .feature_on = 1u,
};

#if defined(__aarch64__) && defined(FX_FREESTANDING)
static int pe_preimage_ok(void)
{
    return FW_AT(uint32_t, Z63_PE_STOCK_SETTING_GET) == Z63_PE_STOCK_SETTING_GET_W &&
           FW_AT(uint32_t, Z63_PE_STOCK_SET) == Z63_PE_STOCK_SET_W;
}

static uint32_t pe_read_stock(uint32_t key)
{
    return ((uint32_t (*)(uint32_t))(uintptr_t)Z63_PE_STOCK_SETTING_GET)(key);
}

static FxResult pe_write_verified(uint32_t key, uint32_t value)
{
    uint32_t rc = ((uint32_t (*)(uint32_t, uint32_t))(uintptr_t)Z63_PE_STOCK_SET)(key, value);
    if ((rc & 1u) == 0u)
        return FX_IO;
    return pe_read_stock(key) == value ? FX_OK : FX_INTEGRITY;
}
#else
extern int fx_test_z63_photo_enhance_preimage_ok(void);
extern uint32_t fx_test_z63_photo_enhance_read(uint32_t key);
extern FxResult fx_test_z63_photo_enhance_write(uint32_t key, uint32_t value);

__attribute__((weak)) int fx_test_z63_photo_enhance_preimage_ok(void) { return 1; }
__attribute__((weak)) uint32_t fx_test_z63_photo_enhance_read(uint32_t key) { (void)key; return 0u; }
__attribute__((weak)) FxResult fx_test_z63_photo_enhance_write(uint32_t key, uint32_t value)
{
    (void)key;
    (void)value;
    return FX_OK;
}

#define pe_preimage_ok()          (fx_test_z63_photo_enhance_preimage_ok() != 0)
#define pe_read_stock(key)        fx_test_z63_photo_enhance_read(key)
#define pe_write_verified(k, val) fx_test_z63_photo_enhance_write((k), (val))
#endif

static int pe_record_busy(void)
{
    if (fx_z63_recording_phase() != FX_Z63_RECORDING_IDLE)
        return 1;
    if (fx_z63_item51_record_busy)
        return fx_z63_item51_record_busy() != 0;
    return 0;
}

static int pe_allowed(void)
{
    return photo_feature_on(Z63_FEATURE_PHOTO_ENHANCE) &&
           atomic_load_explicit(&s_pe.feature_on, memory_order_acquire) != 0u;
}

static int pe_ordinary_photo_mode(void)
{
    return pe_read_stock(Z63_PE_KEY_RELEASE) <= 2u;
}

static int pe_exposure_index(uint32_t key)
{
    if (key == Z63_PE_KEY_SHUTTER_SPEED) return 0;
    if (key == Z63_PE_KEY_ISO) return 1;
    if (key == Z63_PE_KEY_FNUMBER) return 2;
    return -1;
}

static int pe_take(void)
{
    for (uint32_t spin = 0u; spin < 64u; ++spin) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_weak_explicit(
                &s_pe.lock, &expected, 1u,
                memory_order_acquire, memory_order_relaxed))
            return 1;
    }
    return 0;
}

static void pe_give(void)
{
    atomic_store_explicit(&s_pe.lock, 0u, memory_order_release);
}

static void pe_reset_tracks(void)
{
    for (uint32_t i = 0u; i < FX_Z63_EXPOSURE_TRACKED_COUNT; ++i) {
        atomic_store_explicit(&s_pe.exposure_seen[i], 0u, memory_order_release);
        atomic_store_explicit(&s_pe.exposure_desired[i], 0u, memory_order_release);
        atomic_store_explicit(&s_pe.exposure_applied[i], 0u, memory_order_release);
        atomic_store_explicit(&s_pe.exposure_sample[i], 0u, memory_order_release);
    }
}

static void pe_reset_state(void)
{
    atomic_store_explicit(&s_pe.flicker_smooth, FX_Z63_FLICKER_SMOOTH_OFF, memory_order_release);
    atomic_store_explicit(&s_pe.dark_current_extended, FX_Z63_DARK_CURRENT_THRESHOLD_STOCK, memory_order_release);
    atomic_store_explicit(&s_pe.flicker_stock, 0u, memory_order_release);
    atomic_store_explicit(&s_pe.dark_current_stock, 0u, memory_order_release);
    atomic_store_explicit(&s_pe.selected, 0u, memory_order_release);
    pe_reset_tracks();
}

/* Restores camera's own smoothing value if the user has not changed it since. */
static void pe_restore_smoothing(void)
{
    const uint32_t own = atomic_exchange_explicit(&s_pe.smoothing_own, 0u, memory_order_acq_rel);
    const uint32_t set = atomic_exchange_explicit(&s_pe.smoothing_set, 0u, memory_order_acq_rel);
    if (own && set && own != set && pe_preimage_ok() &&
        pe_read_stock(Z63_PE_KEY_EXPOSURE_SMOOTHING) == set - 1u) {
        (void)pe_write_verified(Z63_PE_KEY_EXPOSURE_SMOOTHING, own - 1u);
    }
}

void fx_z63_photo_enhance_set_enabled(int enabled)
{
    atomic_store_explicit(&s_pe.feature_on, enabled ? 1u : 0u, memory_order_release);
}

static FxResult pe_status(FxServiceReply *reply)
{
    FxZ63PhotoEnhanceStatus st = {0};
    if (!fx_z63_app_ready()) {
        memcpy(reply->data, &st, sizeof(st));
        reply->bytes = (uint32_t)sizeof(st);
        return FX_OK;
    }
    uint32_t flags = 0u;
    const int ready = pe_preimage_ok();
    const int ordinary = pe_ordinary_photo_mode();
    const int busy = pe_record_busy();
    if (pe_allowed() && ready && ordinary && !busy)
        flags |= FX_Z63_PHOTO_ENHANCE_FLAG_ALLOWED;
    if (ready) flags |= FX_Z63_PHOTO_ENHANCE_FLAG_PREIMAGE;
    if (ordinary) flags |= FX_Z63_PHOTO_ENHANCE_FLAG_ORDINARY;
    if (busy) flags |= FX_Z63_PHOTO_ENHANCE_FLAG_BUSY;
    flags |= FX_Z63_PHOTO_ENHANCE_FLAG_READY;
    st.flags = flags;
    st.smoothing_stock = pe_read_stock(Z63_PE_KEY_EXPOSURE_SMOOTHING);
    st.lenr_stock = pe_read_stock(Z63_PE_KEY_LONG_EXPOSURE_NR);
    st.release_stock = pe_read_stock(Z63_PE_KEY_RELEASE);
    memcpy(reply->data, &st, sizeof(st));
    reply->bytes = (uint32_t)sizeof(st);
    return FX_OK;
}

static FxResult pe_write_smoothing(const FxServiceRequest *q)
{
    if (q->bytes != sizeof(FxZ63PhotoEnhanceRequest))
        return FX_ARGUMENT;
    FxZ63PhotoEnhanceRequest req;
    memcpy(&req, q->data, sizeof(req));
    if (req.reserved || req.level > 1u)
        return FX_ARGUMENT;
    if (!pe_allowed())
        return FX_CAPABILITY;
    if (!pe_preimage_ok())
        return FX_INTEGRITY;
    if (pe_record_busy())
        return FX_BUSY;
    if (!pe_ordinary_photo_mode())
        return FX_STATE;
    uint32_t none = 0u;
    (void)atomic_compare_exchange_strong_explicit(
        &s_pe.smoothing_own, &none,
        pe_read_stock(Z63_PE_KEY_EXPOSURE_SMOOTHING) + 1u,
        memory_order_acq_rel, memory_order_acquire);
    atomic_store_explicit(&s_pe.smoothing_set, req.level + 1u, memory_order_release);
    return pe_write_verified(Z63_PE_KEY_EXPOSURE_SMOOTHING, req.level);
}

static FxResult pe_report(const FxServiceRequest *q)
{
    if (q->bytes != sizeof(FxZ63PhotoEnhanceReport))
        return FX_ARGUMENT;
    FxZ63PhotoEnhanceReport r;
    memcpy(&r, q->data, sizeof(r));
    if (r.reserved || r.active > 1u ||
        r.flicker_level >= FX_Z63_FLICKER_SMOOTH_COUNT ||
        r.dark_level >= FX_Z63_DARK_CURRENT_THRESHOLD_COUNT ||
        r.flicker_limit_q8 > 256u ||
        r.lenr_units_floor > 1024u)
        return FX_ARGUMENT;
    const uint32_t prev = atomic_load_explicit(&s_pe.flicker_smooth, memory_order_acquire);
    if (prev != r.flicker_level)
        pe_reset_tracks();
    atomic_store_explicit(&s_pe.flicker_smooth, r.flicker_level, memory_order_release);
    atomic_store_explicit(&s_pe.dark_current_extended, r.dark_level, memory_order_release);
    atomic_store_explicit(&s_pe.flicker_stock, r.flicker_limit_q8, memory_order_release);
    atomic_store_explicit(&s_pe.dark_current_stock, r.lenr_units_floor, memory_order_release);
    atomic_store_explicit(&s_pe.selected, r.active, memory_order_release);
    return FX_OK;
}

static FxResult pe_config(const FxServiceRequest *q, FxServiceReply *reply, int save)
{
    if (q->bytes != (save ? FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES : 0u))
        return FX_ARGUMENT;
    if (!pe_allowed()) return FX_INTERRUPTED;
    FxZ63CardConfigRecord rec = {0};
    if (save) {
        if (pe_record_busy() || !pe_preimage_ok() || !pe_ordinary_photo_mode())
            return FX_BUSY;
        rec.bytes = q->bytes;
        memcpy(rec.record, q->data, q->bytes);
        FxResult rc = fx_z63_photo_config_io(FX_Z63_CARD_CONFIG_WRITE, rec, reply);
        if (rc != FX_OK) return rc;
        if (!pe_allowed()) return FX_INTERRUPTED;
    }
    FxResult rc = fx_z63_photo_config_io(FX_Z63_CARD_CONFIG_READ, rec, reply);
    if (rc != FX_OK) return save && rc == FX_EMPTY ? FX_IO : rc;
    uint32_t bytes = reply->bytes;
    reply->bytes = 0u;
    if (bytes != sizeof(rec)) return FX_INTEGRITY;
    memcpy(&rec, reply->data, sizeof(rec));
    if (rec.bytes != FX_Z63_PHOTO_ENHANCE_CONFIG_BYTES)
        return save ? FX_INTEGRITY : FX_EMPTY;
    if (save) return memcmp(rec.record, q->data, q->bytes) ? FX_INTEGRITY : FX_OK;
    memcpy(reply->data, rec.record, rec.bytes);
    reply->bytes = rec.bytes;
    return FX_OK;
}

uint32_t fx_z63_photo_exposure_filter(uint32_t key, uint32_t value)
{
    if (z63_svc_gate_publish_setting)
        z63_svc_gate_publish_setting(key, value);
    const int index = pe_exposure_index(key);
    if (index < 0)
        return value;
    if (!pe_allowed() || !pe_preimage_ok())
        return value;
    const uint32_t level = atomic_load_explicit(&s_pe.flicker_smooth, memory_order_acquire);
    if (level == FX_Z63_FLICKER_SMOOTH_OFF || level >= FX_Z63_FLICKER_SMOOTH_COUNT)
        return value;
    const uint32_t limit = atomic_load_explicit(&s_pe.flicker_stock, memory_order_acquire);
    if (!limit || !pe_take())
        return value;
    if (!atomic_load_explicit(&s_pe.exposure_seen[index], memory_order_acquire)) {
        atomic_store_explicit(&s_pe.exposure_seen[index], 1u, memory_order_release);
        atomic_store_explicit(&s_pe.exposure_desired[index], value, memory_order_release);
        atomic_store_explicit(&s_pe.exposure_applied[index], value, memory_order_release);
        atomic_store_explicit(&s_pe.exposure_sample[index], 6u, memory_order_release);
        pe_give();
        return value;
    }
    const uint32_t applied = atomic_load_explicit(&s_pe.exposure_applied[index], memory_order_acquire);
    const uint32_t desired_before = atomic_load_explicit(&s_pe.exposure_desired[index], memory_order_acquire);
    uint32_t sample = atomic_load_explicit(&s_pe.exposure_sample[index], memory_order_acquire);
    if (desired_before == applied ||
        (desired_before > applied) != (value > applied) ||
        (desired_before < applied) != (value < applied))
        sample = 0u;
    const uint32_t delta = value > applied ? value - applied : applied - value;
    uint32_t next = value;
    if (delta) {
        const uint32_t delta_q8 = (uint32_t)(((uint64_t)delta * 256u) / 6u);
        const uint32_t step = delta_q8 > limit ? limit : delta_q8;
        const uint32_t gain = sample >= 6u ? 6u : sample + 1u;
        const uint32_t allowed_q8 = (step * gain + 5u) / 6u;
        uint32_t ticks = (allowed_q8 * 6u) / 256u;
        if (!ticks) ticks = 1u;
        if (ticks > delta) ticks = delta;
        next = value > applied ? applied + ticks : applied - ticks;
        if (sample < 6u) ++sample;
    } else {
        sample = 6u;
    }
    atomic_store_explicit(&s_pe.exposure_seen[index], 1u, memory_order_release);
    atomic_store_explicit(&s_pe.exposure_desired[index], value, memory_order_release);
    atomic_store_explicit(&s_pe.exposure_applied[index], next, memory_order_release);
    atomic_store_explicit(&s_pe.exposure_sample[index], sample, memory_order_release);
    pe_give();
    return next;
}

uint32_t fx_z63_photo_lenr_should_run(uint32_t stock_on, uint32_t exposure_units)
{
    if (!pe_allowed() || !pe_preimage_ok())
        return stock_on ? 1u : 0u;
    if (stock_on)
        return 1u;
    const uint32_t floor = atomic_load_explicit(&s_pe.dark_current_stock, memory_order_acquire);
    return (floor && exposure_units >= floor) ? 1u : 0u;
}

static FxResult pe_call(FxPlatformOwner *owner, uint32_t op,
                        const FxServiceRequest *q, FxServiceReply *a)
{
    (void)owner;
    if (!q || !a)
        return FX_ARGUMENT;
    a->bytes = 0u;
    switch (op) {
    case FX_Z63_PHOTO_ENHANCE_STATUS:
        return q->bytes ? FX_ARGUMENT : pe_status(a);
    case FX_Z63_PHOTO_ENHANCE_WRITE_SMOOTHING:
        return pe_write_smoothing(q);
    case FX_Z63_PHOTO_ENHANCE_REPORT:
        return pe_report(q);
    case FX_Z63_PHOTO_ENHANCE_CLEAR:
        if (q->bytes) return FX_ARGUMENT;
        pe_restore_smoothing();
        pe_reset_state();
        return FX_OK;
    case FX_Z63_PHOTO_ENHANCE_CONFIG_READ:
    case FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE:
        return pe_config(q, a, op == FX_Z63_PHOTO_ENHANCE_CONFIG_WRITE);
    default:
        return FX_ARGUMENT;
    }
}

static void pe_stop(void)
{
    pe_restore_smoothing();
    pe_reset_state();
}

const FxZ63ModuleService fx_z63_photo_enhance_service = {
    .call = pe_call,
    .stop = pe_stop,
};
