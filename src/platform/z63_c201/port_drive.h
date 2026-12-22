#ifndef FX_Z63_PORT_DRIVE_H
#define FX_Z63_PORT_DRIVE_H

#include <stdint.h>
#include "fenestra_weak.h"

/* The card the Loader started from. Everything of ours lives in the FENESTRA
 * folder of that card; the code keeps writing "A:\FENESTRA\..." and the file
 * wrappers change the letter. The other card is never tried, even when the
 * chosen one is taken out. */
FX_WEAK_DECL(char, fx_z63_boot_drive, (void));

static inline char z63_port_drive(void) {
    return FX_WEAK_HOOK_PRESENT(fx_z63_boot_drive) && fx_z63_boot_drive() == 'B' ? 'B' : 'A';
}

/* Sysc media events carry 0 for the CFexpress slot and 1 for the SD slot. */
static inline int z63_boot_slot(char drive, uint32_t slot) {
    return slot == (drive == 'B' ? 1u : 0u);
}

enum { Z63_PATH_SIZE = 320 };

/* Only A:\FENESTRA moves; DCIM and other stock paths stay as given. Returns 0
 * when the path does not fit. */
static inline const char *z63_route_path(char drive, const char *path, char *buf) {
    static const char root[] = "A:\\FENESTRA";
    uint32_t i;
    if (!path || drive != 'B') return path;
    for (i = 0u; i < sizeof(root) - 1u; ++i) {
        char c = path[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
        if (c != root[i]) return path;
    }
    if (path[i] && path[i] != '\\' && path[i] != '/') return path;
    buf[0] = drive;
    for (i = 1u; i < (uint32_t)Z63_PATH_SIZE; ++i) {
        buf[i] = path[i];
        if (!buf[i]) return buf;
    }
    return 0;
}

#endif
