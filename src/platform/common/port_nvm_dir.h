#ifndef FX_PORT_NVM_DIR_H
#define FX_PORT_NVM_DIR_H

#include "fenestra.h"
#include "fenestra_load_sequence.h"
#include "fenestra_port_card_shim.h"
#include "port_media.h"

extern int fx_card_port_boot_aborted(void);

/* Only a completed empty enumeration can replace the per-block A/B probes. */
static inline FxResult fx_port_shadow_dir(char drive, const char tag[7], uint64_t *open_ticks) {
    char path[] = "A:\\FENESTRA\\NVM\\000000";
    path[0] = drive;
    for (unsigned i = 0; i < 6u; ++i) path[sizeof(path) - 7u + i] = tag[i];
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    int32_t fd = -1;
    uint64_t start = fx_load_ticks_now();
    uint32_t error = fx_port_card_dir_open(path, &fd);
    if (open_ticks) *open_ticks += fx_load_ticks_now() - start;
    if (error || fd < 0) return FX_IO;
    FxResult result = FX_OK;
    for (unsigned i = 0; i < 3u; ++i) {
        if (fx_card_port_boot_aborted()) { result = FX_INTERRUPTED; break; }
        uint8_t entry[0x220] __attribute__((aligned(8))) = {0};
        uint32_t rc = fx_port_card_dir_next(fd, entry);
        if (rc == UINT32_C(0x80000030)) { result = FX_EMPTY; break; }
        if (rc) { result = FX_IO; break; }
        char name[4];
        fx_port_decode_module_dirent_name(entry, name, sizeof(name));
        if (name[0] != '.' || (name[1] && (name[1] != '.' || name[2]))) break;
    }
    if (fx_port_media_removed()) return FX_INTERRUPTED;
    if (((uint32_t (*)(int32_t))(uintptr_t)FX_PORT_CARD_DIR_CLOSE)(fd)) return FX_CLOSE;
    return result;
}
#endif
