#include "../src/platform/z63_c201/movie_trace.h"
#include "../src/platform/z63_c201/port.h"
#include "../src/platform/z63_c201/thermal_guard.h"
#include "../src/platform/z63_c201/write_watermark.h"
#include "../src/platform/z63_c201/prores.h"
#include "../src/platform/z63_c201/nraw.h"
#include <assert.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static FxZ63PortState host_port;
uint32_t fx_test_z63_movie_state;
uint32_t fx_test_z63_rec_file_type, fx_test_z63_rec_size;
uint32_t fx_test_z63_media_error;
static uint64_t stock_calls, stock_arg[5], stock_result;
static uint64_t xlate_calls, xlate_result;
static uint64_t thermal_calls, thermal_result;
static uint64_t event_calls, event_arg0, event_arg1, event_result;
static uint64_t stop_calls, stop_result, stop_seen_flush_calls;
static uint64_t flush_calls, flush_arg, flush_result;
static uint32_t flush_log[64];
static uint32_t flush_log_count;
static uint64_t open_calls, open_result;
static uint64_t remount_calls;
static uint32_t remount_result;
static uint32_t media_io_calls;
static uint64_t open_path_seen, open_flags_seen, open_mode_seen, open_create_seen;
static uint64_t close_calls, close_arg, close_result;
static _Atomic uint32_t stress_mode, stress_open_calls, stress_close_calls;
static _Atomic uint32_t stress_flush_calls, stress_stop_calls, stress_write_calls;
static _Thread_local uint32_t tls_open_handle, tls_use_open_handle;
static _Thread_local uint32_t tls_flush_calls, tls_close_calls;
static _Thread_local uint32_t tls_tick_thread;
static int16_t thermal_out[8];
static const char movie_path[] = "D:/DCIM/100NCZ6/DSC_0001.MOV";
static const char nraw_path[] = "D:/DCIM/100NCZ6/DSC_0002.NEV";
static const char other_path[] = "D:/DCIM/100NCZ6/DSC_0001.THM";

FxZ63PortState *fx_z63_port_state(void) { return &host_port; }
FxZ63RecordSession *fx_z63_record_session_state(void) { return &host_port.record; }

int fx_z63_port_media_removed(void)
{
    return atomic_load_explicit(&host_port.media_removed, memory_order_acquire) != 0u;
}

void fx_z63_port_media_latch(FxZ63PortState *state, uint32_t error)
{
    uint32_t expected = 0u;
    if (atomic_compare_exchange_strong_explicit(&state->media_removed, &expected, 1u,
                                               memory_order_acq_rel, memory_order_acquire)) {
        atomic_fetch_add_explicit(&state->media_epoch, 1u, memory_order_acq_rel);
        atomic_store_explicit(&state->media_first_error, error, memory_order_release);
    }
    atomic_store_explicit(&state->media_error_observed, error, memory_order_release);
    atomic_fetch_or_explicit(&state->settings, FX_Z63_SETTINGS_STOP, memory_order_acq_rel);
}

void fx_z63_port_media_reinsert(FxZ63PortState *state)
{
    if (atomic_exchange_explicit(&state->media_removed, 0u, memory_order_acq_rel))
        atomic_fetch_add_explicit(&state->media_epoch, 1u, memory_order_acq_rel);
    atomic_store_explicit(&state->media_error_observed,
                          atomic_load_explicit(&state->media_first_error, memory_order_acquire),
                          memory_order_release);
}

void fx_z63_port_card_io_rejected(void)
{
    atomic_fetch_add_explicit(&host_port.card_io_rejected, 1u, memory_order_relaxed);
}

uint64_t fx_z63_movie_stock_write(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                 uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a5; (void)a6; (void)a7;
    if (atomic_load_explicit(&stress_mode, memory_order_relaxed)) {
        atomic_fetch_add_explicit(&stress_write_calls, 1u, memory_order_relaxed);
        return 0u;
    }
    ++stock_calls;
    stock_arg[0] = a0; stock_arg[1] = a1; stock_arg[2] = a2; stock_arg[3] = a3; stock_arg[4] = a4;
    return stock_result;
}

static uint64_t write_slot(uint32_t len)
{
    return fx_z63_movie_write_gate(1u, 0xa0001000u, len, 0xa0002000u, 0u, 0u, 0u, 0u);
}

uint64_t fx_z63_media_stock_xlate(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                  uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++xlate_calls;
    assert(a0 == 7u);
    return xlate_result;
}

uint32_t fx_z63_media_stock_remount(const void *context)
{
    (void)context;
    ++remount_calls;
    return remount_result;
}

int32_t fx_z63_stock_journal_native_open(const char *path, uint32_t flags, uint32_t attributes)
{
    (void)path; (void)flags; (void)attributes;
    ++media_io_calls;
    return 7;
}

uint32_t fx_z63_stock_journal_native_write(int32_t fd, const void *data, uint32_t bytes,
                                           uint32_t *done, void *arg)
{
    (void)fd; (void)data; (void)arg;
    ++media_io_calls;
    if (done) *done = bytes;
    return 0u;
}

uint32_t fx_z63_stock_journal_native_remove(const char *path)
{
    (void)path;
    ++media_io_calls;
    return 0u;
}

uint32_t fx_z63_stock_directory_open(const char *path, int32_t *directory)
{
    (void)path;
    ++media_io_calls;
    if (directory) *directory = 9;
    return 0u;
}

uint32_t fx_z63_stock_directory_next(int32_t directory, void *entry)
{
    (void)directory; (void)entry;
    ++media_io_calls;
    return 0u;
}

uint32_t fx_z63_stock_directory_close(int32_t directory)
{
    (void)directory;
    ++media_io_calls;
    return 0u;
}

uint32_t fx_z63_stock_pixel_card_rename(const char *from, const char *to)
{
    (void)from; (void)to;
    ++media_io_calls;
    return 0u;
}

uint32_t fx_z63_stock_card_mkdir(const char *path)
{
    (void)path;
    ++media_io_calls;
    return 0u;
}

uint32_t fx_z63_stock_card_seek64(int32_t fd, int64_t offset, uint32_t whence,
                                  uint64_t *position)
{
    (void)fd; (void)offset; (void)whence;
    ++media_io_calls;
    if (position) *position = 123u;
    return 0u;
}

uint64_t fx_z63_thermal_stock_sample(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                     uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++thermal_calls;
    if (a0) {
        int16_t *out = (int16_t *)(uintptr_t)a0;
        for (uint32_t i = 0; i < 8u; ++i) out[i] = thermal_out[i];
    }
    return thermal_result;
}

uint64_t fx_z63_thermal_stock_event(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                                    uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7)
{
    (void)a2; (void)a3; (void)a4; (void)a5; (void)a6; (void)a7;
    ++event_calls;
    event_arg0 = a0;
    event_arg1 = a1;
    return event_result;
}

uint64_t fx_z63_movie_stock_stop(void)
{
    if (atomic_load_explicit(&stress_mode, memory_order_relaxed)) {
        atomic_fetch_add_explicit(&stress_stop_calls, 1u, memory_order_relaxed);
        return 0u;
    }
    ++stop_calls;
    stop_seen_flush_calls = flush_calls;
    return stop_result;
}

uint32_t fx_z63_movie_stock_flush(uint32_t handle)
{
    /* The settings/timer tick must never call the blocking exFAT slot entry
     * 0x402E6318; flush runs only from the write/close task context. */
    assert(!tls_tick_thread);
    if (atomic_load_explicit(&stress_mode, memory_order_relaxed)) {
        ++tls_flush_calls;
        atomic_fetch_add_explicit(&stress_flush_calls, 1u, memory_order_relaxed);
        return 0u;
    }
    ++flush_calls;
    flush_arg = handle;
    if (flush_log_count < (uint32_t)(sizeof(flush_log) / sizeof(flush_log[0])))
        flush_log[flush_log_count++] = handle;
    return (uint32_t)flush_result;
}

uint64_t fx_z63_movie_stock_open(uint64_t path, uint64_t flags, uint64_t mode,
                                 uint64_t create)
{
    if (atomic_load_explicit(&stress_mode, memory_order_relaxed)) {
        atomic_fetch_add_explicit(&stress_open_calls, 1u, memory_order_relaxed);
        return tls_use_open_handle ? tls_open_handle : open_result;
    }
    ++open_calls;
    open_path_seen = path;
    open_flags_seen = flags;
    open_mode_seen = mode;
    open_create_seen = create;
    return open_result;
}

uint64_t fx_z63_movie_stock_close(uint64_t handle)
{
    if (atomic_load_explicit(&stress_mode, memory_order_relaxed)) {
        assert(tls_flush_calls > tls_close_calls);
        ++tls_close_calls;
        atomic_fetch_add_explicit(&stress_close_calls, 1u, memory_order_relaxed);
        return 0u;
    }
    ++close_calls;
    close_arg = handle;
    return close_result;
}

static uint64_t open_movie_handle(uint32_t handle, int create)
{
    open_result = handle;
    return fx_z63_movie_open_gate((uint64_t)(uintptr_t)movie_path, 0x301u, 0u,
                                  (uint64_t)(unsigned)create);
}

static void timer_tick(void)
{
    tls_tick_thread = 1u;
    fx_z63_movie_trace_tick(&host_port);
    tls_tick_thread = 0u;
}

static void handles_test(void)
{
    memset(&host_port, 0, sizeof(host_port));
    open_calls = close_calls = 0u;
    flush_calls = stop_calls = 0u;
    flush_log_count = 0u;
    open_result = close_result = flush_result = 0u;
    fx_test_z63_movie_state = 1u;
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 2u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_SAFE_STOP) == 1);
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.armed == 1u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_watchdog_fired) == 0u);

    /* Handle 0 is a valid exFAT packed handle (volume 0, index 0). */
    assert(open_movie_handle(0u, 0) == 0u);
    assert(open_path_seen == (uint64_t)(uintptr_t)movie_path);
    assert(open_flags_seen == 0x301u && open_mode_seen == 0u && open_create_seen == 0u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);

    /* Non-movie files (thumbnail/config/audio) and invalid media slots never
     * enter the movie set, even while recording. */
    open_result = 0x00000019u;
    assert(fx_z63_movie_open_gate((uint64_t)(uintptr_t)other_path, 0x301u, 0u, 0u) ==
           0x00000019u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);
    open_result = 0x00020000u;
    assert(fx_z63_movie_open_gate((uint64_t)(uintptr_t)nraw_path, 0x301u, 0u, 0u) ==
           0x00020000u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);
    open_result = 0x0000001eu;
    assert(fx_z63_movie_open_gate((uint64_t)(uintptr_t)nraw_path, 0x301u, 0u, 0u) ==
           0x0000001eu);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);

    /* Master Off ignores even a .MOV open. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    open_result = 0x00000006u;
    assert(open_movie_handle(0x00000006u, 0) == 0x00000006u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);

    /* N-RAW .NEV create on CFexpress volume 1, index 29. */
    open_result = 0x0001001du;
    assert(fx_z63_movie_open_gate((uint64_t)(uintptr_t)nraw_path, 0x301u, 0u, 1u) ==
           0x0001001du);
    assert(open_path_seen == (uint64_t)(uintptr_t)nraw_path && open_create_seen == 1u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 2u);

    /* Fill to capacity; the 17th distinct movie handle is dropped, not
     * overwriting an active entry. */
    for (uint32_t i = 1u; i <= 14u; ++i) {
        open_result = i;
        assert(open_movie_handle(i, 0) == i);
    }
    assert(atomic_load(&host_port.movie_trace.handle_count) ==
           FX_Z63_MOVIE_MAX_HANDLES);
    open_result = 15u;
    assert(open_movie_handle(15u, 0) == 15u);
    assert(atomic_load(&host_port.movie_trace.handle_count) ==
           FX_Z63_MOVIE_MAX_HANDLES);
    assert(atomic_load(&host_port.movie_trace.handle_drops) == 1u);

    /* Safe Stop tick only sets the flush request; it must not call the
     * blocking 0x402E6318 from the timer/settings context. */
    flush_log_count = 0u;
    flush_calls = stop_calls = 0u;
    host_port.movie_trace.thermal.state = FX_Z63_THERMAL_CRITICAL;
    atomic_store_explicit(&host_port.movie_trace.thermal_stop_pending, 1u,
                          memory_order_release);
    timer_tick();
    assert(flush_calls == 0u && stop_calls == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_requested) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_claimed) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_done) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 0u);

    /* The next file-service write flushes every tracked handle in its own
     * context after stock write released 0xA02FB6080. */
    stock_result = 0u;
    (void)write_slot(0x100u);
    assert(flush_calls == FX_Z63_MOVIE_MAX_HANDLES);
    assert(flush_log_count == FX_Z63_MOVIE_MAX_HANDLES);
    assert(stop_calls == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_claimed) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_done) == 1u);
    /* Further writes do not re-flush during the same handoff. */
    (void)write_slot(0x100u);
    assert(flush_calls == FX_Z63_MOVIE_MAX_HANDLES);
    timer_tick();
    assert(flush_calls == FX_Z63_MOVIE_MAX_HANDLES);
    assert(stop_calls == 1u && stop_seen_flush_calls == flush_calls);
    assert(flush_arg == 14u);
    for (uint32_t i = 0u; i < flush_log_count; ++i) {
        uint32_t h = flush_log[i];
        assert(h != 0x00000019u && h != 0x00020000u && h != 0x0000001eu && h != 15u);
        for (uint32_t j = i + 1u; j < flush_log_count; ++j)
            assert(h != flush_log[j]);
    }
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 1u);

    /* Once stop is started, close still flushes the tracked movie handle
     * before stock close can invalidate it. Untracked handles are not
     * flushed. A failed close keeps the handle for a retry. */
    flush_calls = close_calls = 0u;
    close_result = 0u;
    assert(fx_z63_movie_close_gate(0u) == 0u);
    assert(flush_calls == 1u && flush_arg == 0u);
    assert(close_calls == 1u && close_arg == 0u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 15u);
    assert(fx_z63_movie_close_gate(0x00000019u) == 0u);
    assert(flush_calls == 1u && close_calls == 2u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 15u);

    open_result = 16u;
    assert(open_movie_handle(16u, 0) == 16u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 16u);
    close_result = 0x80000001u;
    assert(fx_z63_movie_close_gate(16u) == 0x80000001u);
    assert(flush_calls == 2u && close_calls == 3u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 16u);
    close_result = 0u;
    assert(fx_z63_movie_close_gate(16u) == 0u);
    assert(flush_calls == 3u && close_calls == 4u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 15u);

    /* Ending the recording clears active handles and the next non-recording
     * .MOV open is ignored, regardless of extension. */
    fx_z63_movie_record_stopped(&host_port);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 0u);
    fx_test_z63_movie_state = 0u;
    open_calls = 0u;
    open_result = 3u;
    assert(open_movie_handle(3u, 0) == 3u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 0u);
}

static void thermal_watchdog_tests(void)
{
    memset(&host_port, 0, sizeof(host_port));
    flush_calls = stop_calls = close_calls = 0u;
    stop_result = close_result = 0u;
    fx_test_z63_movie_state = 1u;
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 1u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_SAFE_STOP) == 1);
    fx_z63_movie_record_started(&host_port);
    open_result = 2u;
    assert(open_movie_handle(2u, 0) == 2u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);

    /* Start near the 32-bit tick wrap so the watchdog subtraction must be
     * wrap-safe. A claimed-but-stalled writer never sets flush_done. */
    atomic_store_explicit(&host_port.movie_trace.tick, 0xfffffff0u, memory_order_relaxed);
    host_port.movie_trace.thermal.state = FX_Z63_THERMAL_CRITICAL;
    atomic_store_explicit(&host_port.movie_trace.thermal_stop_pending, 1u,
                          memory_order_release);
    timer_tick();
    assert(atomic_load(&host_port.movie_trace.tick) == 0xfffffff1u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_requested) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_done) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_watchdog_fired) == 0u);
    atomic_store_explicit(&host_port.movie_trace.thermal_flush_claimed, 1u,
                          memory_order_release);
    for (uint32_t i = 1u; i < 75u; ++i)
        timer_tick();
    assert(flush_calls == 0u && stop_calls == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_watchdog_fired) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 0u);
    /* Repeated hot events must not restart the watchdog window. */
    uint32_t flush_start = atomic_load(&host_port.movie_trace.thermal_flush_tick);
    atomic_store_explicit(&host_port.movie_trace.thermal_stop_pending, 1u,
                          memory_order_release);
    timer_tick();
    assert(atomic_load(&host_port.movie_trace.thermal_flush_tick) == flush_start);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 0u);
    for (uint32_t i = 76u; i < FX_Z63_THERMAL_FLUSH_WATCHDOG_TICKS; ++i)
        timer_tick();
    assert(flush_calls == 0u && stop_calls == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_watchdog_fired) == 0u);

    /* At the bound, stop once instead of waiting forever for flush_done.
     * flush_done stays clear to distinguish the degraded fallback. */
    timer_tick();
    assert(flush_calls == 0u && stop_calls == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_watchdog_fired) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_done) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_result) == 0u);

    /* A late close still performs the per-handle flush fallback, and the
     * watchdog cannot issue a second stock stop. */
    assert(fx_z63_movie_close_gate(2u) == 0u);
    assert(flush_calls == 1u && flush_arg == 2u && close_calls == 1u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 0u);
    timer_tick();
    assert(stop_calls == 1u);

    fx_z63_movie_record_stopped(&host_port);
    assert(atomic_load(&host_port.movie_trace.thermal_watchdog_fired) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_tick) == 0u);
}

enum { STRESS_THREADS = 4, STRESS_ITERATIONS = 200 };

static void *stress_worker(void *arg)
{
    uint32_t id = (uint32_t)(uintptr_t)arg;
    for (uint32_t i = 0u; i < STRESS_ITERATIONS; ++i) {
        uint32_t index = id * 4u + (i % 4u);
        uint32_t handle = ((id & 1u) << 16) | index;
        tls_open_handle = handle;
        tls_use_open_handle = 1u;
        assert((uint32_t)fx_z63_movie_open_gate((uint64_t)(uintptr_t)movie_path,
                                                0x301u, 0u, i & 1u) == handle);
        (void)fx_z63_movie_write_gate(handle, 0u, 64u, 0u, 0u, 0u, 0u, 0u);
        assert((uint32_t)fx_z63_movie_close_gate(handle) == 0u);
    }
    tls_use_open_handle = 0u;
    return 0;
}

static void *stress_tick(void *arg)
{
    (void)arg;
    tls_tick_thread = 1u;
    while (1) {
        fx_z63_movie_trace_tick(&host_port);
        if (atomic_load_explicit(&host_port.movie_trace.thermal_stop_started,
                                 memory_order_acquire))
            break;
        sched_yield();
    }
    tls_tick_thread = 0u;
    return 0;
}

static void handle_concurrency_stress(void)
{
    memset(&host_port, 0, sizeof(host_port));
    fx_test_z63_movie_state = 1u;
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 1u; /* uncalibrated size: leave watermark untouched */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_SAFE_STOP) == 1);
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.armed == 1u);
    host_port.movie_trace.thermal.state = FX_Z63_THERMAL_CRITICAL;
    atomic_store_explicit(&host_port.movie_trace.thermal_stop_pending, 1u,
                          memory_order_release);
    atomic_store_explicit(&host_port.movie_trace.thermal_stop_started, 0u,
                          memory_order_release);
    atomic_store_explicit(&stress_open_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&stress_close_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&stress_flush_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&stress_stop_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&stress_write_calls, 0u, memory_order_relaxed);
    atomic_store_explicit(&stress_mode, 1u, memory_order_release);

    pthread_t workers[STRESS_THREADS];
    for (uint32_t i = 0u; i < STRESS_THREADS; ++i)
        assert(pthread_create(&workers[i], 0, stress_worker,
                              (void *)(uintptr_t)i) == 0);
    pthread_t ticker;
    assert(pthread_create(&ticker, 0, stress_tick, 0) == 0);
    for (uint32_t i = 0u; i < STRESS_THREADS; ++i)
        assert(pthread_join(workers[i], 0) == 0);
    assert(pthread_join(ticker, 0) == 0);

    assert(atomic_load(&stress_open_calls) == STRESS_THREADS * STRESS_ITERATIONS);
    assert(atomic_load(&stress_close_calls) == STRESS_THREADS * STRESS_ITERATIONS);
    assert(atomic_load(&stress_write_calls) == STRESS_THREADS * STRESS_ITERATIONS);
    assert(atomic_load(&stress_flush_calls) >= STRESS_THREADS * STRESS_ITERATIONS);
    assert(atomic_load(&stress_stop_calls) == 1u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 0u);
    assert(atomic_load(&host_port.movie_trace.handle_lock) == 0u);
    assert(atomic_load(&host_port.movie_trace.handle_drops) == 0u);
    atomic_store_explicit(&stress_mode, 0u, memory_order_release);
}

static void thermal_sample_values(int16_t sz, int16_t main_c, int16_t wifi, int16_t cfx)
{
    memset(thermal_out, 0, sizeof(thermal_out));
    thermal_out[0] = sz;
    thermal_out[1] = main_c;
    thermal_out[2] = wifi;
    thermal_out[3] = cfx;
}

static void thermal_guard_tests(void)
{
    FxZ63ThermalGuard guard;
    memset(&guard, 0, sizeof(guard));
    int16_t warn = 0, critical = 0;
    /* Initial thresholds: N-RAW base values, other profiles subtract margin. */
    assert(fx_z63_thermal_guard_limits(FX_Z63_THERMAL_PROFILE_NRAW,
                                       FX_Z63_THERMAL_SENSOR_SZ, &warn, &critical) == 1);
    assert(warn == 50 && critical == 58);
    assert(fx_z63_thermal_guard_limits(FX_Z63_THERMAL_PROFILE_NRAW,
                                       FX_Z63_THERMAL_SENSOR_CFX, &warn, &critical) == 1);
    assert(warn == 62 && critical == 70);
    assert(fx_z63_thermal_guard_limits(FX_Z63_THERMAL_PROFILE_PRORES_HQ,
                                       FX_Z63_THERMAL_SENSOR_SZ, &warn, &critical) == 1);
    assert(warn == 48 && critical == 56);
    assert(fx_z63_thermal_guard_limits(FX_Z63_THERMAL_PROFILE_OPEN_GATE,
                                       FX_Z63_THERMAL_SENSOR_CFX, &warn, &critical) == 1);
    assert(warn == 58 && critical == 66);
    assert(fx_z63_thermal_guard_limits(FX_Z63_THERMAL_PROFILE_COUNT, 0u, &warn, &critical) == 0);
    assert(fx_z63_thermal_guard_limits(0u, FX_Z63_THERMAL_SENSOR_COUNT, &warn, &critical) == 0);

    fx_z63_thermal_guard_arm(&guard, FX_Z63_THERMAL_PROFILE_NRAW);
    assert(guard.armed == 1u && guard.profile == FX_Z63_THERMAL_PROFILE_NRAW);
    FxZ63ThermalSample sample = { 40, 40, 40, 50 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_OK);
    assert(guard.samples == 1u && guard.peak_c == 50 && guard.alarms == 0u);
    /* At the warning limit: WARN, not CRITICAL. */
    sample = (FxZ63ThermalSample){ 50, 40, 40, 50 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_WARN);
    assert(guard.alarms == 0u);
    /* At the critical limit: latches and counts one alarm. */
    sample = (FxZ63ThermalSample){ 58, 40, 40, 50 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_CRITICAL);
    assert(guard.alarms == 1u && guard.peak_c == 58);
    /* Still above warn-hysteresis (50-3): remains CRITICAL. */
    sample = (FxZ63ThermalSample){ 55, 45, 50, 60 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_CRITICAL);
    assert(guard.alarms == 1u);
    /* Cooled below every warn-hysteresis: clears. */
    sample = (FxZ63ThermalSample){ 40, 40, 40, 50 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_OK);
    /* Second excursion increments alarms again, arm resets counters. */
    sample = (FxZ63ThermalSample){ 40, 55, 40, 50 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_CRITICAL);
    assert(guard.alarms == 2u);
    fx_z63_thermal_guard_disarm(&guard);
    assert(guard.armed == 0u && guard.state == FX_Z63_THERMAL_CRITICAL);
    /* Disarmed samples are ignored. */
    sample = (FxZ63ThermalSample){ 90, 90, 90, 90 };
    assert(fx_z63_thermal_guard_sample(&guard, sample) == FX_Z63_THERMAL_CRITICAL);
    assert(guard.samples == 6u);
    fx_z63_thermal_guard_arm(&guard, FX_Z63_THERMAL_PROFILE_PRORES_HQ);
    assert(guard.state == FX_Z63_THERMAL_OK && guard.alarms == 0u && guard.samples == 0u);
}

static void thermal_gate_tests(void)
{
    memset(&host_port, 0, sizeof(host_port));
    thermal_sample_values(58, 40, 40, 50);
    thermal_result = 1u;
    thermal_calls = 0u;
    /* Master Off: stock sampler is called unchanged and the guard is not
     * touched even if it was armed. */
    fx_z63_thermal_guard_arm(&host_port.movie_trace.thermal, FX_Z63_THERMAL_PROFILE_NRAW);
    assert(fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 1, 2, 3, 4, 5, 6, 7) == 1u);
    assert(thermal_calls == 1u);
    assert(host_port.movie_trace.thermal.samples == 0u);
    assert(host_port.movie_trace.thermal.state == FX_Z63_THERMAL_OK);

    /* Master On: recording start arms the N-RAW profile; the gate samples. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_WARN_ONLY) == 1);
    assert(fx_z63_item51_thermal_policy(&host_port) == FX_Z63_THERMAL_POLICY_WARN_ONLY);
    fx_test_z63_movie_state = 0u;
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 2u;
    atomic_store_explicit(&host_port.item51.nraw_tier, FX_Z63_NRAW_HIGH, memory_order_release);
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.armed == 1u);
    assert(host_port.movie_trace.thermal.profile == FX_Z63_THERMAL_PROFILE_NRAW);
    assert(fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 1, 2, 3, 4, 5, 6, 7) == 1u);
    assert(host_port.movie_trace.thermal.samples == 1u);
    assert(host_port.movie_trace.thermal.state == FX_Z63_THERMAL_CRITICAL);
    assert(host_port.movie_trace.thermal.alarms == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 0u);
    /* A failed sampler result (bit 0 clear) is not sampled. */
    thermal_result = 0u;
    assert(fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 1, 2, 3, 4, 5, 6, 7) == 0u);
    assert(host_port.movie_trace.thermal.samples == 1u);
    thermal_result = 1u;
    /* Master switched Off mid-recording: gate stops sampling, stock still runs. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    thermal_calls = 0u;
    assert(fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 1, 2, 3, 4, 5, 6, 7) == 1u);
    assert(thermal_calls == 1u && host_port.movie_trace.thermal.samples == 1u);
    assert(fx_z63_movie_thermal_arm(&host_port, FX_Z63_THERMAL_PROFILE_OPEN_GATE) == 0);
    assert(host_port.movie_trace.thermal.profile == FX_Z63_THERMAL_PROFILE_NRAW);
    /* Stop keeps the latched verdict and peak readable. */
    fx_z63_movie_record_stopped(&host_port);
    assert(host_port.movie_trace.thermal.armed == 0u);
    assert(host_port.movie_trace.thermal.state == FX_Z63_THERMAL_CRITICAL);
    assert(host_port.movie_trace.thermal.peak_c == 58);

    /* ProRes profiles map from the grade; Open Gate can be selected explicitly. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    fx_test_z63_rec_file_type = 4u;
    host_port.prores_grade = FX_Z63_PRO_RES_HQ;
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.armed == 1u);
    assert(host_port.movie_trace.thermal.profile == FX_Z63_THERMAL_PROFILE_PRORES_HQ);
    fx_z63_movie_record_stopped(&host_port);
    host_port.prores_grade = FX_Z63_PRO_RES_422;
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.profile == FX_Z63_THERMAL_PROFILE_PRORES_422);
    assert(fx_z63_movie_thermal_arm(&host_port, FX_Z63_THERMAL_PROFILE_OPEN_GATE) == 1);
    assert(host_port.movie_trace.thermal.profile == FX_Z63_THERMAL_PROFILE_OPEN_GATE);
    fx_z63_movie_record_stopped(&host_port);
}

static void thermal_graceful_stop_tests(void)
{
    memset(&host_port, 0, sizeof(host_port));
    event_calls = event_arg0 = event_arg1 = event_result = 0u;
    stop_calls = stop_result = stop_seen_flush_calls = 0u;
    flush_calls = flush_arg = flush_result = 0u;
    flush_log_count = 0u;
    open_calls = close_calls = 0u;
    open_result = close_result = 0u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    /* Three-state policy cycles under the master switch. */
    assert(fx_z63_item51_thermal_policy(&host_port) == FX_Z63_THERMAL_POLICY_STOCK);
    assert(fx_z63_item51_cycle_thermal_policy(&host_port) == 1);
    assert(fx_z63_item51_thermal_policy(&host_port) == FX_Z63_THERMAL_POLICY_WARN_ONLY);
    assert(fx_z63_item51_cycle_thermal_policy(&host_port) == 1);
    assert(fx_z63_item51_thermal_policy(&host_port) == FX_Z63_THERMAL_POLICY_SAFE_STOP);
    assert(fx_z63_item51_cycle_thermal_policy(&host_port) == 1);
    assert(fx_z63_item51_thermal_policy(&host_port) == FX_Z63_THERMAL_POLICY_STOCK);

    fx_test_z63_movie_state = 1u;
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 2u;
    atomic_store_explicit(&host_port.item51.nraw_tier, FX_Z63_NRAW_HIGH, memory_order_release);
    /* Stock policy: start does not arm the thermal guard at all. */
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.armed == 0u);

    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_SAFE_STOP) == 1);
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.thermal.armed == 1u);
    /* An exFAT .MOV open enters the tracked movie handle set; other opens do
     * not. The write gate then exposes the live handle for diagnosis. */
    assert(open_movie_handle(1u, 0) == 1u);
    assert(open_calls == 1u && open_create_seen == 0u);
    assert(atomic_load(&host_port.movie_trace.handle_count) == 1u);
    stock_result = 0u;
    (void)write_slot(0x200u);
    assert(atomic_load(&host_port.movie_trace.thermal_file_handle) == 1u);

    /* Critical sample and stock over-temperature event both feed the handoff. */
    thermal_sample_values(58, 40, 40, 50);
    thermal_result = 1u;
    event_result = 0x10u;
    assert(fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 0, 0, 0,
                                      0, 0, 0, 0) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 1u);
    assert(fx_z63_thermal_event_gate(0u, 7u, 0, 0, 0, 0, 0, 0) == 0x10u);
    assert(event_calls == 1u && event_arg0 == 0u && event_arg1 == 7u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 1u);

    flush_result = 0x4350080u;
    stop_result = 0u;
    timer_tick();
    assert(flush_calls == 0u && stop_calls == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_requested) == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_done) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 0u);
    /* The write in the file-service context flushes, then the next tick
     * dispatches the bounded stock stop. */
    (void)write_slot(0x200u);
    assert(flush_calls == 1u && flush_arg == 1u);
    assert(stop_calls == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_flush_result) == 0x4350080u);
    timer_tick();
    assert(flush_calls == 1u);
    assert(stop_calls == 1u && stop_seen_flush_calls == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_result) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_pending) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 1u);
    /* The stop attempt is single-shot until the next recording starts. */
    timer_tick();
    assert(flush_calls == 1u && stop_calls == 1u);

    /* Warn-only updates the guard/event state but never flushes or stops. */
    fx_z63_movie_record_stopped(&host_port);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_WARN_ONLY) == 1);
    fx_z63_movie_record_started(&host_port);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_started) == 0u);
    assert(atomic_load(&host_port.movie_trace.thermal_file_handle) == 0u);
    (void)fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 0, 0, 0,
                                     0, 0, 0, 0);
    (void)fx_z63_thermal_event_gate(0u, 7u, 0, 0, 0, 0, 0, 0);
    timer_tick();
    assert(flush_calls == 1u && stop_calls == 1u);

    /* Safe Stop without a captured handle still requests stock stop; a failed
     * stop result remains readable for diagnosis. */
    memset(&host_port, 0, sizeof(host_port));
    stop_calls = flush_calls = 0u;
    stop_result = 0x20u;
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_SAFE_STOP) == 1);
    fx_z63_movie_record_started(&host_port);
    (void)fx_z63_thermal_sample_gate((uint64_t)(uintptr_t)thermal_out, 0, 0, 0,
                                     0, 0, 0, 0);
    timer_tick();
    assert(flush_calls == 0u && stop_calls == 1u);
    assert(atomic_load(&host_port.movie_trace.thermal_stop_result) == 0x20u);

    /* Master Off makes the getter report stock and refuses policy changes. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_OFF, memory_order_release);
    assert(fx_z63_item51_thermal_policy(&host_port) == FX_Z63_THERMAL_POLICY_STOCK);
    assert(fx_z63_item51_cycle_thermal_policy(&host_port) == 0);
    fx_z63_item51_reset_thermal_policy(&host_port);
    assert(atomic_load(&host_port.item51.thermal_policy) == FX_Z63_THERMAL_POLICY_STOCK);
}

static void suspend_gate_tests(void)
{
    memset(&host_port, 0, sizeof(host_port));
    fx_test_z63_media_error = 0u;
    xlate_calls = 0u;
    /* A suspend return alone is advisory. The stock error latch is the
     * removal evidence and must remain clear until CardService updates it. */
    xlate_result = FX_Z63_MEDIA_SUSPENDED;
    assert(fx_z63_media_suspend_gate(7u, 0, 0, 0, 0, 0, 0, 0) == FX_Z63_MEDIA_SUSPENDED);
    assert(xlate_calls == 1u && fx_z63_port_media_removed() == 0 &&
           atomic_load(&host_port.movie_trace.suspended) == 0u);
    /* The error latch is observed independently of the translation return. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    fx_test_z63_media_error = FX_Z63_MEDIA_SUSPENDED;
    (void)fx_z63_media_suspend_gate(7u, 0, 0, 0, 0, 0, 0, 0);
    assert(fx_z63_port_media_removed() == 1);
    assert(atomic_load(&host_port.movie_trace.suspended) == FX_Z63_MEDIA_SUSPENDED);
    /* Once removed, the gate fails closed before re-entering stock CardService. */
    xlate_result = FX_Z63_MEDIA_SUSPENDED | 1u;
    assert(fx_z63_media_suspend_gate(7u, 0, 0, 0, 0, 0, 0, 0) == FX_Z63_MEDIA_SUSPENDED);
    assert(atomic_load(&host_port.movie_trace.suspended) == FX_Z63_MEDIA_SUSPENDED);
    xlate_result = 0x80002002u;
    assert(fx_z63_media_suspend_gate(7u, 0, 0, 0, 0, 0, 0, 0) == FX_Z63_MEDIA_SUSPENDED);
    assert(atomic_load(&host_port.movie_trace.suspended) == FX_Z63_MEDIA_SUSPENDED);
    assert(xlate_calls == 2u);

    /* Stock removal keeps media state latched and every Port-owned card wrapper
     * fails immediately without entering its stock file-service call. */
    media_io_calls = 0u;
    assert(fx_z63_port_media_removed() == 1);
    assert(atomic_load(&host_port.media_epoch) == 1u);
    assert(atomic_load(&host_port.media_first_error) == FX_Z63_MEDIA_SUSPENDED);
    assert((atomic_load(&host_port.settings) & FX_Z63_SETTINGS_STOP) != 0u);
    assert(fx_z63_journal_native_open("A:\\FENESTRA\\X", 0u, 0u) < 0);
    uint32_t done = 99u;
    assert(fx_z63_journal_native_write(7, 0, 12u, &done, 0) == 0x80000001u && done == 0u);
    assert(fx_z63_journal_native_remove("A:\\FENESTRA\\X") == 0x80000001u);
    int32_t directory = 9;
    assert(fx_z63_directory_open("A:\\FENESTRA", &directory) == 0x80000001u && directory == -1);
    assert(fx_z63_directory_next(9, 0) == 0x80000001u);
    assert(fx_z63_directory_close(9) == 0x80000001u);
    assert(fx_z63_pixel_card_rename("A", "B") == 0x80000001u);
    assert(fx_z63_card_mkdir("A") == 0x80000001u);
    uint64_t position = 99u;
    assert(fx_z63_card_seek64(7, 0, 0u, &position) == 0x80000001u && position == 0u);
    assert(media_io_calls == 0u);
    assert(atomic_load(&host_port.card_io_rejected) == 11u);
    assert(fx_z63_media_remount_gate(0u, 0, 0, 0, 0, 0, 0, 0) == 0x80001003u);
    assert(remount_calls == 0u && atomic_load(&host_port.card_io_rejected) == 12u);

    /* Reinsertion is owned by CardMountComplete. A stock remount call never
     * clears the media latch or starts workers by itself. */
    fx_test_z63_media_error = 0u;
    fx_z63_port_media_reinsert(&host_port);
    assert(fx_z63_port_media_removed() == 0 && atomic_load(&host_port.media_epoch) == 2u);
    remount_result = 0u;
    assert(fx_z63_media_remount_gate(0u, 0, 0, 0, 0, 0, 0, 0) == 0u);
    assert(remount_calls == 1u && fx_z63_port_media_removed() == 0);
    assert(fx_z63_journal_native_open("A:\\FENESTRA\\X", 0u, 0u) == 7);
    assert(media_io_calls == 1u);

    /* Movie and thermal paths also fail closed before their stock calls. */
    fx_z63_port_media_latch(&host_port, FX_Z63_MEDIA_SUSPENDED);
    const uint64_t writes_before = stock_calls;
    const uint64_t opens_before = open_calls;
    const uint64_t closes_before = close_calls;
    assert(fx_z63_movie_write_gate(1u, 0u, 1u, 0u, 0u, 0u, 0u, 0u) == 0x80000001u);
    assert(fx_z63_movie_open_gate((uint64_t)(uintptr_t)movie_path, 0u, 0u, 0u) == 0x80000001u);
    assert(fx_z63_movie_close_gate(1u) == 0x80000001u);
    assert(stock_calls == writes_before && open_calls == opens_before && close_calls == closes_before);
    memset(&host_port.movie_trace, 0, sizeof(host_port.movie_trace));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    assert(fx_z63_item51_set_thermal_policy(&host_port, FX_Z63_THERMAL_POLICY_SAFE_STOP) == 1);
    fx_z63_movie_record_started(&host_port);
    host_port.movie_trace.thermal.state = FX_Z63_THERMAL_CRITICAL;
    timer_tick();
    assert(stop_calls == 0u && atomic_load(&host_port.movie_trace.thermal_stop_started) == 1u &&
           atomic_load(&host_port.movie_trace.thermal_stop_result) == 0x80000001u);
}

static void record_hook_tests(void)
{
    /* Tier table: UHD only; H.265-sized N-RAW by tier; ProRes by grade. */
    assert(fx_z63_movie_watermark_limit(2u, 2u, FX_Z63_NRAW_BASIC) == FX_Z63_WM_NRAW_4K);
    assert(fx_z63_movie_watermark_limit(2u, 2u, FX_Z63_NRAW_HIGH) == FX_Z63_WM_NRAW_6K);
    assert(fx_z63_movie_watermark_limit(4u, 2u, FX_Z63_PRO_RES_HQ) == FX_Z63_WM_PRORES_HQ);
    assert(fx_z63_movie_watermark_limit(4u, 2u, FX_Z63_PRO_RES_422) == FX_Z63_WM_PRORES_422);
    assert(fx_z63_movie_watermark_limit(4u, 2u, FX_Z63_PRO_RES_LT) == FX_Z63_WM_PRORES_LT);
    assert(fx_z63_movie_watermark_limit(4u, 2u, FX_Z63_PRO_RES_PROXY) == FX_Z63_WM_PRORES_PROXY);
    assert(fx_z63_movie_watermark_limit(4u, 2u, 9u) == 0u);
    assert(fx_z63_movie_watermark_limit(3u, 2u, 0u) == 0u);
    assert(fx_z63_movie_watermark_limit(2u, 1u, 0u) == 0u);
    assert(FX_Z63_WM_NRAW_6K > FX_Z63_WM_NRAW_4K && FX_Z63_WM_PRORES_HQ > FX_Z63_WM_PRORES_422 &&
           FX_Z63_WM_PRORES_422 > FX_Z63_WM_PRORES_LT && FX_Z63_WM_PRORES_LT > FX_Z63_WM_PRORES_PROXY);

    /* Master Off: start does nothing, so Off keeps the stock record path. */
    memset(&host_port, 0, sizeof(host_port));
    fx_test_z63_rec_file_type = 2u;
    fx_test_z63_rec_size = 2u;
    atomic_store_explicit(&host_port.item51.nraw_tier, FX_Z63_NRAW_HIGH, memory_order_release);
    atomic_store_explicit(&host_port.movie_trace.suspended, FX_Z63_MEDIA_SUSPENDED, memory_order_relaxed);
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.watermark.limit_Bps == 0u);
    assert(atomic_load(&host_port.movie_trace.suspended) == FX_Z63_MEDIA_SUSPENDED);

    /* Master On, N-RAW High: armed at the 6K tier, stale suspend cleared. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.watermark.limit_Bps == FX_Z63_WM_NRAW_6K);
    assert(atomic_load(&host_port.movie_trace.suspended) == 0u);
    /* Stop disarms and keeps the verdict readable. */
    host_port.movie_trace.watermark.alarm = FX_Z63_WM_OVER_DEMAND;
    fx_z63_movie_record_stopped(&host_port);
    assert(host_port.movie_trace.watermark.limit_Bps == 0u);
    assert(host_port.movie_trace.watermark.alarm == FX_Z63_WM_OVER_DEMAND);
    /* Master On, ProRes 422: armed at the ProRes 422 tier. */
    fx_test_z63_rec_file_type = 4u;
    host_port.prores_grade = FX_Z63_PRO_RES_422;
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.watermark.limit_Bps == FX_Z63_WM_PRORES_422);
    assert(host_port.movie_trace.watermark.alarm == FX_Z63_WM_OK);
    fx_z63_movie_record_stopped(&host_port);
    /* Master On but no calibrated tier (FX-size): start stays disarmed. */
    fx_test_z63_rec_size = 1u;
    fx_z63_movie_record_started(&host_port);
    assert(host_port.movie_trace.watermark.limit_Bps == 0u);
}

/* Pure decision core: a window of 10 ticks, sustained limit 1000 B/s at
 * 100 ticks/s, i.e. 100 B per window, 110 B with the 10 % headroom. */
static FxZ63WriteWatermark wm_configured(uint32_t limit_Bps)
{
    FxZ63WriteWatermark wm;
    memset(&wm, 0, sizeof(wm));
    wm.window_ticks = 10u;
    wm.sustain_windows = 2u;
    wm.max_errors = 0u;
    wm.limit_Bps = limit_Bps;
    wm.ticks_per_second = 100u;
    wm.headroom_pct = 10u;
    fx_z63_write_watermark_reset(&wm, 0u);
    return wm;
}

static void watermark_tests(void)
{
    /* Steady demand under the limit never alarms. */
    FxZ63WriteWatermark wm = wm_configured(1000u);
    for (uint32_t t = 1u; t <= 60u; ++t) {
        fx_z63_write_watermark_sample(&wm, t, 1u, false);
        fx_z63_write_watermark_poll(&wm, t);
    }
    assert(wm.alarm == FX_Z63_WM_OK && wm.bad_windows == 0u);

    /* One burst window above the limit is absorbed; sustained demand alarms. */
    wm = wm_configured(1000u);
    fx_z63_write_watermark_sample(&wm, 5u, 200u, false);
    fx_z63_write_watermark_poll(&wm, 10u);
    assert(wm.alarm == FX_Z63_WM_OK && wm.bad_windows == 1u);
    for (uint32_t t = 11u; t <= 30u; ++t) {
        fx_z63_write_watermark_sample(&wm, t, 20u, false);
        fx_z63_write_watermark_poll(&wm, t);
    }
    assert(wm.alarm == FX_Z63_WM_OVER_DEMAND);
    fx_z63_write_watermark_clear_alarm(&wm);
    fx_z63_write_watermark_reset(&wm, 30u);
    assert(wm.alarm == FX_Z63_WM_OK);

    /* No completed write for two windows is STARVED; an error in each of two
     * windows is ERRORS. */
    wm = wm_configured(1000u);
    fx_z63_write_watermark_poll(&wm, 20u);
    assert(wm.alarm == FX_Z63_WM_STARVED);
    wm = wm_configured(1000u);
    fx_z63_write_watermark_sample(&wm, 1u, 1u, true);
    fx_z63_write_watermark_sample(&wm, 11u, 1u, true);
    assert(wm.alarm == FX_Z63_WM_OK && wm.bad_windows == 1u);
    fx_z63_write_watermark_poll(&wm, 21u);
    assert(wm.alarm == FX_Z63_WM_ERRORS);

    /* A long stall closes every elapsed window in one poll (tick wrap-safe). */
    wm = wm_configured(1000u);
    fx_z63_write_watermark_sample(&wm, 0xfffffff0u, 1u, false);
    fx_z63_write_watermark_poll(&wm, 25u);
    assert(wm.alarm == FX_Z63_WM_STARVED && wm.window_start_tick == 24u);

    /* Disarmed (limit 0) core: the gate must not sample into it. */
    memset(&host_port, 0, sizeof(host_port));
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    stock_result = 0u;
    (void)write_slot(0x1000u);
    assert(host_port.movie_trace.watermark.current.window_bytes == 0u);
    /* Armed through the Port helper: tick + sample feed the same core. */
    assert(fx_z63_movie_watermark_arm(&host_port, 1000u) == 1);
    assert(host_port.movie_trace.watermark.window_ticks == 30u &&
           host_port.movie_trace.watermark.ticks_per_second == 30u);
    fx_z63_movie_trace_tick(&host_port);
    fx_z63_movie_trace_tick(&host_port);
    (void)write_slot(0x100u);
    assert(atomic_load(&host_port.movie_trace.tick) == 2u);
    assert(host_port.movie_trace.watermark.current.window_bytes == 0x100u &&
           host_port.movie_trace.watermark.current.window_ticks == 2u);
}

int main(void)
{
    /* Master switch Off: the gate is a transparent pass-through. */
    memset(&host_port, 0, sizeof(host_port));
    stock_result = 0u;
    assert(write_slot(0x1000u) == 0u && stock_calls == 1u);
    assert(stock_arg[0] == 1u && stock_arg[1] == 0xa0001000u && stock_arg[2] == 0x1000u &&
           stock_arg[3] == 0xa0002000u && stock_arg[4] == 0u);
    assert(atomic_load(&host_port.movie_trace.writes) == 0u);

    /* Master switch On: every write is counted with its length and result. */
    atomic_store_explicit(&host_port.item51.master, FX_Z63_MASTER_ON, memory_order_release);
    fx_test_z63_movie_state = 0u;
    assert(write_slot(0x1000u) == 0u);
    assert(write_slot(0x400u) == 0u);
    assert(atomic_load(&host_port.movie_trace.writes) == 2u);
    assert(atomic_load(&host_port.movie_trace.bytes_lo) == 0x1400u);
    assert(atomic_load(&host_port.movie_trace.first_write_movie_state) == 0u);
    assert(atomic_load(&host_port.movie_trace.write_while_recording) == 0u);
    assert(atomic_load(&host_port.movie_trace.errors) == 0u);

    /* A write while the stock movie state is recording, then a failing one. */
    fx_test_z63_movie_state = 1u;
    assert(write_slot(0x200u) == 0u);
    stock_result = 0x80000010u;
    assert(write_slot(0x200u) == 0x80000010u);
    assert(atomic_load(&host_port.movie_trace.writes) == 4u);
    assert(atomic_load(&host_port.movie_trace.bytes_lo) == 0x1800u);
    assert(atomic_load(&host_port.movie_trace.write_while_recording) == 2u);
    assert(atomic_load(&host_port.movie_trace.errors) == 1u);
    assert(atomic_load(&host_port.movie_trace.last_result) == 0x80000010u);
    assert(atomic_load(&host_port.movie_trace.first_write_movie_state) == 0u);
    watermark_tests();
    suspend_gate_tests();
    record_hook_tests();
    thermal_guard_tests();
    thermal_gate_tests();
    thermal_graceful_stop_tests();
    handles_test();
    handle_concurrency_stress();
    thermal_watchdog_tests();

    puts("fixture: card-slot write gate; exact movie handles; thermal policy WARN/SAFE_STOP/STOCK; flush-before-stop and close races; bounded watchdog OK");
    return 0;
}
