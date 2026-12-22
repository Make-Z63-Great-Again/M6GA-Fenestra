#include "port_drive.h"
#include "movie_trace_bridge.h"

#include "gyro_bridge.h"
#include "item51.h"
#include "port.h"
#include "prores.h"
#include "record_session.h"
#include "fenestra_memory.h"

#include <stdatomic.h>
#include <stddef.h>
#include <limits.h>
#include "fenestra_weak.h"

#define FX_Z63_MOVIE_STATE_ADDRESS UINT64_C(0xa03d857e0)
#define FX_Z63_REC_FILE_TYPE_ADDRESS UINT64_C(0xa03f0eee0)
#define FX_Z63_REC_SIZE_ADDRESS UINT64_C(0xa03f0efc4)
#define FX_Z63_STOCK_HANDLE_SENTINEL UINT32_C(0x7fff0000)
#define FX_Z63_EXFAT_MAX_HANDLE 29u
#define FX_Z63_MEDIA_IO_INTERRUPTED UINT32_C(0x80000001)
#define FX_Z63_REC_PRORES_FILE_TYPE 4u

extern uint64_t fx_z63_thermal_stock_sample(uint64_t, uint64_t, uint64_t, uint64_t,
                                            uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_thermal_stock_event(uint64_t, uint64_t, uint64_t, uint64_t,
                                           uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_movie_stock_stop(void);
extern uint32_t fx_z63_movie_stock_flush(uint32_t);
extern uint64_t fx_z63_movie_stock_open(uint64_t, uint64_t, uint64_t, uint64_t);
extern uint64_t fx_z63_movie_stock_close(uint64_t);
extern uint32_t fx_z63_media_stock_remount(const void *);
extern int32_t fx_z63_stock_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_stock_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
extern uint32_t fx_z63_stock_journal_native_remove(const char *);
extern uint32_t fx_z63_stock_directory_open(const char *, int32_t *);
extern uint32_t fx_z63_stock_directory_next(int32_t, void *);
extern uint32_t fx_z63_stock_directory_close(int32_t);
extern uint32_t fx_z63_stock_pixel_card_rename(const char *, const char *);
extern uint32_t fx_z63_stock_card_mkdir(const char *);
extern uint32_t fx_z63_stock_card_seek64(int32_t, int64_t, uint32_t, uint64_t *);
FX_WEAK_DECL(int, fx_z63_fenestra_feature_allowed, (const FxZ63PortState *port, const char *id));

static _Atomic uint32_t g_lock, g_bound, g_owner, g_generation, g_revision;
static _Atomic uint64_t g_lease;
static _Atomic uint32_t g_track_mask, g_thermal_armed, g_thermal_profile;
static _Atomic uint32_t g_thermal_state, g_thermal_samples, g_thermal_alarms;
static _Atomic int32_t g_thermal_peak, g_thermal_last;
static _Atomic uint32_t g_watermark_limit, g_watermark_alarm;
static _Atomic int32_t g_temp[4];
static _Atomic uint32_t g_temp_sequence, g_thermal_event_sequence;

static int bridge_take(void)
{
    uint32_t tries = 0u;
    while (atomic_exchange_explicit(&g_lock, 1u, memory_order_acquire)) {
        if (++tries >= 200000u)
            return 0;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    }
    return 1;
}

static void bridge_give(void)
{
    atomic_store_explicit(&g_lock, 0u, memory_order_release);
}

static int owner_ok(const FxPlatformOwner *owner, uint64_t token)
{
    return owner && token && atomic_load_explicit(&g_bound, memory_order_acquire) &&
        atomic_load_explicit(&g_lease, memory_order_acquire) == token &&
        atomic_load_explicit(&g_owner, memory_order_relaxed) == owner->owner &&
        atomic_load_explicit(&g_generation, memory_order_relaxed) == owner->generation;
}

static int feature_allowed(const FxZ63PortState *port)
{
    return !FX_WEAK_HOOK_PRESENT(fx_z63_fenestra_feature_allowed) ||
        fx_z63_fenestra_feature_allowed(port, "gyro_gcsv") ||
        fx_z63_fenestra_feature_allowed(port, "thermal_stop");
}

static void clear_commands(FxZ63MovieTrace *trace)
{
    if (!trace) return;
    atomic_store_explicit(&trace->thermal_stop_pending, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_stop_started, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_flush_requested, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_flush_claimed, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_flush_done, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_flush_tick, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_watchdog_fired, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_file_handle, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_flush_result, 0u, memory_order_release);
    atomic_store_explicit(&trace->thermal_stop_result, 0u, memory_order_release);
}

static void mirror_config(FxZ63PortState *port)
{
    if (!port) return;
    FxZ63MovieTrace *trace = &port->movie_trace;
    trace->thermal.armed = atomic_load_explicit(&g_thermal_armed, memory_order_relaxed);
    trace->thermal.profile = atomic_load_explicit(&g_thermal_profile, memory_order_relaxed);
    trace->thermal.state = atomic_load_explicit(&g_thermal_state, memory_order_relaxed);
    trace->thermal.samples = atomic_load_explicit(&g_thermal_samples, memory_order_relaxed);
    trace->thermal.alarms = atomic_load_explicit(&g_thermal_alarms, memory_order_relaxed);
    trace->thermal.peak_c = (int16_t)atomic_load_explicit(&g_thermal_peak, memory_order_relaxed);
    trace->thermal.last_c = (int16_t)atomic_load_explicit(&g_thermal_last, memory_order_relaxed);
    trace->watermark.limit_Bps =
        atomic_load_explicit(&g_watermark_limit, memory_order_relaxed);
    trace->watermark.alarm =
        atomic_load_explicit(&g_watermark_alarm, memory_order_relaxed);
}

void fx_z63_movie_trace_clear_policy(void)
{
    if (!bridge_take()) return;
    atomic_store_explicit(&g_track_mask, 0u, memory_order_release);
    atomic_store_explicit(&g_thermal_armed, 0u, memory_order_release);
    atomic_store_explicit(&g_watermark_limit, 0u, memory_order_release);
    FxZ63PortState *port = fx_z63_port_state();
    if (port) {
        clear_commands(&port->movie_trace);
        mirror_config(port);
    }
    uint32_t revision = atomic_load_explicit(&g_revision, memory_order_acquire);
    atomic_store_explicit(&g_revision, revision + 1u, memory_order_release);
    bridge_give();
}

static int media_status(uint32_t code)
{
    return (code & ~UINT32_C(1)) == FX_Z63_MEDIA_SUSPENDED;
}
static int media_io_blocked(void);
static void media_io_rejected(void);

#if defined(__aarch64__)
static uint32_t media_error_latch(void)
{
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa02fb6018);
}
/* The camera's drive number and drive status calls: two memory reads. */
static int boot_card_ready(void)
{
    const char spec[3] = {z63_port_drive(), ':', 0};
    const uint32_t drive = ((uint32_t (*)(const char *))(uintptr_t)UINT32_C(0x4090cbb4))(spec);
    return drive <= 7u && ((uint32_t (*)(uint32_t))(uintptr_t)UINT32_C(0x4090cb54))(drive) == 0u;
}
#else
extern int fx_test_z63_boot_card_ready;
static int boot_card_ready(void) { return fx_test_z63_boot_card_ready; }
extern uint32_t fx_test_z63_media_error;
static uint32_t media_error_latch(void) { return fx_test_z63_media_error; }
#endif

#if defined(__aarch64__)
extern uint64_t fx_z63_movie_stock_write(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
static uint32_t movie_state(void)
{
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_MOVIE_STATE_ADDRESS;
}
extern uint64_t fx_z63_media_stock_xlate(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
static uint32_t rec_file_type(void)
{
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_REC_FILE_TYPE_ADDRESS;
}
static uint32_t rec_size(void)
{
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_REC_SIZE_ADDRESS;
}
#else
extern uint64_t fx_z63_movie_stock_write(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint32_t fx_test_z63_movie_state;
static uint32_t movie_state(void) { return fx_test_z63_movie_state; }
extern uint64_t fx_z63_media_stock_xlate(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
extern uint32_t fx_test_z63_rec_file_type, fx_test_z63_rec_size;
static uint32_t rec_file_type(void) { return fx_test_z63_rec_file_type; }
static uint32_t rec_size(void) { return fx_test_z63_rec_size; }
#endif

static int valid_file_handle(uint32_t handle)
{
    return handle != FX_Z63_STOCK_HANDLE_SENTINEL &&
           (handle >> 16) <= 1u && (handle & UINT32_C(0xffff)) <= FX_Z63_EXFAT_MAX_HANDLE;
}

static void movie_handle_lock(FxZ63MovieTrace *trace)
{
    uint32_t expected;
    do {
        expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&trace->handle_lock, &expected, 1u,
                                                  memory_order_acquire, memory_order_relaxed))
            return;
#if defined(__aarch64__)
        __asm__ volatile("yield" ::: "memory");
#endif
    } while (1);
}

static void movie_handle_unlock(FxZ63MovieTrace *trace)
{
    atomic_store_explicit(&trace->handle_lock, 0u, memory_order_release);
}

static FxZ63MovieHandleSlot *movie_handle_find_locked(FxZ63MovieTrace *trace,
                                                      uint32_t handle)
{
    for (uint32_t i = 0u; i < FX_Z63_MOVIE_MAX_HANDLES; ++i) {
        FxZ63MovieHandleSlot *slot = &trace->handles[i];
        if (atomic_load_explicit(&slot->state, memory_order_relaxed) == 1u &&
            atomic_load_explicit(&slot->handle, memory_order_relaxed) == handle)
            return slot;
    }
    return 0;
}

static int movie_handle_add(FxZ63MovieTrace *trace, uint32_t handle)
{
    if (movie_handle_find_locked(trace, handle))
        return 1;
    for (uint32_t i = 0u; i < FX_Z63_MOVIE_MAX_HANDLES; ++i) {
        FxZ63MovieHandleSlot *slot = &trace->handles[i];
        if (atomic_load_explicit(&slot->state, memory_order_relaxed) == 0u) {
            atomic_store_explicit(&slot->handle, handle, memory_order_relaxed);
            atomic_store_explicit(&slot->state, 1u, memory_order_release);
            atomic_fetch_add_explicit(&trace->handle_count, 1u, memory_order_release);
            return 1;
        }
    }
    atomic_fetch_add_explicit(&trace->handle_drops, 1u, memory_order_release);
    return 0;
}

static void movie_handle_remove(FxZ63MovieTrace *trace, uint32_t handle)
{
    FxZ63MovieHandleSlot *slot = movie_handle_find_locked(trace, handle);
    if (!slot) return;
    atomic_store_explicit(&slot->state, 0u, memory_order_release);
    atomic_store_explicit(&slot->handle, 0u, memory_order_relaxed);
    atomic_fetch_sub_explicit(&trace->handle_count, 1u, memory_order_release);
}

static void movie_handles_clear(FxZ63MovieTrace *trace)
{
    movie_handle_lock(trace);
    for (uint32_t i = 0u; i < FX_Z63_MOVIE_MAX_HANDLES; ++i) {
        atomic_store_explicit(&trace->handles[i].state, 0u, memory_order_relaxed);
        atomic_store_explicit(&trace->handles[i].handle, 0u, memory_order_relaxed);
    }
    atomic_store_explicit(&trace->handle_count, 0u, memory_order_release);
    movie_handle_unlock(trace);
}

static uint32_t movie_handles_snapshot(FxZ63MovieTrace *trace, uint32_t *out)
{
    uint32_t count = 0u;
    movie_handle_lock(trace);
    for (uint32_t i = 0u; i < FX_Z63_MOVIE_MAX_HANDLES; ++i) {
        FxZ63MovieHandleSlot *slot = &trace->handles[i];
        if (atomic_load_explicit(&slot->state, memory_order_relaxed) == 1u)
            out[count++] = atomic_load_explicit(&slot->handle, memory_order_relaxed);
    }
    movie_handle_unlock(trace);
    return count;
}

static int ascii_case_equal(char a, char b)
{
    if (a >= 'A' && a <= 'Z') a = (char)(a - ('A' - 'a'));
    if (b >= 'A' && b <= 'Z') b = (char)(b - ('A' - 'a'));
    return a == b;
}

static uint32_t movie_path_mask(uint64_t path)
{
    if (!path) return 0u;
    const char *name = (const char *)(uintptr_t)path;
    uint32_t length = 0u;
    while (length < 260u && name[length] != '\0') ++length;
    if (length < 4u || length >= 260u) return 0u;
    const char *ext = name + length - 4u;
    if (ext[0] != '.') return 0u;
    if (ascii_case_equal(ext[1], 'm') && ascii_case_equal(ext[2], 'o') &&
        ascii_case_equal(ext[3], 'v'))
        return UINT32_C(1);
    if (ascii_case_equal(ext[1], 'n') && ascii_case_equal(ext[2], 'e') &&
        ascii_case_equal(ext[3], 'v'))
        return UINT32_C(2);
    if (ext[1] == '~' && ext[2] == 'O' && ext[3] == 'V') return UINT32_C(4);
    if (ext[1] == '~' && ext[2] == 'E' && ext[3] == 'V') return UINT32_C(8);
    if (ext[1] == '~' && ext[2] == 'P' && ext[3] == '4') return UINT32_C(16);
    return 0u;
}

static int movie_recording_context(void)
{
    if (movie_state() != 0u) return 1;
    FxZ63RecordSession *session = fx_z63_record_session_state();
    return session &&
        atomic_load_explicit(&session->phase, memory_order_acquire) != FX_Z63_RECORD_IDLE;
}

uint64_t fx_z63_movie_open_gate(uint64_t path, uint64_t flags, uint64_t mode,
                                uint64_t create_flag)
{
    /* This is the camera's own open, for either card. Refuse only files on
     * the card that was taken out. The calls below that take a handle go to
     * stock, which knows what card the handle is on. */
    const char *name = (const char *)(uintptr_t)path;
    if (fx_z63_port_media_removed() && name &&
        ascii_case_equal(name[0], z63_port_drive() == 'B' ? 'b' : 'a') && name[1] == ':') {
        fx_z63_port_card_io_rejected();
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t epoch = port ? atomic_load_explicit(&port->movie_trace.session_epoch,
                                                 memory_order_acquire) : 0u;
    uint64_t result = fx_z63_movie_stock_open(path, flags, mode, create_flag);
    uint32_t handle = (uint32_t)result;
    if (port && ((uint32_t)result & UINT32_C(0x80000000)) == 0u && create_flag &&
        movie_state() != 0u)
        fx_z63_gyro_note_video_open((const char *)(uintptr_t)path, 1);
    uint32_t track = atomic_load_explicit(&g_track_mask, memory_order_acquire);
    if (port && ((uint32_t)result & UINT32_C(0x80000000)) == 0u &&
        fx_z63_item51_master(&port->item51) && track &&
        (movie_path_mask(path) & track) && valid_file_handle(handle)) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        movie_handle_lock(trace);
        if (epoch != atomic_load_explicit(&trace->session_epoch, memory_order_acquire) ||
            !movie_recording_context())
            atomic_fetch_add_explicit(&trace->handle_drops, 1u, memory_order_release);
        else
            (void)movie_handle_add(trace, handle);
        movie_handle_unlock(trace);
    }
    return result;
}

uint64_t fx_z63_movie_close_gate(uint64_t handle64)
{
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t handle = (uint32_t)handle64;
    if (port) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        int tracked;
        movie_handle_lock(trace);
        tracked = movie_handle_find_locked(trace, handle) != 0;
        movie_handle_unlock(trace);
        if (tracked && fx_z63_item51_master(&port->item51) &&
            atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire) &&
            !atomic_load_explicit(&trace->thermal_flush_done, memory_order_acquire)) {
            uint32_t flush_result = fx_z63_movie_stock_flush(handle);
            atomic_store_explicit(&trace->thermal_flush_result, flush_result,
                                  memory_order_release);
        }
    }
    uint64_t result = fx_z63_movie_stock_close(handle64);
    if (port && ((uint32_t)result & UINT32_C(0x80000000)) == 0u) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        movie_handle_lock(trace);
        movie_handle_remove(trace, handle);
        movie_handle_unlock(trace);
    }
    return result;
}

uint64_t fx_z63_movie_write_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    FxZ63PortState *port = fx_z63_port_state();
    uint64_t result = fx_z63_movie_stock_write(a0, a1, a2, a3, a4, a5, a6, a7);
    if (port && fx_z63_item51_master(&port->item51)) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        uint32_t recording = movie_state() != 0u;
        if (atomic_fetch_add_explicit(&trace->writes, 1u, memory_order_relaxed) == 0u)
            atomic_store_explicit(&trace->first_write_movie_state, recording,
                                  memory_order_relaxed);
        atomic_fetch_add_explicit(&trace->bytes_lo, (uint32_t)a2, memory_order_relaxed);
        if (recording)
            atomic_fetch_add_explicit(&trace->write_while_recording, 1u,
                                      memory_order_relaxed);
        if (recording && valid_file_handle((uint32_t)a0)) {
            movie_handle_lock(trace);
            int tracked = movie_handle_find_locked(trace, (uint32_t)a0) != 0;
            movie_handle_unlock(trace);
            if (tracked)
                atomic_store_explicit(&trace->thermal_file_handle, (uint32_t)a0,
                                      memory_order_release);
        }
        atomic_store_explicit(&trace->last_result, (uint32_t)result, memory_order_relaxed);
        if ((uint32_t)result & 0x80000000u)
            atomic_fetch_add_explicit(&trace->errors, 1u, memory_order_relaxed);
        if (atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire) &&
            !atomic_load_explicit(&trace->thermal_flush_done, memory_order_acquire)) {
            uint32_t expected = 0u;
            if (atomic_compare_exchange_strong_explicit(&trace->thermal_flush_claimed,
                                                        &expected, 1u,
                                                        memory_order_acq_rel,
                                                        memory_order_relaxed)) {
                uint32_t handles[FX_Z63_MOVIE_MAX_HANDLES];
                uint32_t count = movie_handles_snapshot(trace, handles);
                for (uint32_t i = 0u; i < count; ++i) {
                    movie_handle_lock(trace);
                    int still_open = movie_handle_find_locked(trace, handles[i]) != 0;
                    movie_handle_unlock(trace);
                    if (!still_open) continue;
                    uint32_t flush_result = fx_z63_movie_stock_flush(handles[i]);
                    movie_handle_lock(trace);
                    still_open = movie_handle_find_locked(trace, handles[i]) != 0;
                    movie_handle_unlock(trace);
                    if (still_open)
                        atomic_store_explicit(&trace->thermal_flush_result, flush_result,
                                              memory_order_release);
                }
                atomic_store_explicit(&trace->thermal_flush_done, 1u, memory_order_release);
            }
        }
    }
    return result;
}

static void mechanical_stop_step(FxZ63PortState *port)
{
    FxZ63MovieTrace *trace = &port->movie_trace;
    if (atomic_load_explicit(&trace->thermal_stop_started, memory_order_acquire))
        return;
    if (!atomic_load_explicit(&trace->thermal_stop_pending, memory_order_acquire))
        return;
    if (fx_z63_port_media_removed() && !movie_state()) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&trace->thermal_stop_started, &expected, 1u,
                                                    memory_order_acq_rel, memory_order_relaxed)) {
            media_io_rejected();
            atomic_store_explicit(&trace->thermal_stop_result, FX_Z63_MEDIA_IO_INTERRUPTED,
                                  memory_order_release);
        }
        return;
    }
    if (atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire) &&
        !atomic_load_explicit(&trace->thermal_flush_done, memory_order_acquire) &&
        !atomic_load_explicit(&trace->thermal_watchdog_fired, memory_order_acquire)) {
        if (atomic_load_explicit(&trace->handle_count, memory_order_acquire) != 0u)
            return;
        atomic_store_explicit(&trace->thermal_flush_done, 1u, memory_order_release);
    }
    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(&trace->thermal_stop_started, &expected, 1u,
                                                 memory_order_acq_rel, memory_order_relaxed))
        return;
    uint32_t result = (uint32_t)fx_z63_movie_stock_stop();
    atomic_store_explicit(&trace->thermal_stop_result, result, memory_order_release);
    atomic_store_explicit(&trace->thermal_stop_pending, 0u, memory_order_release);
}

void fx_z63_movie_trace_tick(FxZ63PortState *port)
{
    if (!port) return;
    (void)atomic_fetch_add_explicit(&port->movie_trace.tick, 1u, memory_order_relaxed);
    mechanical_stop_step(port);
}

uint64_t fx_z63_media_suspend_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    FxZ63PortState *port = fx_z63_port_state();
    uint64_t result = fx_z63_media_stock_xlate(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t code = (uint32_t)result;
    const uint32_t error = media_error_latch();
    /* The word does not say which card. Our own card also sends a slot event. */
    if (media_status(error) && !boot_card_ready()) {
        if (!port) fx_z63_port_media_latch(0, error);
        else {
            const uint32_t previous = atomic_exchange_explicit(
                &port->media_error_observed, error, memory_order_acq_rel);
            if (!media_status(previous)) fx_z63_port_media_latch(port, error);
        }
    }
    if (port && (code == FX_Z63_MEDIA_SUSPENDED ||
                 code == (FX_Z63_MEDIA_SUSPENDED | 1u)) &&
        fx_z63_item51_master(&port->item51))
        atomic_store_explicit(&port->movie_trace.suspended, code, memory_order_relaxed);
    return result;
}

static int media_io_blocked(void) { return fx_z63_port_media_removed(); }
static void media_io_rejected(void) { fx_z63_port_card_io_rejected(); }

uint64_t fx_z63_media_remount_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    return fx_z63_media_stock_remount((const void *)(uintptr_t)a0);
}

FX_WEAK_DECL(int, fx_z63_power_refuses_file, (const char *));

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{
    if (media_io_blocked()) { media_io_rejected(); return -1; }
    if (flags && FX_WEAK_HOOK_PRESENT(fx_z63_power_refuses_file) && fx_z63_power_refuses_file(path)) return -1;
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(z63_port_drive(), path, routed);
    if (!path) return -1;
    return fx_z63_stock_journal_native_open(path, flags, attributes);
}
uint32_t fx_z63_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                     uint32_t *done, void *arg)
{
    if (media_io_blocked()) {
        media_io_rejected();
        if (done) *done = 0u;
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    return fx_z63_stock_journal_native_write(fd, data, bytes, done, arg);
}
uint32_t fx_z63_journal_native_remove(const char *path)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(z63_port_drive(), path, routed);
    if (!path) return FX_Z63_MEDIA_IO_INTERRUPTED;
    return fx_z63_stock_journal_native_remove(path);
}
#if FX_Z63_DEV_DIAG
FX_WEAK_DECL(void, fx_z63_card_io_note, (uint32_t kind, uint32_t bytes, uint32_t ms));
FX_WEAK_DECL(uint64_t, fx_card_boot_clock_ms, (void *));
#endif
uint32_t fx_z63_directory_open(const char *path, int32_t *directory)
{
    if (media_io_blocked()) {
        media_io_rejected();
        if (directory) *directory = -1;
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(z63_port_drive(), path, routed);
    if (!path) return FX_Z63_MEDIA_IO_INTERRUPTED;
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) && FX_WEAK_HOOK_PRESENT(fx_card_boot_clock_ms)) ? fx_card_boot_clock_ms(0) : 0u;
    const uint32_t r = fx_z63_stock_directory_open(path, directory);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) && FX_WEAK_HOOK_PRESENT(fx_card_boot_clock_ms))
        fx_z63_card_io_note(3u, 0u, (uint32_t)(fx_card_boot_clock_ms(0) - t0));
    return r;
#else
    return fx_z63_stock_directory_open(path, directory);
#endif
}
uint32_t fx_z63_directory_next(int32_t directory, void *entry)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) && FX_WEAK_HOOK_PRESENT(fx_card_boot_clock_ms)) ? fx_card_boot_clock_ms(0) : 0u;
    const uint32_t r = fx_z63_stock_directory_next(directory, entry);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) && FX_WEAK_HOOK_PRESENT(fx_card_boot_clock_ms))
        fx_z63_card_io_note(3u, 0u, (uint32_t)(fx_card_boot_clock_ms(0) - t0));
    return r;
#else
    return fx_z63_stock_directory_next(directory, entry);
#endif
}
uint32_t fx_z63_directory_close(int32_t directory)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
#if FX_Z63_DEV_DIAG
    const uint64_t t0 = (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) && FX_WEAK_HOOK_PRESENT(fx_card_boot_clock_ms)) ? fx_card_boot_clock_ms(0) : 0u;
    const uint32_t r = fx_z63_stock_directory_close(directory);
    if (FX_WEAK_HOOK_PRESENT(fx_z63_card_io_note) && FX_WEAK_HOOK_PRESENT(fx_card_boot_clock_ms))
        fx_z63_card_io_note(3u, 0u, (uint32_t)(fx_card_boot_clock_ms(0) - t0));
    return r;
#else
    return fx_z63_stock_directory_close(directory);
#endif
}
uint32_t fx_z63_pixel_card_rename(const char *from, const char *to)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    char routed_from[Z63_PATH_SIZE], routed_to[Z63_PATH_SIZE];
    from = z63_route_path(z63_port_drive(), from, routed_from);
    to = z63_route_path(z63_port_drive(), to, routed_to);
    if (!from || !to) return FX_Z63_MEDIA_IO_INTERRUPTED;
    return fx_z63_stock_pixel_card_rename(from, to);
}
uint32_t fx_z63_card_mkdir(const char *path)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(z63_port_drive(), path, routed);
    if (!path) return FX_Z63_MEDIA_IO_INTERRUPTED;
    return fx_z63_stock_card_mkdir(path);
}
uint32_t fx_z63_card_seek64(int32_t fd, int64_t offset, uint32_t whence, uint64_t *position)
{
    if (media_io_blocked()) {
        media_io_rejected();
        if (position) *position = 0u;
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    return fx_z63_stock_card_seek64(fd, offset, whence, position);
}

void fx_z63_movie_record_started(FxZ63PortState *port)
{
    if (!port || !fx_z63_item51_master(&port->item51)) return;
    fx_z63_note_activity(port, FX_Z63_ACT_REC_START);
    FxZ63MovieTrace *trace = &port->movie_trace;
    clear_commands(trace);
    atomic_store_explicit(&trace->suspended, 0u, memory_order_relaxed);
    atomic_fetch_add_explicit(&trace->session_epoch, 1u, memory_order_acq_rel);
}

void fx_z63_movie_record_stopped(FxZ63PortState *port)
{
    if (!port) return;
    fx_z63_note_activity(port, FX_Z63_ACT_REC_STOP);
    FxZ63MovieTrace *trace = &port->movie_trace;
    clear_commands(trace);
    atomic_fetch_add_explicit(&trace->session_epoch, 1u, memory_order_acq_rel);
    movie_handles_clear(trace);
    if (bridge_take()) {
        atomic_store_explicit(&g_thermal_armed, 0u, memory_order_release);
        atomic_store_explicit(&g_watermark_limit, 0u, memory_order_release);
        mirror_config(port);
        bridge_give();
    }
}

uint64_t fx_z63_thermal_sample_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint64_t result = fx_z63_thermal_stock_sample(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (port && fx_z63_item51_master(&port->item51) && a0 && (result & 1u)) {
        const int16_t *out = (const int16_t *)(uintptr_t)a0;
        for (uint32_t i = 0u; i < 4u; ++i)
            atomic_store_explicit(&g_temp[i], out[i], memory_order_relaxed);
        (void)atomic_fetch_add_explicit(&g_temp_sequence, 1u, memory_order_release);
    }
    return result;
}

uint64_t fx_z63_thermal_event_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint64_t result = fx_z63_thermal_stock_event(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (port && fx_z63_item51_master(&port->item51) && result != 0u) {
        (void)atomic_fetch_add_explicit(&g_thermal_event_sequence, 1u,
                                        memory_order_release);
        if (atomic_load_explicit(&g_thermal_armed, memory_order_acquire) &&
            fx_z63_item51_thermal_policy(port) == FX_Z63_THERMAL_POLICY_SAFE_STOP &&
            atomic_load_explicit(&g_thermal_state, memory_order_acquire) >=
                (uint32_t)FX_Z63_THERMAL_CRITICAL &&
            !atomic_load_explicit(&port->movie_trace.thermal_stop_started,
                                  memory_order_acquire)) {
            atomic_store_explicit(&port->movie_trace.thermal_stop_pending, 1u,
                                  memory_order_release);
        }
    }
    return result;
}

static void fill_status(FxZ63PortState *port, FxZ63MovieTraceStatus *out)
{
    memset(out, 0, sizeof(*out));
    FxZ63MovieTrace *trace = &port->movie_trace;
    out->revision = atomic_load_explicit(&g_revision, memory_order_acquire);
    out->writable = atomic_load_explicit(&port->app_ready, memory_order_acquire) &&
        fx_z63_item51_master(&port->item51) &&
        feature_allowed(port) ? 1u : 0u;
    out->recording = movie_recording_context() ? 1u : 0u;
    out->movie_state = movie_state();
    out->recording_epoch = atomic_load_explicit(&trace->session_epoch, memory_order_acquire);
    out->writes = atomic_load_explicit(&trace->writes, memory_order_relaxed);
    out->bytes_lo = atomic_load_explicit(&trace->bytes_lo, memory_order_relaxed);
    out->errors = atomic_load_explicit(&trace->errors, memory_order_relaxed);
    out->last_result = atomic_load_explicit(&trace->last_result, memory_order_relaxed);
    out->write_while_recording =
        atomic_load_explicit(&trace->write_while_recording, memory_order_relaxed);
    out->first_write_movie_state =
        atomic_load_explicit(&trace->first_write_movie_state, memory_order_relaxed);
    out->handle_count = atomic_load_explicit(&trace->handle_count, memory_order_acquire);
    out->handle_drops = atomic_load_explicit(&trace->handle_drops, memory_order_relaxed);
    out->suspended = atomic_load_explicit(&trace->suspended, memory_order_relaxed);
    out->tick = atomic_load_explicit(&trace->tick, memory_order_relaxed);
    out->file_type = rec_file_type();
    out->rec_size = rec_size();
    out->tier = atomic_load_explicit(&port->item51.nraw_tier, memory_order_acquire);
    if (out->file_type == FX_Z63_REC_PRORES_FILE_TYPE)
        out->tier = port->prores_grade & 3u;
    out->thermal_policy = fx_z63_item51_thermal_policy(port);
    for (uint32_t i = 0u; i < 4u; ++i)
        out->temp[i] = atomic_load_explicit(&g_temp[i], memory_order_relaxed);
    out->temp_sequence = atomic_load_explicit(&g_temp_sequence, memory_order_acquire);
    out->thermal_event_sequence =
        atomic_load_explicit(&g_thermal_event_sequence, memory_order_acquire);
    out->track_mask = atomic_load_explicit(&g_track_mask, memory_order_acquire);
    out->thermal_armed = atomic_load_explicit(&g_thermal_armed, memory_order_acquire);
    out->thermal_profile = atomic_load_explicit(&g_thermal_profile, memory_order_acquire);
    out->thermal_state = atomic_load_explicit(&g_thermal_state, memory_order_acquire);
    out->thermal_samples = atomic_load_explicit(&g_thermal_samples, memory_order_acquire);
    out->thermal_alarms = atomic_load_explicit(&g_thermal_alarms, memory_order_acquire);
    out->thermal_peak_c = atomic_load_explicit(&g_thermal_peak, memory_order_acquire);
    out->thermal_last_c = atomic_load_explicit(&g_thermal_last, memory_order_acquire);
    out->flush_requested =
        atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire);
    out->flush_claimed =
        atomic_load_explicit(&trace->thermal_flush_claimed, memory_order_acquire);
    out->flush_done = atomic_load_explicit(&trace->thermal_flush_done, memory_order_acquire);
    out->flush_tick = atomic_load_explicit(&trace->thermal_flush_tick, memory_order_acquire);
    out->flush_result = atomic_load_explicit(&trace->thermal_flush_result, memory_order_acquire);
    out->stop_pending =
        atomic_load_explicit(&trace->thermal_stop_pending, memory_order_acquire);
    out->stop_started =
        atomic_load_explicit(&trace->thermal_stop_started, memory_order_acquire);
    out->stop_result = atomic_load_explicit(&trace->thermal_stop_result, memory_order_acquire);
    out->watermark_limit = atomic_load_explicit(&g_watermark_limit, memory_order_acquire);
    out->watermark_alarm = atomic_load_explicit(&g_watermark_alarm, memory_order_acquire);
}

static int set_valid(const FxZ63MovieTraceSet *set)
{
    return set && set->track_mask <= 0x1fu && set->thermal_armed <= 1u &&
        set->thermal_profile <= FX_Z63_THERMAL_PROFILE_OPEN_GATE &&
        set->thermal_state <= FX_Z63_THERMAL_CRITICAL;
}

FxResult fx_z63_movie_trace_resource(uint32_t op, FxPlatformOwner *owner,
                                     uint64_t token, uint64_t *cookie,
                                     const FxServiceRequest *request,
                                     FxServiceReply *reply)
{
    if (!owner || !token || !cookie) return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH) {
        if (*cookie) return FX_BUSY;
        if (!bridge_take()) return FX_BUSY;
        FxResult result = FX_OK;
        if (!(owner->capabilities & FX_SDK_BINDING)) result = FX_CAPABILITY;
        else if (atomic_load_explicit(&g_bound, memory_order_acquire)) result = FX_BUSY;
        else {
            atomic_store_explicit(&g_owner, owner->owner, memory_order_relaxed);
            atomic_store_explicit(&g_generation, owner->generation, memory_order_relaxed);
            atomic_store_explicit(&g_lease, token, memory_order_relaxed);
            atomic_store_explicit(&g_revision, 1u, memory_order_release);
            atomic_store_explicit(&g_track_mask, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_armed, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_profile, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_state, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_samples, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_alarms, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_peak, INT32_MIN, memory_order_relaxed);
            atomic_store_explicit(&g_thermal_last, INT32_MIN, memory_order_relaxed);
            atomic_store_explicit(&g_watermark_limit, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_watermark_alarm, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_bound, 1u, memory_order_release);
            FxZ63PortState *port = fx_z63_port_state();
            if (port) {
                clear_commands(&port->movie_trace);
                mirror_config(port);
            }
            *cookie = token;
        }
        bridge_give();
        return result;
    }
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) {
        if (!bridge_take()) return FX_BUSY;
        if (*cookie == token || op == FX_RESOURCE_PANIC) {
            atomic_store_explicit(&g_track_mask, 0u, memory_order_release);
            atomic_store_explicit(&g_thermal_armed, 0u, memory_order_release);
            atomic_store_explicit(&g_watermark_limit, 0u, memory_order_release);
            atomic_store_explicit(&g_bound, 0u, memory_order_release);
            atomic_store_explicit(&g_owner, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_generation, 0u, memory_order_relaxed);
            atomic_store_explicit(&g_lease, 0u, memory_order_relaxed);
            *cookie = 0u;
            FxZ63PortState *port = fx_z63_port_state();
            if (port) {
                clear_commands(&port->movie_trace);
                mirror_config(port);
            }
        }
        bridge_give();
        return FX_OK;
    }
    if (op != FX_RESOURCE_CALL || !request || !reply) return FX_ARGUMENT;
    if (!owner_ok(owner, token) || *cookie != token) return FX_STALE;
    FxZ63PortState *port = fx_z63_port_state();
    if (!port) return FX_INTERRUPTED;
    if (!bridge_take()) return FX_BUSY;
    FxResult result = FX_OK;
    uint32_t command = (uint32_t)request->arg[2];
    if (command == FX_Z63_MOVIE_TRACE_STATUS) {
        if (request->bytes) result = FX_ARGUMENT;
        else {
            FxZ63MovieTraceStatus status;
            fill_status(port, &status);
            memcpy(reply->data, &status, sizeof(status));
            reply->bytes = (uint32_t)sizeof(status);
        }
    } else if (command == FX_Z63_MOVIE_TRACE_SET) {
        if (request->bytes != sizeof(FxZ63MovieTraceSet)) result = FX_ARGUMENT;
        else {
            FxZ63MovieTraceSet set;
            memcpy(&set, request->data, sizeof(set));
            uint32_t revision = atomic_load_explicit(&g_revision, memory_order_acquire);
            if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
                !fx_z63_item51_master(&port->item51) ||
                !feature_allowed(port))
                result = FX_INTERRUPTED;
            else if (set.revision != revision) result = FX_STALE;
            else if (!set_valid(&set)) result = FX_ARGUMENT;
            else {
                atomic_store_explicit(&g_track_mask, set.track_mask, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_armed, set.thermal_armed, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_profile, set.thermal_profile, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_state, set.thermal_state, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_samples, set.thermal_samples, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_alarms, set.thermal_alarms, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_peak, set.thermal_peak_c, memory_order_relaxed);
                atomic_store_explicit(&g_thermal_last, set.thermal_last_c, memory_order_relaxed);
                atomic_store_explicit(&g_watermark_limit, set.watermark_limit, memory_order_relaxed);
                atomic_store_explicit(&g_watermark_alarm, set.watermark_alarm, memory_order_relaxed);
                mirror_config(port);
                atomic_store_explicit(&g_revision, revision + 1u, memory_order_release);
            }
        }
    } else if (command == FX_Z63_MOVIE_TRACE_COMMAND) {
        FxZ63MovieTraceCommand cmd;
        if (request->bytes != sizeof(cmd)) result = FX_ARGUMENT;
        else {
            memcpy(&cmd, request->data, sizeof(cmd));
            if (cmd.flush_request > 1u || cmd.stop_request > 2u || cmd.reserved || cmd.reserved2)
                result = FX_ARGUMENT;
            else if (!atomic_load_explicit(&port->app_ready, memory_order_acquire) ||
                     !fx_z63_item51_master(&port->item51) ||
                     !feature_allowed(port))
                result = FX_INTERRUPTED;
            else {
                FxZ63MovieTrace *trace = &port->movie_trace;
                if (cmd.flush_request &&
                    !atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire)) {
                    atomic_store_explicit(&trace->thermal_flush_tick,
                        atomic_load_explicit(&trace->tick, memory_order_relaxed),
                        memory_order_relaxed);
                    atomic_store_explicit(&trace->thermal_flush_requested, 1u,
                                          memory_order_release);
                }
                if (cmd.stop_request) {
                    atomic_store_explicit(&trace->thermal_stop_pending, 1u,
                                          memory_order_release);
                    if (cmd.stop_request == 2u)
                        atomic_store_explicit(&trace->thermal_watchdog_fired, 1u,
                                              memory_order_release);
                }
            }
        }
    } else if (command == FX_Z63_MOVIE_TRACE_CLEAR) {
        if (request->bytes) result = FX_ARGUMENT;
        else {
            uint32_t revision = atomic_load_explicit(&g_revision, memory_order_acquire);
            atomic_store_explicit(&g_track_mask, 0u, memory_order_release);
            atomic_store_explicit(&g_thermal_armed, 0u, memory_order_release);
            atomic_store_explicit(&g_watermark_limit, 0u, memory_order_release);
            clear_commands(&port->movie_trace);
            mirror_config(port);
            atomic_store_explicit(&g_revision, revision + 1u, memory_order_release);
        }
    } else {
        result = FX_ARGUMENT;
    }
    bridge_give();
    return result;
}
