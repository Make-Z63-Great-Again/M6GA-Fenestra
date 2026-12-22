#include "port_drive.h"
#include "boot_package_cache.h"
#if defined(__aarch64__)
#include "card_boot_profile.h"
#endif
#include "../../card_boot_native.h"
#include "fenestra_memory.h"

#if FX_Z63_DEV_DIAG
static _Atomic uint32_t s_pkg_status;
static _Atomic uint32_t s_pkg_bytes;
static _Atomic uint32_t s_pkg_peak;
static uint8_t s_dirent_sample[8];
static _Atomic uint32_t s_dirent_recorded;

static _Atomic uint32_t s_file_ops;
static _Atomic uint32_t s_open_ops;
static _Atomic uint32_t s_read_ops;
static _Atomic uint32_t s_close_ops;
static _Atomic uint32_t s_read_bytes;
static _Atomic uint32_t s_dir_ops;
static _Atomic uint32_t s_open_ms;
static _Atomic uint32_t s_read_ms;
static _Atomic uint32_t s_close_ms;
static _Atomic uint32_t s_dir_ms;
static _Atomic uint32_t s_io_phase_set[FX_Z63_IOP_COUNT];
static FxZ63CardIoStats s_io_phase[FX_Z63_IOP_COUNT];
static _Atomic uint32_t s_io_hist[FX_Z63_IO_HIST_BUCKETS];
static _Atomic uint32_t s_io_min_ms;
static _Atomic uint32_t s_io_max_ms;
static _Atomic uint32_t s_io_max_kind;
static _Atomic uint32_t s_io_first_seen;
static _Atomic uint32_t s_io_first_ms;
static _Atomic uint32_t s_io_trace_idx;
static FxZ63CardIoTraceEntry s_io_trace[FX_Z63_IO_TRACE_SLOTS];

static uint32_t io_hist_bucket(uint32_t ms) {
    if (ms < 1u) return 0u;
    if (ms < 5u) return 1u;
    if (ms < 20u) return 2u;
    if (ms < 50u) return 3u;
    if (ms < 80u) return 4u;
    if (ms < 120u) return 5u;
    if (ms < 200u) return 6u;
    return 7u;
}

static void note_peak(uint32_t bytes) {
    uint32_t prev = atomic_load_explicit(&s_pkg_peak, memory_order_relaxed);
    while (bytes > prev &&
           !atomic_compare_exchange_weak_explicit(&s_pkg_peak, &prev, bytes,
                                                  memory_order_release,
                                                  memory_order_relaxed)) {
    }
}
#endif

FxZ63BootPkgHolder *fx_z63_boot_pkg_create(uint8_t *buffer, uint32_t bytes,
                                           const FxBootPackage *parsed) {
    if (!buffer || !bytes || !parsed) return 0;
    FxZ63BootPkgHolder *h = fx_card_boot_allocate(0, (uint32_t)sizeof(*h));
    if (!h) return 0;
    memset(h, 0, sizeof(*h));
    h->buffer = buffer;
    h->bytes = bytes;
    h->pkg = *parsed;
    h->pkg.data = buffer;
    atomic_init(&h->refs, 1u);
#if FX_Z63_DEV_DIAG
    note_peak(bytes + (uint32_t)sizeof(*h));
#endif
    return h;
}

void fx_z63_boot_pkg_retain(FxZ63BootPkgHolder *holder) {
    if (!holder) return;
    atomic_fetch_add_explicit(&holder->refs, 1u, memory_order_relaxed);
}

void fx_z63_boot_pkg_release(FxZ63BootPkgHolder *holder) {
    if (!holder) return;
    if (atomic_fetch_sub_explicit(&holder->refs, 1u, memory_order_acq_rel) == 1u) {
        if (holder->buffer) {
            fx_card_boot_release(0, holder->buffer);
            holder->buffer = 0;
        }
        for (uint32_t i = 0u; i < FX_BPKG_MAX_ENTRIES; ++i)
            if (holder->slices[i]) fx_card_boot_release(0, holder->slices[i]);
        fx_card_boot_release(0, holder);
    }
}

#if FX_Z63_DEV_DIAG
void fx_z63_boot_pkg_note_status(uint32_t status, uint32_t bytes) {
    atomic_store_explicit(&s_pkg_status, status, memory_order_release);
    atomic_store_explicit(&s_pkg_bytes, bytes, memory_order_release);
    if (bytes) note_peak(bytes);
}

uint32_t fx_z63_boot_pkg_status(void) {
    return atomic_load_explicit(&s_pkg_status, memory_order_acquire);
}

uint32_t fx_z63_boot_pkg_bytes(void) {
    return atomic_load_explicit(&s_pkg_bytes, memory_order_acquire);
}

uint32_t fx_z63_boot_pkg_peak_bytes(void) {
    return atomic_load_explicit(&s_pkg_peak, memory_order_acquire);
}

void fx_z63_boot_pkg_note_dirent(const uint8_t raw8[8]) {
    if (!raw8) return;
    uint32_t expected = 0u;
    if (atomic_compare_exchange_strong_explicit(&s_dirent_recorded, &expected, 1u,
                                                memory_order_acq_rel,
                                                memory_order_relaxed)) {
        memcpy(s_dirent_sample, raw8, sizeof(s_dirent_sample));
    }
}

void fx_z63_boot_pkg_dirent_sample(uint8_t out8[8]) {
    if (!out8) return;
    if (atomic_load_explicit(&s_dirent_recorded, memory_order_acquire))
        memcpy(out8, s_dirent_sample, 8u);
    else
        memset(out8, 0, 8u);
}

void fx_z63_card_io_note(uint32_t kind, uint32_t bytes, uint32_t ms) {
    if (kind != FX_Z63_CIO_DIR) {
        atomic_fetch_add_explicit(&s_io_hist[io_hist_bucket(ms)], 1u, memory_order_relaxed);
        uint32_t zero = 0u;
        if (atomic_compare_exchange_strong_explicit(&s_io_first_seen, &zero, 1u,
                                                    memory_order_acq_rel, memory_order_relaxed)) {
            atomic_store_explicit(&s_io_first_ms, ms, memory_order_release);
            atomic_store_explicit(&s_io_min_ms, ms + 1u, memory_order_release);
        } else {
            uint32_t prev_min = atomic_load_explicit(&s_io_min_ms, memory_order_relaxed);
            uint32_t enc = ms + 1u;
            while ((prev_min == 0u || enc < prev_min) &&
                   !atomic_compare_exchange_weak_explicit(&s_io_min_ms, &prev_min, enc,
                                                          memory_order_release, memory_order_relaxed)) {
            }
        }
        uint32_t prev_max = atomic_load_explicit(&s_io_max_ms, memory_order_relaxed);
        while (ms > prev_max &&
               !atomic_compare_exchange_weak_explicit(&s_io_max_ms, &prev_max, ms,
                                                      memory_order_release, memory_order_relaxed)) {
        }
        if (ms >= prev_max)
            atomic_store_explicit(&s_io_max_kind, kind, memory_order_release);
        uint32_t slot = atomic_fetch_add_explicit(&s_io_trace_idx, 1u, memory_order_relaxed);
        if (slot < FX_Z63_IO_TRACE_SLOTS) {
            s_io_trace[slot].kind = kind;
            s_io_trace[slot].ms = ms;
            s_io_trace[slot].bytes = bytes;
        }
    }
    switch (kind) {
    case FX_Z63_CIO_OPEN:
        atomic_fetch_add_explicit(&s_file_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_open_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_open_ms, ms, memory_order_relaxed);
        break;
    case FX_Z63_CIO_READ:
        atomic_fetch_add_explicit(&s_file_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_read_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_read_bytes, bytes, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_read_ms, ms, memory_order_relaxed);
        break;
    case FX_Z63_CIO_CLOSE:
        atomic_fetch_add_explicit(&s_file_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_close_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_close_ms, ms, memory_order_relaxed);
        break;
    case FX_Z63_CIO_DIR:
        atomic_fetch_add_explicit(&s_dir_ops, 1u, memory_order_relaxed);
        atomic_fetch_add_explicit(&s_dir_ms, ms, memory_order_relaxed);
        break;
    default:
        break;
    }
}

void fx_z63_card_io_stats(FxZ63CardIoStats *out) {
    if (!out) return;
    out->file_ops = atomic_load_explicit(&s_file_ops, memory_order_relaxed);
    out->open_ops = atomic_load_explicit(&s_open_ops, memory_order_relaxed);
    out->read_ops = atomic_load_explicit(&s_read_ops, memory_order_relaxed);
    out->close_ops = atomic_load_explicit(&s_close_ops, memory_order_relaxed);
    out->read_bytes = atomic_load_explicit(&s_read_bytes, memory_order_relaxed);
    out->dir_ops = atomic_load_explicit(&s_dir_ops, memory_order_relaxed);
    out->open_ms = atomic_load_explicit(&s_open_ms, memory_order_relaxed);
    out->read_ms = atomic_load_explicit(&s_read_ms, memory_order_relaxed);
    out->close_ms = atomic_load_explicit(&s_close_ms, memory_order_relaxed);
    out->dir_ms = atomic_load_explicit(&s_dir_ms, memory_order_relaxed);
}

void fx_z63_card_io_mark_phase(uint32_t phase) {
    if (phase >= FX_Z63_IOP_COUNT) return;
    uint32_t expected = 0u;
    if (atomic_compare_exchange_strong_explicit(&s_io_phase_set[phase], &expected, 1u,
                                                memory_order_acq_rel, memory_order_relaxed)) {
        fx_z63_card_io_stats(&s_io_phase[phase]);
    }
}

int fx_z63_card_io_phase_stats(uint32_t phase, FxZ63CardIoStats *out) {
    if (!out || phase >= FX_Z63_IOP_COUNT) return 0;
    if (!atomic_load_explicit(&s_io_phase_set[phase], memory_order_acquire)) {
        memset(out, 0, sizeof(*out));
        return 0;
    }
    *out = s_io_phase[phase];
    return 1;
}

static _Atomic uint32_t s_wt_first_create, s_wt_last_create;
static _Atomic uint32_t s_wt_first_run, s_wt_run_delay_max;
static _Atomic uint32_t s_wt_first_load_done, s_wt_last_load_done;
static _Atomic uint32_t s_wt_first_enter, s_wt_last_enter;
static _Atomic uint32_t s_wt_open_max, s_wt_read_max, s_wt_close_max, s_wt_admit_max;

static void wt_min(_Atomic uint32_t *slot, uint32_t v) {
    if (!v) v = 1u;
    uint32_t prev = atomic_load_explicit(slot, memory_order_relaxed);
    while ((prev == 0u || v < prev) &&
           !atomic_compare_exchange_weak_explicit(slot, &prev, v,
                                                  memory_order_release, memory_order_relaxed)) {
    }
}
static void wt_max(_Atomic uint32_t *slot, uint32_t v) {
    uint32_t prev = atomic_load_explicit(slot, memory_order_relaxed);
    while (v > prev &&
           !atomic_compare_exchange_weak_explicit(slot, &prev, v,
                                                  memory_order_release, memory_order_relaxed)) {
    }
}

void fx_z63_wt_note_create(uint32_t t_ms) {
    wt_min(&s_wt_first_create, t_ms);
    wt_max(&s_wt_last_create, t_ms);
}
void fx_z63_wt_note_run(uint32_t t_create_ms, uint32_t t_run_ms) {
    wt_min(&s_wt_first_run, t_run_ms);
    if (t_run_ms >= t_create_ms) wt_max(&s_wt_run_delay_max, t_run_ms - t_create_ms);
}
void fx_z63_wt_note_op(uint32_t kind, uint32_t dur_ms) {
    if (kind == FX_Z63_CIO_OPEN) wt_max(&s_wt_open_max, dur_ms);
    else if (kind == FX_Z63_CIO_READ) wt_max(&s_wt_read_max, dur_ms);
    else if (kind == FX_Z63_CIO_CLOSE) wt_max(&s_wt_close_max, dur_ms);
}
void fx_z63_wt_note_load_done(uint32_t t_ms) {
    wt_min(&s_wt_first_load_done, t_ms);
    wt_max(&s_wt_last_load_done, t_ms);
}
void fx_z63_wt_note_enter(uint32_t t_load_done_ms, uint32_t t_enter_ms) {
    wt_min(&s_wt_first_enter, t_enter_ms);
    wt_max(&s_wt_last_enter, t_enter_ms);
    if (t_load_done_ms && t_enter_ms >= t_load_done_ms)
        wt_max(&s_wt_admit_max, t_enter_ms - t_load_done_ms);
}
void fx_z63_wt_stats(FxZ63WorkerTimingStats *out) {
    if (!out) return;
    out->first_create_ms = atomic_load_explicit(&s_wt_first_create, memory_order_relaxed);
    out->last_create_ms = atomic_load_explicit(&s_wt_last_create, memory_order_relaxed);
    out->first_run_ms = atomic_load_explicit(&s_wt_first_run, memory_order_relaxed);
    out->run_delay_max_ms = atomic_load_explicit(&s_wt_run_delay_max, memory_order_relaxed);
    out->first_load_done_ms = atomic_load_explicit(&s_wt_first_load_done, memory_order_relaxed);
    out->last_load_done_ms = atomic_load_explicit(&s_wt_last_load_done, memory_order_relaxed);
    out->first_enter_ms = atomic_load_explicit(&s_wt_first_enter, memory_order_relaxed);
    out->last_enter_ms = atomic_load_explicit(&s_wt_last_enter, memory_order_relaxed);
    out->open_max_ms = atomic_load_explicit(&s_wt_open_max, memory_order_relaxed);
    out->read_max_ms = atomic_load_explicit(&s_wt_read_max, memory_order_relaxed);
    out->close_max_ms = atomic_load_explicit(&s_wt_close_max, memory_order_relaxed);
    out->admit_max_ms = atomic_load_explicit(&s_wt_admit_max, memory_order_relaxed);
}

static FxZ63BootPkgMeta s_pkg_meta;
static _Atomic uint32_t s_pkg_meta_gen;
#else
static FxZ63BootPkgMeta s_pkg_meta;
static _Atomic uint32_t s_pkg_meta_gen;
#endif

void fx_z63_boot_pkg_note_meta(const FxZ63BootPkgMeta *meta) {
    if (!meta) return;
    s_pkg_meta = *meta;
    atomic_fetch_add_explicit(&s_pkg_meta_gen, 1u, memory_order_release);
}

void fx_z63_boot_pkg_get_meta(FxZ63BootPkgMeta *out) {
    if (!out) return;
    (void)atomic_load_explicit(&s_pkg_meta_gen, memory_order_acquire);
    *out = s_pkg_meta;
}

static uint8_t *s_menu_cache_buf;
static uint32_t s_menu_cache_bytes;
static _Atomic uint32_t s_menu_cache_gen;
#define FX_Z63_MENU_CACHE_MAX_BYTES (FX_BPKG_MENU_HEADER_BYTES + FX_BPKG_MAX_ENTRIES * FX_BPKG_MENU_ENTRY_BYTES)

void fx_z63_boot_pkg_menu_cache_clear(void) {
    uint8_t *old = s_menu_cache_buf;
    s_menu_cache_buf = 0;
    s_menu_cache_bytes = 0u;
    atomic_fetch_add_explicit(&s_menu_cache_gen, 1u, memory_order_release);
    if (old) fx_card_boot_release(0, old);
}

void fx_z63_boot_pkg_menu_cache_set(const uint8_t *raw, uint32_t bytes) {
    if (!raw || bytes < FX_BPKG_MENU_HEADER_BYTES || bytes > FX_Z63_MENU_CACHE_MAX_BYTES)
        return;
    uint32_t count = 0u;
    if (fx_boot_menu_cache_parse(raw, bytes, 0, 0u, &count) != FX_OK)
        return;
    uint8_t *copy = fx_card_boot_allocate(0, bytes);
    if (!copy) return;
    memcpy(copy, raw, bytes);
    uint8_t *old = s_menu_cache_buf;
    s_menu_cache_buf = copy;
    s_menu_cache_bytes = bytes;
    atomic_fetch_add_explicit(&s_menu_cache_gen, 1u, memory_order_release);
    if (old) fx_card_boot_release(0, old);
}

const uint8_t *fx_z63_boot_pkg_menu_cache_get(uint32_t *bytes_out) {
    (void)atomic_load_explicit(&s_menu_cache_gen, memory_order_acquire);
    if (bytes_out) *bytes_out = s_menu_cache_buf ? s_menu_cache_bytes : 0u;
    return s_menu_cache_buf;
}

#if FX_Z63_DEV_DIAG
static _Atomic uint32_t s_sync_status;
static _Atomic uint32_t s_sync_writes;
static _Atomic uint32_t s_sync_bytes;
static _Atomic uint32_t s_sync_peak;

void fx_z63_boot_pkg_sync_note(uint32_t status, uint32_t writes, uint32_t bytes, uint32_t peak) {
    atomic_store_explicit(&s_sync_writes, writes, memory_order_relaxed);
    atomic_store_explicit(&s_sync_bytes, bytes, memory_order_relaxed);
    uint32_t prev = atomic_load_explicit(&s_sync_peak, memory_order_relaxed);
    while (peak > prev &&
           !atomic_compare_exchange_weak_explicit(&s_sync_peak, &prev, peak,
                                                  memory_order_release, memory_order_relaxed)) {
    }
    atomic_store_explicit(&s_sync_status, status, memory_order_release);
}

void fx_z63_boot_pkg_sync_stats(FxZ63BootPkgSyncStats *out) {
    if (!out) return;
    out->status = atomic_load_explicit(&s_sync_status, memory_order_acquire);
    out->writes = atomic_load_explicit(&s_sync_writes, memory_order_relaxed);
    out->bytes = atomic_load_explicit(&s_sync_bytes, memory_order_relaxed);
    out->peak_bytes = atomic_load_explicit(&s_sync_peak, memory_order_relaxed);
}

void fx_z63_card_io_dist(FxZ63CardIoDist *out) {
    if (!out) return;
    for (uint32_t i = 0u; i < FX_Z63_IO_HIST_BUCKETS; ++i)
        out->hist[i] = atomic_load_explicit(&s_io_hist[i], memory_order_relaxed);
    uint32_t enc_min = atomic_load_explicit(&s_io_min_ms, memory_order_relaxed);
    out->min_ms = enc_min ? enc_min - 1u : 0u;
    out->max_ms = atomic_load_explicit(&s_io_max_ms, memory_order_relaxed);
    out->max_kind = atomic_load_explicit(&s_io_max_kind, memory_order_relaxed);
    out->first_ms = atomic_load_explicit(&s_io_first_ms, memory_order_relaxed);
    uint32_t n = atomic_load_explicit(&s_io_trace_idx, memory_order_relaxed);
    if (n > FX_Z63_IO_TRACE_SLOTS) n = FX_Z63_IO_TRACE_SLOTS;
    out->trace_count = n;
    for (uint32_t i = 0u; i < n; ++i)
        out->trace[i] = s_io_trace[i];
}

static FxZ63RawProbe s_raw_probe[2];
static _Atomic uint32_t s_raw_probe_done[2];

void fx_z63_card_raw_probe_run(uint32_t slot, const char *path) {
    if (slot >= 2u || !path) return;
    uint32_t expected = 0u;
    if (!atomic_compare_exchange_strong_explicit(&s_raw_probe_done[slot], &expected, 1u,
                                                memory_order_acq_rel, memory_order_relaxed))
        return;
#if defined(__aarch64__) && defined(FX_BOOT_OPEN) && defined(FX_BOOT_READ) && defined(FX_BOOT_CLOSE)
    typedef int32_t (*RawOpenFn)(const char *, uint32_t, uint32_t);
    typedef uint32_t (*RawReadFn)(int32_t, void *, uint32_t, uint32_t *);
    typedef uint32_t (*RawCloseFn)(int32_t);
    uint8_t buf[512];
    FxZ63RawProbe res = {0};
    res.valid = 1u;
    uint64_t t0 = fx_card_boot_clock_ms(0);
    char routed[Z63_PATH_SIZE];
    path = z63_route_path(z63_port_drive(), path, routed);
    if (!path) return;
    int32_t fd = ((RawOpenFn)(uintptr_t)FX_BOOT_OPEN)(path, 0u, 0u);
    res.open_ms = (uint32_t)(fx_card_boot_clock_ms(0) - t0);
    if (fd < 0) {
        res.rc = 1u;
        s_raw_probe[slot] = res;
        return;
    }
    uint32_t got = 0u;
    uint64_t t1 = fx_card_boot_clock_ms(0);
    uint32_t rr = ((RawReadFn)(uintptr_t)FX_BOOT_READ)(fd, buf, (uint32_t)sizeof(buf), &got);
    res.read_ms = (uint32_t)(fx_card_boot_clock_ms(0) - t1);
    uint64_t t2 = fx_card_boot_clock_ms(0);
    uint32_t cr = ((RawCloseFn)(uintptr_t)FX_BOOT_CLOSE)(fd);
    res.close_ms = (uint32_t)(fx_card_boot_clock_ms(0) - t2);
    if (rr != 0u || got == 0u) res.rc = 2u;
    else if (cr != 0u) res.rc = 3u;
    else res.rc = 0u;
    s_raw_probe[slot] = res;
#else
    (void)slot; (void)path;
    s_raw_probe[slot].valid = 0u;
    s_raw_probe[slot].rc = 4u;
#endif
}

void fx_z63_card_raw_probe_get(uint32_t slot, FxZ63RawProbe *out) {
    if (!out) return;
    if (slot >= 2u || !atomic_load_explicit(&s_raw_probe_done[slot], memory_order_acquire)) {
        memset(out, 0, sizeof(*out));
        out->rc = 4u;
        return;
    }
    *out = s_raw_probe[slot];
}
#endif
