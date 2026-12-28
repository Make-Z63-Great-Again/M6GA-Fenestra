#ifndef FENESTRA_PORT_BOOTPKG_H
#define FENESTRA_PORT_BOOTPKG_H

#include "fenestra.h"
#include "fenestra_services.h"
#include "fenestra_file_observer.h"

#define FX_BOOTPKG_HEADER_BYTES      128u
#define FX_BOOTPKG_ENTRY_BYTES       128u
#define FX_BOOTPKG_NAME_BYTES        32u
#define FX_BOOTPKG_MAX_ENTRIES       64u
#define FX_BOOTPKG_MAX_BYTES         (4u * 1024u * 1024u)
#define FX_BOOTPKG_FLAG_MENU_CACHE   4u
#define FX_BOOTPKG_FLAG_FONT         8u
#define FX_BOOTPKG_MENU_HEADER_BYTES 24u
#define FX_BOOTPKG_MENU_ROW_BYTES    384u
#define FX_BOOTPKG_TRIGGER_OFFSET    380u
#define FX_BOOTPKG_NATIVE_MENU       1u
#define FX_BOOTPKG_DEV_USB           2u
#define FX_BOOTPKG_PIXEL_IDLE        3u
#define FX_BOOTPKG_USB_IDLE          4u
#define FX_BOOTPKG_SCENE             5u

typedef struct {
    char stem[FX_BOOTPKG_NAME_BYTES];
    char file[FX_MODULE_FILE_BYTES];
    uint32_t offset;
    uint32_t size;
    uint32_t flags;
    uint32_t mtime_kind;
    uint64_t mtime;
    uint8_t sha256[32];
} FxBootPkgEntry;

typedef struct FxBootPkg {
    uint8_t *raw;
    uint32_t raw_bytes, raw_offset, raw_pad;
    uint32_t preload_pad; /* Nonzero only for the immutable V2 body, before the current window. */
    uint64_t launch; /* V2 boot only. Demand loads read exactly the requested entry. */
    /* V1 batches sequential reads. V2 position counts bytes read, excluding seeks. */
    uint32_t window, position, buffered, consumed;
    uint8_t *bounce_raw;
    int32_t fd;
    FxFileObserver observer;
    FxCapacityClaim claim;
    uint32_t count;
    uint32_t flags;
    uint32_t menu_offset;
    uint32_t menu_bytes;
    uint32_t static_gates;
    uint32_t directory_bytes, asset_bytes, asset_offset, total_bytes, reads, seeks;
    const uint8_t *menu_rows; /* Verified FXMC02 rows, in entry order, until release. */
    uint8_t *directory;       /* Owned v2 prefix, separate from a worker's raw window. */
    uint8_t identity[32];
    FxBootPkgEntry entries[FX_BOOTPKG_MAX_ENTRIES];
} FxBootPkg;

struct FxPortState;
FxResult fx_port_match_retained(struct FxPortState *s, FxBootPkg *pkg, FxDiscoveredModule *dir);

/* Check the container identity and layout. Payloads are inspected when loaded.
 * Does not take ownership of raw; caller keeps raw alive while referencing entry data. */
FxResult fx_port_bootpkg_parse(const uint8_t *raw, uint32_t raw_bytes,
                               const uint8_t identity[32], FxBootPkg *out);

/* Return pointer to an entry's byte-exact .wlm payload inside pkg->raw. */
const uint8_t *fx_port_bootpkg_entry_data(const FxBootPkg *pkg, uint32_t index,
                                          uint32_t *size_out);

FxResult fx_port_preflight_header(const uint8_t *header, uint32_t available, uint32_t size,
                                  const uint8_t identity[32], uint64_t capabilities,
                                  FxDiscoveredModule *out);

/* Build an FxDiscoveredModule from a validated BOOTPKG entry using header-only preflight.
 * EL0 modules are unpinned. Native entries keep their package digest. */
FxResult fx_port_bootpkg_preflight(const FxBootPkg *pkg, uint32_t index,
                                   const uint8_t identity[32], uint64_t capabilities,
                                   FxDiscoveredModule *out);

/* Populate a memory-backed FxModuleDirectory returning entry bytes from pkg->raw. */
void fx_port_bootpkg_mem_io(const FxBootPkg *pkg, FxModuleDirectory *io);

/* After APP_READY, read BOOTPKG.BIN or the legacy module-directory copy.
 * Never enumerate loose files after FX_INTERRUPTED, FX_CLOSE or static_gates.
 * V2 load validates only the directory. No entry is staged until advance. */
FxResult fx_port_bootpkg_load(FxBootPkg *out, const uint8_t identity[32],
                              FxFileObserver observer);

/* Boot only, after switch selection. Advance still verifies each selected window. */
FxResult fx_port_bootpkg_preload(FxBootPkg *pkg);
/* Release preload body and reopen for sparse reads (e.g. on FX_BUDGET). */
FxResult fx_port_bootpkg_drop_preload(FxBootPkg *pkg);

/* Reopen the same static package without initiating a new boot or loose discovery. */
FxResult fx_port_bootpkg_reopen(FxBootPkg *out, const uint8_t identity[32], FxFileObserver observer,
                                const uint8_t expected[FX_BOOTPKG_HEADER_BYTES]);
/* Explicit request only. UPDATE.BIN never participates in startup or loose discovery. */
FxResult fx_port_bootpkg_update(FxBootPkg *out, const uint8_t identity[32], FxFileObserver observer);

#ifdef FX_Z63_SHUTDOWN_CLEANUP
FxResult fx_port_bootpkg_selected(FxBootPkg *, struct FxPortState *, uint32_t index, int updated,
                                  FxDiscoveredModule *entry);
#endif

/* Do not advance while any worker still reads the current window. Finish closes
 * the reader without invalidating the last window, including on cancellation. */
FxResult fx_port_bootpkg_advance(FxBootPkg *pkg, uint32_t index);
FxResult fx_port_bootpkg_finish(FxBootPkg *pkg);
/* Staging only. Verify the final 32 directory bytes against the asset before publication. */
FxResult fx_port_bootpkg_read_asset(FxBootPkg *pkg, uint8_t *dst, uint32_t bytes);

/* Release owned storage. Keep static_gates even on failure to forbid fallback. */
void fx_port_bootpkg_release(FxBootPkg *pkg);

/* Shared card directory & bounced read helpers (used by fallback path in port_loader.c). */
typedef struct {
    int32_t fd;
    FxFileObserver observer;
    uint8_t *bounce;
    uint32_t bounce_cap;
} FxPortCardDir;

uint32_t fx_port_card_read_loop(int32_t fd, uint8_t *out, uint32_t target, uint32_t *bytes,
                                uint32_t max_calls, uint8_t *bounce, uint32_t bounce_cap);
int fx_port_same_file_name(const char *a, const char *b);
FxResult fx_port_card_module_read(void *context, const char *file, uint8_t *out,
                                  uint32_t capacity, uint32_t *bytes);
void fx_port_card_dir_io(FxPortCardDir *dir, FxModuleDirectory *io);
FxResult fx_port_read_plugin(FxFileObserver observer, const char *file, uint32_t bytes, uint8_t **out);

#endif
