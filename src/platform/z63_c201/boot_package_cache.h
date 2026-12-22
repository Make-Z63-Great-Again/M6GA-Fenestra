#ifndef FENESTRA_Z63_BOOT_PACKAGE_CACHE_H
#define FENESTRA_Z63_BOOT_PACKAGE_CACHE_H

#include <stdint.h>
#include <stdatomic.h>
#include "fenestra_boot_package.h"

#ifndef FX_Z63_DEV_DIAG
#if defined(__aarch64__)
#define FX_Z63_DEV_DIAG 0
#else
#define FX_Z63_DEV_DIAG 1
#endif
#endif

enum {
    FX_Z63_BPKG_NONE = 0u,
    FX_Z63_BPKG_OK = 1u,
    FX_Z63_BPKG_MISSING = 2u,
    FX_Z63_BPKG_BAD_HDR = 3u,
    FX_Z63_BPKG_CORRUPT = 4u,
    FX_Z63_BPKG_STALE = 5u,
    FX_Z63_BPKG_MISMATCH = 6u,
    FX_Z63_BPKG_IO = 7u,
    FX_Z63_BPKG_OOM = 8u,
};

enum {
    FX_Z63_CIO_OPEN = 0u,
    FX_Z63_CIO_READ = 1u,
    FX_Z63_CIO_CLOSE = 2u,
    FX_Z63_CIO_DIR = 3u,
};

/* Cap on the temporary in-RAM boot package buffer. Larger packages fall back
 * to per-file loading without risking OOM on the camera heap. */
enum { FX_Z63_BPKG_RAM_LIMIT = 4u * 1024u * 1024u };

typedef struct {
    uint8_t *buffer;
    uint32_t bytes;
    FxBootPackage pkg;
    _Atomic uint32_t refs;
    /* Piecewise read: buffer is NULL and every plugin has its own block. A
     * plugin that found no memory has none and loads from its own file. */
    uint32_t sliced;
    uint8_t *slices[FX_BPKG_MAX_ENTRIES];
} FxZ63BootPkgHolder;

static inline const uint8_t *fx_z63_boot_pkg_slice(const FxZ63BootPkgHolder *holder,
                                                   const FxBootPackageEntry *entry, uint32_t *bytes) {
    if (!holder->sliced) return fx_boot_package_data(&holder->pkg, entry, bytes);
    const uint8_t *data = holder->slices[entry - holder->pkg.entries];
    *bytes = data ? entry->bytes : 0u;
    return data;
}

/* Creates a holder owning buffer[0..bytes) with refcount 1. Records peak RAM. */
FxZ63BootPkgHolder *fx_z63_boot_pkg_create(uint8_t *buffer, uint32_t bytes, const FxBootPackage *parsed);
void fx_z63_boot_pkg_retain(FxZ63BootPkgHolder *holder);
/* Releases one reference; frees buffer and holder when the last ref drops. */
void fx_z63_boot_pkg_release(FxZ63BootPkgHolder *holder);

#if FX_Z63_DEV_DIAG
void fx_z63_boot_pkg_note_status(uint32_t status, uint32_t bytes);
uint32_t fx_z63_boot_pkg_status(void);
uint32_t fx_z63_boot_pkg_bytes(void);
uint32_t fx_z63_boot_pkg_peak_bytes(void);
void fx_z63_boot_pkg_note_dirent(const uint8_t raw8[8]);
void fx_z63_boot_pkg_dirent_sample(uint8_t out8[8]);
#endif

/* Lightweight lock-free card I/O counters for LOADTIME/DIAG. */
typedef struct {
    uint32_t file_ops;
    uint32_t open_ops;
    uint32_t read_ops;
    uint32_t close_ops;
    uint32_t read_bytes;
    uint32_t dir_ops;
    uint32_t open_ms;
    uint32_t read_ms;
    uint32_t close_ms;
    uint32_t dir_ms;
} FxZ63CardIoStats;

enum {
    FX_Z63_IOP_PRECAP = 0u,
    FX_Z63_IOP_MENU = 1u,
    FX_Z63_IOP_COUNT = 2u,
};

#if FX_Z63_DEV_DIAG
void fx_z63_card_io_note(uint32_t kind, uint32_t bytes, uint32_t ms);
void fx_z63_card_io_stats(FxZ63CardIoStats *out);
void fx_z63_card_io_mark_phase(uint32_t phase);
int fx_z63_card_io_phase_stats(uint32_t phase, FxZ63CardIoStats *out);
#endif

/* Aggregate worker timing stats (first/last/max across all workers). */
typedef struct {
    uint32_t first_create_ms;
    uint32_t last_create_ms;
    uint32_t first_run_ms;
    uint32_t run_delay_max_ms;
    uint32_t first_load_done_ms;
    uint32_t last_load_done_ms;
    uint32_t first_enter_ms;
    uint32_t last_enter_ms;
    uint32_t open_max_ms;
    uint32_t read_max_ms;
    uint32_t close_max_ms;
    uint32_t admit_max_ms;
} FxZ63WorkerTimingStats;

#if FX_Z63_DEV_DIAG
void fx_z63_wt_note_create(uint32_t t_ms);
void fx_z63_wt_note_run(uint32_t t_create_ms, uint32_t t_run_ms);
void fx_z63_wt_note_op(uint32_t kind, uint32_t dur_ms);
void fx_z63_wt_note_load_done(uint32_t t_ms);
void fx_z63_wt_note_enter(uint32_t t_load_done_ms, uint32_t t_enter_ms);
void fx_z63_wt_stats(FxZ63WorkerTimingStats *out);
#endif

/* Loaded boot-package & directory metadata shared with boot_package_sync.c
 * so the background builder knows without re-scanning whether the package on
 * card already matches GATE.CFG and the current module set. */
typedef struct {
    uint32_t valid;
    uint32_t from_bak;
    uint32_t flags;
    uint64_t selection_mask;
    uint32_t source_count;
    uint32_t entry_count;
    uint32_t bytes;
    uint32_t dir_mod_count;
    uint32_t dir_phase;
    uint32_t dir_has_new;
    uint32_t dir_has_bak;
    uint8_t digest[32];
} FxZ63BootPkgMeta;

void fx_z63_boot_pkg_note_meta(const FxZ63BootPkgMeta *meta);
void fx_z63_boot_pkg_get_meta(FxZ63BootPkgMeta *out);

/* Compact copy of the verified FXMC01 menu declaration cache extracted from
 * BOOTPKG.BIN so unloaded plugins can expose generic toggle rows after the
 * full package buffer is released, and boot_package_sync can preserve entries
 * for plugins still present on card. */
void fx_z63_boot_pkg_menu_cache_set(const uint8_t *raw, uint32_t bytes);
const uint8_t *fx_z63_boot_pkg_menu_cache_get(uint32_t *bytes_out);
void fx_z63_boot_pkg_menu_cache_clear(void);

enum {
    FX_Z63_BPKG_SYNC_IDLE = 0u,
    FX_Z63_BPKG_SYNC_OK = 1u,
    FX_Z63_BPKG_SYNC_SKIPPED = 2u,
    FX_Z63_BPKG_SYNC_PENDING = 3u,
    FX_Z63_BPKG_SYNC_BUILDING = 4u,
    FX_Z63_BPKG_SYNC_ABORTED = 5u,
    FX_Z63_BPKG_SYNC_ERROR = 6u,
};

typedef struct {
    uint32_t status;
    uint32_t writes;
    uint32_t bytes;
    uint32_t peak_bytes;
} FxZ63BootPkgSyncStats;

#if FX_Z63_DEV_DIAG
void fx_z63_boot_pkg_sync_note(uint32_t status, uint32_t writes, uint32_t bytes, uint32_t peak);
void fx_z63_boot_pkg_sync_stats(FxZ63BootPkgSyncStats *out);
#endif

/* Per-card-operation latency histogram & first-12-op trace for LOADTIME.TXT.
 * Buckets (ms): <1, 1-4, 5-19, 20-49, 50-79, 80-119, 120-199, 200+. */
enum {
    FX_Z63_IO_HIST_BUCKETS = 8u,
    FX_Z63_IO_TRACE_SLOTS = 12u,
};

typedef struct {
    uint32_t kind;
    uint32_t ms;
    uint32_t bytes;
} FxZ63CardIoTraceEntry;

typedef struct {
    uint32_t hist[FX_Z63_IO_HIST_BUCKETS];
    uint32_t min_ms;
    uint32_t max_ms;
    uint32_t max_kind;
    uint32_t first_ms;
    uint32_t trace_count;
    FxZ63CardIoTraceEntry trace[FX_Z63_IO_TRACE_SLOTS];
} FxZ63CardIoDist;

#if FX_Z63_DEV_DIAG
void fx_z63_card_io_dist(FxZ63CardIoDist *out);
#endif

/* One-shot post-precap read-only probe calling stock FS directly (no wrapper,
 * no z63_boot_read, no io_note) to separate card/FILESRV latency from wrapper
 * or worker-priority overhead. slot 0 = attach/Loader thread (prio 20),
 * slot 1 = settings_worker thread (prio 33). */
typedef struct {
    uint32_t valid;
    uint32_t open_ms;
    uint32_t read_ms;
    uint32_t close_ms;
    uint32_t rc;
} FxZ63RawProbe;

#if FX_Z63_DEV_DIAG
void fx_z63_card_raw_probe_run(uint32_t slot, const char *path);
void fx_z63_card_raw_probe_get(uint32_t slot, FxZ63RawProbe *out);
#endif

#endif
