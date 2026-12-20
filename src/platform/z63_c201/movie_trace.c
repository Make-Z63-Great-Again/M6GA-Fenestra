#include "movie_trace.h"
#include "port_drive.h"
#ifdef FX_Z63_EMBEDDED
#include "card_boot_profile.h"
#endif
#include "item51.h"
#include "port.h"
#include "prores.h"
#include "record_session.h"
#include "gyro_sidecar.h"
#include <stdatomic.h>

#define FX_Z63_MOVIE_STATE_ADDRESS UINT64_C(0xa03d857e0)
/* Stock REC_FILE_TYPE / REC_SIZE words the record session already reads. */
#define FX_Z63_REC_FILE_TYPE_ADDRESS UINT64_C(0xa03f0eee0)
#define FX_Z63_REC_SIZE_ADDRESS UINT64_C(0xa03f0efc4)

/* The settings worker calls fx_z63_movie_trace_tick every 33 ms, so the
 * watermark clock runs at a conservative 30 ticks per second. */
#define WM_TICKS_PER_SECOND 30u
#define WM_WINDOW_TICKS 30u
#define WM_SUSTAIN_WINDOWS 5u

#define REC_H265_FILE_TYPE 2u
#define REC_PRORES_FILE_TYPE 4u
#define REC_UHD_SIZE 2u
#define FX_Z63_STOCK_HANDLE_SENTINEL UINT32_C(0x7fff0000)
#define FX_Z63_EXFAT_MAX_HANDLE 29u
#define FX_Z63_MEDIA_IO_INTERRUPTED UINT32_C(0x80000001)
#define FX_Z63_MEDIA_REMOUNT_REJECTED UINT32_C(0x80001003)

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
#else
extern uint32_t fx_test_z63_media_error;
static uint32_t media_error_latch(void) { return fx_test_z63_media_error; }
#endif

#if defined(__aarch64__)
extern uint64_t fx_z63_movie_stock_write(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
static uint32_t movie_state(void) {
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_MOVIE_STATE_ADDRESS;
}
extern uint64_t fx_z63_media_stock_xlate(uint64_t, uint64_t, uint64_t, uint64_t,
                                         uint64_t, uint64_t, uint64_t, uint64_t);
static uint32_t rec_file_type(void) {
    return *(const volatile uint32_t *)(uintptr_t)FX_Z63_REC_FILE_TYPE_ADDRESS;
}
static uint32_t rec_size(void) {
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
    /* exFAT 0x40905A1C accepts volume 0/1 and handle index 0..29. */
    return handle != FX_Z63_STOCK_HANDLE_SENTINEL &&
           (handle >> 16) <= 1u && (handle & UINT32_C(0xffff)) <= FX_Z63_EXFAT_MAX_HANDLE;
}

static void movie_handle_lock(FxZ63MovieTrace *trace)
{
    uint32_t expected;
    do {
        expected = 0u;
        if (atomic_compare_exchange_weak_explicit(&trace->handle_lock, &expected, 1u,
                                                  memory_order_acquire,
                                                  memory_order_relaxed))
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
    if (!slot)
        return;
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

static int movie_path_extension(uint64_t path)
{
    if (!path)
        return 0;
    const char *name = (const char *)(uintptr_t)path;
    uint32_t length = 0u;
    while (length < 260u && name[length] != '\0')
        ++length;
    if (length < 4u || length >= 260u)
        return 0;
    const char *ext = name + length - 4u;
    return (ascii_case_equal(ext[0], '.') &&
            ((ascii_case_equal(ext[1], 'm') && ascii_case_equal(ext[2], 'o') &&
              ascii_case_equal(ext[3], 'v')) ||
             (ascii_case_equal(ext[1], 'n') && ascii_case_equal(ext[2], 'e') &&
              ascii_case_equal(ext[3], 'v'))));
}

static int movie_recording_context(void)
{
    if (movie_state() != 0u)
        return 1;
    FxZ63RecordSession *session = fx_z63_record_session_state();
    return session &&
           atomic_load_explicit(&session->phase, memory_order_acquire) != FX_Z63_RECORD_IDLE;
}

uint64_t fx_z63_movie_open_gate(uint64_t path, uint64_t flags, uint64_t mode,
                                uint64_t create_flag)
{
    if (fx_z63_port_media_removed()) {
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
    if (port && ((uint32_t)result & UINT32_C(0x80000000)) == 0u &&
        fx_z63_item51_master(&port->item51) && movie_path_extension(path) &&
        valid_file_handle(handle)) {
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
    if (fx_z63_port_media_removed()) {
        fx_z63_port_card_io_rejected();
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    FxZ63PortState *port = fx_z63_port_state();
    uint32_t handle = (uint32_t)handle64;
    if (port) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        int tracked;
        movie_handle_lock(trace);
        tracked = movie_handle_find_locked(trace, handle) != 0;
        movie_handle_unlock(trace);
        if (tracked && fx_z63_item51_master(&port->item51) &&
            fx_z63_item51_thermal_policy(port) == FX_Z63_THERMAL_POLICY_SAFE_STOP &&
            trace->thermal.armed &&
            (atomic_load_explicit(&trace->thermal_stop_pending, memory_order_acquire) ||
             atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire) ||
             atomic_load_explicit(&trace->thermal_stop_started, memory_order_acquire))) {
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

/* Route gate for the card-slot task's file-write arm (site 0x402E2704, the one
 * BL 0x402E6474 every recorded byte goes through, movie stream included). The
 * gate never touches the arguments: it counts, calls the stock write and
 * returns the stock result. With the Fenestra master switch Off it only calls
 * the stock write. The counters start zeroed with the rest of the port state. */
uint64_t fx_z63_movie_write_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    if (fx_z63_port_media_removed()) {
        fx_z63_port_card_io_rejected();
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    FxZ63PortState *port = fx_z63_port_state();
    uint64_t result = fx_z63_movie_stock_write(a0, a1, a2, a3, a4, a5, a6, a7);
    if (port && fx_z63_item51_master(&port->item51)) {
        FxZ63MovieTrace *trace = &port->movie_trace;
        uint32_t recording = movie_state() != 0u;
        if (trace->watermark.limit_Bps)
            fx_z63_write_watermark_sample(&trace->watermark,
                                          atomic_load_explicit(&trace->tick, memory_order_relaxed),
                                          (uint32_t)a2, (uint32_t)result & 0x80000000u);
        if (atomic_fetch_add_explicit(&trace->writes, 1u, memory_order_relaxed) == 0u)
            atomic_store_explicit(&trace->first_write_movie_state, recording, memory_order_relaxed);
        atomic_fetch_add_explicit(&trace->bytes_lo, (uint32_t)a2, memory_order_relaxed);
        if (recording)
            atomic_fetch_add_explicit(&trace->write_while_recording, 1u, memory_order_relaxed);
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
        /* File-service task context: the stock write returned and released
         * 0xA02FB6080, so flushing tracked movie handles here cannot reenter
         * the exFAT slot lock. */
        if (fx_z63_item51_thermal_policy(port) == FX_Z63_THERMAL_POLICY_SAFE_STOP &&
            trace->thermal.armed &&
            atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire) &&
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
                    if (!still_open)
                        continue;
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

static void thermal_safe_stop_step(FxZ63PortState *port)
{
    FxZ63MovieTrace *trace = &port->movie_trace;
    if (fx_z63_item51_thermal_policy(port) != FX_Z63_THERMAL_POLICY_SAFE_STOP ||
        !trace->thermal.armed || trace->thermal.state != FX_Z63_THERMAL_CRITICAL)
        return;
    if (fx_z63_port_media_removed()) {
        uint32_t expected = 0u;
        if (atomic_compare_exchange_strong_explicit(&trace->thermal_stop_started, &expected, 1u,
                                                    memory_order_acq_rel, memory_order_relaxed)) {
            media_io_rejected();
            atomic_store_explicit(&trace->thermal_stop_result, FX_Z63_MEDIA_IO_INTERRUPTED,
                                  memory_order_release);
        }
        return;
    }
    if (atomic_load_explicit(&trace->thermal_stop_started, memory_order_acquire))
        return;
    if (atomic_load_explicit(&trace->thermal_stop_pending, memory_order_acquire)) {
        if (!atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire)) {
            atomic_store_explicit(&trace->thermal_flush_tick,
                                  atomic_load_explicit(&trace->tick, memory_order_relaxed),
                                  memory_order_relaxed);
            atomic_store_explicit(&trace->thermal_flush_requested, 1u, memory_order_release);
        }
        atomic_store_explicit(&trace->thermal_stop_pending, 0u, memory_order_release);
    }
    if (!atomic_load_explicit(&trace->thermal_flush_requested, memory_order_acquire))
        return;
    if (!atomic_load_explicit(&trace->thermal_flush_done, memory_order_acquire)) {
        if (atomic_load_explicit(&trace->handle_count, memory_order_acquire) != 0u) {
            uint32_t started = atomic_load_explicit(&trace->thermal_flush_tick,
                                                    memory_order_acquire);
            uint32_t elapsed = atomic_load_explicit(&trace->tick, memory_order_relaxed) - started;
            if (elapsed < FX_Z63_THERMAL_FLUSH_WATCHDOG_TICKS)
                return;
            if (!atomic_load_explicit(&trace->thermal_flush_done, memory_order_acquire)) {
                if (atomic_load_explicit(&trace->handle_count, memory_order_acquire) != 0u)
                    atomic_store_explicit(&trace->thermal_watchdog_fired, 1u,
                                          memory_order_release);
                else
                    atomic_store_explicit(&trace->thermal_flush_done, 1u, memory_order_release);
            }
        } else {
            atomic_store_explicit(&trace->thermal_flush_done, 1u, memory_order_release);
        }
    }
    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(&trace->thermal_stop_started, &expected, 1u,
                                                 memory_order_acq_rel,
                                                 memory_order_relaxed))
        return;
    uint32_t stop_result = (uint32_t)fx_z63_movie_stock_stop();
    atomic_store_explicit(&trace->thermal_stop_result, stop_result, memory_order_release);
}

void fx_z63_movie_trace_tick(FxZ63PortState *port)
{
    if (!port) return;
    uint32_t tick = atomic_fetch_add_explicit(&port->movie_trace.tick, 1u, memory_order_relaxed) + 1u;
    if (port->movie_trace.watermark.limit_Bps)
        fx_z63_write_watermark_poll(&port->movie_trace.watermark, tick);
    thermal_safe_stop_step(port);
}

/* Preserve the stock translation result. A CardRemove event is the primary
 * media latch, while the stock error word supplies a fallback when that event
 * reaches this hook first. The movie trace keeps the slot result advisory. */
uint64_t fx_z63_media_suspend_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    if (fx_z63_port_media_removed()) {
        fx_z63_port_card_io_rejected();
        return FX_Z63_MEDIA_SUSPENDED;
    }
    FxZ63PortState *port = fx_z63_port_state();
    uint64_t result = fx_z63_media_stock_xlate(a0, a1, a2, a3, a4, a5, a6, a7);
    uint32_t code = (uint32_t)result;
    const uint32_t error = media_error_latch();
    if (media_status(error)) {
        if (!port) {
            fx_z63_port_media_latch(0, error);
        } else {
            const uint32_t previous = atomic_exchange_explicit(&port->media_error_observed, error,
                                                                memory_order_acq_rel);
            if (!media_status(previous)) fx_z63_port_media_latch(port, error);
        }
    }
    if (port && (code == FX_Z63_MEDIA_SUSPENDED || code == (FX_Z63_MEDIA_SUSPENDED | 1u)) &&
        fx_z63_item51_master(&port->item51))
        atomic_store_explicit(&port->movie_trace.suspended, code, memory_order_relaxed);
    return result;
}

static int media_io_blocked(void) {
    return fx_z63_port_media_removed();
}

static void media_io_rejected(void) {
    fx_z63_port_card_io_rejected();
}

uint64_t fx_z63_media_remount_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    if (media_io_blocked()) {
        media_io_rejected();
        return FX_Z63_MEDIA_REMOUNT_REJECTED;
    }
    uint32_t result = fx_z63_media_stock_remount((const void *)(uintptr_t)a0);
    return result;
}

#ifdef FX_Z63_EMBEDDED
/* Only this Port links with --wrap. BOOT and the loader retain their own
 * read adapter. Keep the same read-only mode and media guard. */
int32_t __wrap_fx_card_boot_open(void *context, const char *path, uint32_t mode)
{
    (void)context;
    if (media_io_blocked()) { media_io_rejected(); return -1; }
    if (mode != FX_TEXT_READ || !path || path[0] != 'A' || path[1] != ':') return -1;
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(z63_port_drive(), path, routed);
    if (!path) return -1;
    return ((int32_t (*)(const char *, uint32_t, uint32_t))(uintptr_t)FX_BOOT_OPEN)(path, 0u, 0u);
}
#endif

int32_t fx_z63_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{
    if (media_io_blocked()) { media_io_rejected(); return -1; }
    const char drive = z63_port_drive();
    char routed_path[Z63_PATH_SIZE];
    path = z63_route_path(drive, path, routed_path);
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
    const char drive = z63_port_drive();
    char routed_path[Z63_PATH_SIZE];
    path = z63_route_path(drive, path, routed_path);
    if (!path) return FX_Z63_MEDIA_IO_INTERRUPTED;
    return fx_z63_stock_journal_native_remove(path);
}

uint32_t fx_z63_directory_open(const char *path, int32_t *directory)
{
    if (media_io_blocked()) {
        media_io_rejected();
        if (directory) *directory = -1;
        return FX_Z63_MEDIA_IO_INTERRUPTED;
    }
    const char drive = z63_port_drive();
    char routed_path[Z63_PATH_SIZE];
    path = z63_route_path(drive, path, routed_path);
    if (!path) return FX_Z63_MEDIA_IO_INTERRUPTED;
    return fx_z63_stock_directory_open(path, directory);
}

uint32_t fx_z63_directory_next(int32_t directory, void *entry)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    return fx_z63_stock_directory_next(directory, entry);
}

uint32_t fx_z63_directory_close(int32_t directory)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    return fx_z63_stock_directory_close(directory);
}

uint32_t fx_z63_pixel_card_rename(const char *from, const char *to)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    const char drive = z63_port_drive();
    char routed_from[Z63_PATH_SIZE];
    from = z63_route_path(drive, from, routed_from);
    char routed_to[Z63_PATH_SIZE];
    to = z63_route_path(drive, to, routed_to);
    if (!from || !to) return FX_Z63_MEDIA_IO_INTERRUPTED;
    return fx_z63_stock_pixel_card_rename(from, to);
}

uint32_t fx_z63_card_mkdir(const char *path)
{
    if (media_io_blocked()) { media_io_rejected(); return FX_Z63_MEDIA_IO_INTERRUPTED; }
    const char drive = z63_port_drive();
    char routed_path[Z63_PATH_SIZE];
    path = z63_route_path(drive, path, routed_path);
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

uint32_t fx_z63_movie_watermark_limit(uint32_t file_type, uint32_t size, uint32_t tier)
{
    /* Initial tiers. N-RAW rides the H.265-sized record buffers through the
     * tier hook, so its limit keys on the H.265 file type and the selected
     * tier; ProRes keys on its own file type and grade. Sizes other than UHD
     * have no calibrated tier yet, so they run without a watermark. */
    if (size != REC_UHD_SIZE) return 0u;
    if (file_type == REC_H265_FILE_TYPE)
        return tier <= FX_Z63_NRAW_FINE ? FX_Z63_WM_NRAW_4K : FX_Z63_WM_NRAW_6K;
    if (file_type == REC_PRORES_FILE_TYPE) {
        switch (tier) {
        case FX_Z63_PRO_RES_HQ: return FX_Z63_WM_PRORES_HQ;
        case FX_Z63_PRO_RES_422: return FX_Z63_WM_PRORES_422;
        case FX_Z63_PRO_RES_LT: return FX_Z63_WM_PRORES_LT;
        case FX_Z63_PRO_RES_PROXY: return FX_Z63_WM_PRORES_PROXY;
        default: return 0u;
        }
    }
    return 0u;
}

void fx_z63_movie_record_started(FxZ63PortState *port)
{
    if (!port || !fx_z63_item51_master(&port->item51)) return;
    FxZ63MovieTrace *trace = &port->movie_trace;
    atomic_store_explicit(&trace->thermal_stop_pending, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_stop_started, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_flush_requested, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_flush_claimed, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_flush_done, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_flush_tick, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_watchdog_fired, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_file_handle, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_flush_result, 0u, memory_order_relaxed);
    atomic_store_explicit(&trace->thermal_stop_result, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.suspended, 0u, memory_order_relaxed);
    atomic_fetch_add_explicit(&trace->session_epoch, 1u, memory_order_acq_rel);
    uint32_t type = rec_file_type();
    uint32_t tier = atomic_load_explicit(&port->item51.nraw_tier, memory_order_acquire);
    if (type == REC_PRORES_FILE_TYPE) tier = port->prores_grade & 3u;
    (void)fx_z63_movie_watermark_arm(port, fx_z63_movie_watermark_limit(type, rec_size(), tier));
    uint32_t profile = FX_Z63_THERMAL_PROFILE_NRAW;
    if (type == REC_PRORES_FILE_TYPE)
        profile = tier == FX_Z63_PRO_RES_HQ ? FX_Z63_THERMAL_PROFILE_PRORES_HQ
                                            : FX_Z63_THERMAL_PROFILE_PRORES_422;
    if (fx_z63_item51_thermal_policy(port) != FX_Z63_THERMAL_POLICY_STOCK)
        (void)fx_z63_movie_thermal_arm(port, profile);
    else if (trace->thermal.armed)
        fx_z63_thermal_guard_disarm(&trace->thermal);
}

void fx_z63_movie_record_stopped(FxZ63PortState *port)
{
    if (!port) return;
    if (port->movie_trace.thermal.armed)
        fx_z63_thermal_guard_disarm(&port->movie_trace.thermal);
    atomic_store_explicit(&port->movie_trace.thermal_stop_pending, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.thermal_stop_started, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.thermal_flush_requested, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.thermal_flush_claimed, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.thermal_flush_done, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.thermal_flush_tick, 0u, memory_order_relaxed);
    atomic_store_explicit(&port->movie_trace.thermal_watchdog_fired, 0u, memory_order_relaxed);
    atomic_fetch_add_explicit(&port->movie_trace.session_epoch, 1u, memory_order_acq_rel);
    movie_handles_clear(&port->movie_trace);
    /* Keep the last recording's alarm readable; only disarm an armed core. */
    if (!port->movie_trace.watermark.limit_Bps) return;
    (void)fx_z63_movie_watermark_arm(port, 0u);
}

int fx_z63_movie_thermal_arm(FxZ63PortState *port, uint32_t profile)
{
    if (!port || !fx_z63_item51_master(&port->item51)) return 0;
    if (profile >= FX_Z63_THERMAL_PROFILE_COUNT) return 0;
    fx_z63_thermal_guard_arm(&port->movie_trace.thermal, profile);
    return 1;
}

uint64_t fx_z63_thermal_sample_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint64_t result = fx_z63_thermal_stock_sample(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (port && a0 && (result & 1u) && port->movie_trace.thermal.armed &&
        fx_z63_item51_master(&port->item51)) {
        /* Stock 0x4041237C writes SZ/MAIN/WiFi/CFX to out[0..3]. */
        const int16_t *out = (const int16_t *)(uintptr_t)a0;
        FxZ63ThermalSample sample = { out[0], out[1], out[2], out[3] };
        uint32_t verdict = fx_z63_thermal_guard_sample(&port->movie_trace.thermal, sample);
        if (verdict == FX_Z63_THERMAL_CRITICAL &&
            fx_z63_item51_thermal_policy(port) == FX_Z63_THERMAL_POLICY_SAFE_STOP &&
            !atomic_load_explicit(&port->movie_trace.thermal_stop_started, memory_order_acquire))
            atomic_store_explicit(&port->movie_trace.thermal_stop_pending, 1u,
                                  memory_order_release);
    }
    return result;
}

uint64_t fx_z63_thermal_event_gate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                   uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    uint64_t result = fx_z63_thermal_stock_event(a0, a1, a2, a3, a4, a5, a6, a7);
    FxZ63PortState *port = fx_z63_port_state();
    if (port && result != 0u && port->movie_trace.thermal.armed &&
        port->movie_trace.thermal.state == FX_Z63_THERMAL_CRITICAL &&
        fx_z63_item51_thermal_policy(port) == FX_Z63_THERMAL_POLICY_SAFE_STOP &&
        !atomic_load_explicit(&port->movie_trace.thermal_stop_started, memory_order_acquire))
        atomic_store_explicit(&port->movie_trace.thermal_stop_pending, 1u,
                              memory_order_release);
    return result;
}

int fx_z63_movie_watermark_arm(FxZ63PortState *port, uint32_t limit_Bps)
{
    if (!port) return 0;
    FxZ63WriteWatermark *wm = &port->movie_trace.watermark;
    /* Disarming keeps the sticky alarm so the stop path can still read why
     * the last recording ended. */
    if (!limit_Bps) {
        wm->limit_Bps = 0u;
        return 1;
    }
    wm->window_ticks = WM_WINDOW_TICKS;
    wm->sustain_windows = WM_SUSTAIN_WINDOWS;
    wm->max_errors = 0u;
    wm->ticks_per_second = WM_TICKS_PER_SECOND;
    wm->headroom_pct = 10u;
    wm->limit_Bps = limit_Bps;
    fx_z63_write_watermark_clear_alarm(wm);
    fx_z63_write_watermark_reset(wm,
        atomic_load_explicit(&port->movie_trace.tick, memory_order_relaxed));
    return 1;
}
