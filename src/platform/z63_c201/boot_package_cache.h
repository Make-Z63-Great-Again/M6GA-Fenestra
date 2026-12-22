#ifndef FENESTRA_Z63_BOOT_PACKAGE_CACHE_H
#define FENESTRA_Z63_BOOT_PACKAGE_CACHE_H

#include <stdint.h>
#include <stdatomic.h>
#include "fenestra_boot_package.h"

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
} FxZ63BootPkgHolder;

/* Creates a holder owning buffer[0..bytes) with refcount 1. Records peak RAM. */
FxZ63BootPkgHolder *fx_z63_boot_pkg_create(uint8_t *buffer, uint32_t bytes, const FxBootPackage *parsed);
void fx_z63_boot_pkg_retain(FxZ63BootPkgHolder *holder);
/* Releases one reference; frees buffer and holder when the last ref drops. */
void fx_z63_boot_pkg_release(FxZ63BootPkgHolder *holder);

void fx_z63_boot_pkg_note_status(uint32_t status, uint32_t bytes);
uint32_t fx_z63_boot_pkg_status(void);
uint32_t fx_z63_boot_pkg_bytes(void);
uint32_t fx_z63_boot_pkg_peak_bytes(void);
void fx_z63_boot_pkg_note_dirent(const uint8_t raw8[8]);
void fx_z63_boot_pkg_dirent_sample(uint8_t out8[8]);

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

void fx_z63_card_io_note(uint32_t kind, uint32_t bytes, uint32_t ms);
void fx_z63_card_io_stats(FxZ63CardIoStats *out);
void fx_z63_card_io_mark_phase(uint32_t phase);
int fx_z63_card_io_phase_stats(uint32_t phase, FxZ63CardIoStats *out);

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

void fx_z63_wt_note_create(uint32_t t_ms);
void fx_z63_wt_note_run(uint32_t t_create_ms, uint32_t t_run_ms);
void fx_z63_wt_note_op(uint32_t kind, uint32_t dur_ms);
void fx_z63_wt_note_load_done(uint32_t t_ms);
void fx_z63_wt_note_enter(uint32_t t_load_done_ms, uint32_t t_enter_ms);
void fx_z63_wt_stats(FxZ63WorkerTimingStats *out);

#endif
