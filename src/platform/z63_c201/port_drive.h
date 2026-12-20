#ifndef FX_Z63_PORT_DRIVE_H
#define FX_Z63_PORT_DRIVE_H
#include <stdint.h>
#include <stdatomic.h>
#include "../../card_boot_native.h"

/* ABI 3 publishes the selected drive before entering BOOT. Never probe a
 * second card from Port, even if the selected card disappears. */
static inline char z63_decode_drive(uint32_t word) {
    if (word == (FX_BOOT_DRIVE_MAGIC | 'A')) return 'A';
    if (word == (FX_BOOT_DRIVE_MAGIC | 'B')) return 'B';
    return 0;
}
static inline char z63_port_drive(void) {
#ifdef FX_Z63_EMBEDDED
    return z63_decode_drive(atomic_load_explicit(
        (const _Atomic uint32_t *)(uintptr_t)FX_BOOT_DRIVE_ADDRESS, memory_order_acquire));
#else
    return 'A';
#endif
}
static inline int z63_boot_slot(char drive, uint32_t slot) {
    return (drive == 'A' && slot == 0u) || (drive == 'B' && slot == 1u);
}
enum { Z63_PATH_SIZE = 320 };
/* A:\FENESTRA is a logical namespace. Leave stock media paths alone. */
static inline const char *z63_route_path(char drive, const char *path, char *buf) {
    static const char root[] = "A:\\FENESTRA";
    if (!path || (drive != 'A' && drive != 'B')) return 0;
    if (drive == 'A') return path;
    unsigned i;
    for (i = 0; i < sizeof(root)-1u; ++i) {
        char c = path[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if (c != root[i]) return path;
    }
    if (path[i] && path[i] != '\\' && path[i] != '/') return path;
    buf[0] = drive;
    for (i = 1; i < Z63_PATH_SIZE; ++i) {
        buf[i] = path[i];
        if (!buf[i]) return buf;
    }
    return 0;
}
#endif
