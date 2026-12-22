#ifndef FENESTRA_Z63_BOOT_PACKAGE_SYNC_H
#define FENESTRA_Z63_BOOT_PACKAGE_SYNC_H

#include <stdint.h>
#include "port.h"

/* Background streaming boot-package generator and synchronizer (v2).
 *
 * Safety invariants:
 *   - Never writes before APP_READY.
 *   - Never runs on the UI thread (called only from settings_worker).
 *   - Never runs during recording, burst, media removal, or shutdown.
 *   - Streams through a temporary 4 KiB buffer (released immediately after),
 *     leaving resident heap_reserved unchanged.
 *   - Verifies BOOTPKG.NEW by streaming SHA-256 before swapping:
 *     remove(.BAK) -> rename(.BIN, .BAK) -> rename(.NEW, .BIN).
 *   - Never waits on shutdown: aborts between chunks and retries next boot.
 *   - Skips writing when BOOTPKG.BIN already matches the card and GATE.CFG. */

/* Notifies the synchronizer that GATE.CFG state is known or changed.
 * Coalesces rapid menu toggles with a debounce window before rebuilding. */
void fx_z63_boot_pkg_sync_notify(const FxZ63PortState *port);

/* The same, after a plugin file itself was replaced: the selection and the file
 * count may be unchanged, so the package is rebuilt and compared by content. */
void fx_z63_boot_pkg_sync_refresh(const FxZ63PortState *port);
/* 1 while a change still waits to be written and a write can still happen. */
int fx_z63_boot_pkg_sync_waiting(void);

/* Polled periodically from fx_z63_startup_maintenance (settings_worker). */
void fx_z63_boot_pkg_sync_poll(FxZ63PortState *port);

/* Pure selector helper exposed for host tests: returns 1 if module id should
 * be packed under (master_on, enabled_mask), 0 if it is a disabled static-menu
 * feature that may safely be omitted from BOOTPKG.BIN. */
int fx_z63_boot_pkg_should_include(const char *id, int master_on, uint64_t enabled_mask);

#endif
