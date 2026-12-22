#ifndef FENESTRA_Z63_SAVE_DIAG_H
#define FENESTRA_Z63_SAVE_DIAG_H

#include <stdint.h>

extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t, uint32_t *, void *);
extern uint32_t fx_z63_journal_native_remove(const char *);
extern uint32_t fx_z63_pixel_card_rename(const char *, const char *);

#if defined(__aarch64__)
#include "fenestra_memory.h"
#include "../../card_boot_native.h"
#endif

#define FX_Z63_WRITE_ATTR 0x20u

typedef struct {
    uint32_t step;
    uint32_t rc;
    uint32_t bytes;
    uint32_t age_ms; /* ms since boot at the last successful store */
} FxZ63SaveDiag;

/* Stock never rewrites a config file in place: it deletes the old entry and
 * creates a new one (open 0x302), so the directory entry and clusters go
 * through the create-commit path on close. Opening an existing file with
 * 0x301 and overwriting it left the data in the file-service cache only, so
 * the readback passed and the card kept the old bytes after a power cycle.
 * diag steps: 1 not mounted, 2 open, 3 write, 4 close, 5 readback,
 * 9 remove old, 10 rename, 11 another save still running, 12 held because
 * the battery is empty, 0 ok. */
#if defined(__aarch64__)
#include "fenestra_weak.h"
FX_WEAK_DECL(int, fx_z63_power_refuses_settings, (void));
extern _Atomic uint32_t fx_z63_cfg_busy; /* fenestra_gate.c */
static inline int cfg_store_locked(const char *path, const void *data, uint32_t bytes,
                            FxZ63SaveDiag *diag)
{
    char temp[160];
    size_t length = 0u;
    while (path[length] && length < sizeof(temp) - 5u)
        ++length;
    if (bytes > 256u) {
        diag->step = 3u;
        diag->rc = 0u;
        diag->bytes = bytes;
        return -1;
    }
    if (length == 0u || path[length]) {
        diag->step = 2u;
        diag->rc = 0u;
        return -1;
    }
    /* Keep the temp filename valid 8.3 (e.g. GATE.CFG -> GATE.NEW) so both
     * FAT32 and exFAT accept it without double-extension rejection. */
    size_t base = length;
    for (size_t i = length; i > 0u; --i) {
        if (path[i - 1u] == '\\' || path[i - 1u] == '/') break;
        if (path[i - 1u] == '.') { base = i - 1u; break; }
    }
    if (base + 5u > sizeof(temp)) {
        diag->step = 2u;
        diag->rc = 0u;
        return -1;
    }
    memcpy(temp, path, base);
    memcpy(temp + base, ".NEW", 5u);
    diag->rc = 0u;
    diag->bytes = 0u;
    /* A leftover temp means an earlier save died between create and rename. */
    (void)fx_z63_journal_native_remove(temp);
    diag->step = 2u;
    int32_t fd = fx_z63_journal_native_open(temp, 0x302u, 0u);
    if (fd < 0) {
        diag->rc = (uint32_t)fd;
        return -1;
    }
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, data, bytes, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    diag->bytes = written;
    if (rc != 0u || written != bytes) {
        diag->step = 3u;
        diag->rc = rc;
        (void)fx_z63_journal_native_remove(temp);
        return -1;
    }
    if (closed != 0u) {
        diag->step = 4u;
        diag->rc = closed;
        (void)fx_z63_journal_native_remove(temp);
        return -1;
    }
    /* Verify the temp from the card before it replaces the live config. */
    diag->step = 5u;
    fd = fx_card_boot_open(0, temp, FX_TEXT_READ);
    if (fd < 0) {
        diag->rc = (uint32_t)fd;
        (void)fx_z63_journal_native_remove(temp);
        return -1;
    }
    uint8_t verify[257];
    uint32_t total = 0u;
    /* One extra byte proves the temp holds exactly the record. */
    while (total < bytes + 1u) {
        uint32_t chunk = 0u;
        rc = fx_card_boot_read_native(0, fd, verify + total,
                                      bytes + 1u - total, &chunk);
        if (rc != 0u || chunk == 0u)
            break;
        total += chunk;
    }
    closed = fx_card_boot_close(0, fd);
    int exact = total == bytes && memcmp(verify, data, bytes) == 0;
    if (rc != 0u || !exact) {
        diag->step = 6u;
        diag->rc = rc;
        diag->bytes = total;
        (void)fx_z63_journal_native_remove(temp);
        return -1;
    }
    if (closed != 0u) {
        diag->step = 7u;
        diag->rc = closed;
        diag->bytes = total;
        (void)fx_z63_journal_native_remove(temp);
        return -1;
    }
    diag->step = 9u;
    rc = fx_z63_journal_native_remove(path);
    /* The very first save has no old file: Nikon answers "missing". For any
     * other status stop only if the old file is still there. */
    if (rc != 0u && rc != UINT32_C(0x80000010)) {
        fd = fx_card_boot_open(0, path, FX_TEXT_READ);
        if (fd >= 0) {
            (void)fx_card_boot_close(0, fd);
            diag->rc = rc;
            (void)fx_z63_journal_native_remove(temp);
            return -1;
        }
    }
    diag->step = 10u;
    rc = fx_z63_pixel_card_rename(temp, path);
    if (rc != 0u) {
        diag->rc = rc;
        /* The live config is gone; put the verified temp back under its name. */
        (void)fx_z63_pixel_card_rename(temp, path);
        return -1;
    }
    diag->step = 0u;
    diag->rc = 0u;
    diag->age_ms = (uint32_t)fx_card_boot_clock_ms(0);
    return 0;
}

/* One save at a time: two threads saving the same file share its .NEW name,
 * and one would remove or rename what the other just wrote. */
static inline int fx_z63_cfg_store(const char *path, const void *data, uint32_t bytes,
                                   FxZ63SaveDiag *diag)
{
    uint32_t idle = 0u;
    if (FX_WEAK_HOOK_PRESENT(fx_z63_power_refuses_settings) && fx_z63_power_refuses_settings()) {
        diag->step = 12u;
        diag->rc = 0u;
        return -1;
    }
    for (uint32_t t = 0u; !atomic_compare_exchange_strong_explicit(&fx_z63_cfg_busy, &idle, 1u,
             memory_order_acquire, memory_order_relaxed); t += 5u, idle = 0u)
        if (t >= 1000u || fx_card_boot_wait_ms(0, 5u) != FX_OK) {
            diag->step = 11u;
            diag->rc = 0u;
            return -1;
        }
    const int result = cfg_store_locked(path, data, bytes, diag);
    atomic_store_explicit(&fx_z63_cfg_busy, 0u, memory_order_release);
    return result;
}
#else
/* Host fixtures model one flat file and no rename; keep the plain
 * open/write/close path there so the existing step 1-8 fault cases hold. */
static inline int fx_z63_cfg_store(const char *path, const void *data, uint32_t bytes,
                            FxZ63SaveDiag *diag)
{
    extern uint32_t fx_card_boot_close(void *, int32_t);
    extern uint64_t fx_card_boot_clock_ms(void *);
    diag->rc = 0u;
    diag->bytes = 0u;
    diag->step = 2u;
    int32_t fd = fx_z63_journal_native_open(path, 0x301u, FX_Z63_WRITE_ATTR);
    if (fd < 0) {
        diag->rc = (uint32_t)fd;
        return -1;
    }
    uint32_t written = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, data, bytes, &written, 0);
    uint32_t closed = fx_card_boot_close(0, fd);
    diag->bytes = written;
    if (rc != 0u || written != bytes) {
        diag->step = 3u;
        diag->rc = rc;
        return -1;
    }
    if (closed != 0u) {
        diag->step = 4u;
        diag->rc = closed;
        return -1;
    }
    diag->step = 0u;
    diag->age_ms = (uint32_t)fx_card_boot_clock_ms(0);
    return 0;
}
#endif

#endif
