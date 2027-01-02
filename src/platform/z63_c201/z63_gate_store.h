#ifndef FX_Z63_GATE_STORE_H
#define FX_Z63_GATE_STORE_H
#include "port_card_dma.h"
/* Shared storage for the switch bitmap and optional test-card preference.
 * The caller owns gate.saving. Never perform card I/O on the menu callback. */
static int replace_record(FxZ63FeatureState *fs, const uint8_t *rec, uint32_t bytes, int developer) {
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    if (fx_z63_port_master_on() && power_status_refuses(POWER_WRITE_SETTINGS)) {
        atomic_store(&fs->gate.save_error, 1u);
        return Z63_GATE_ERR_STORE;
    }
    char new_path[32], cfg_path[32];
    build_gate_path(new_path, developer ? "S_236BBD.DTP" : "GATE.NEW");
    build_gate_path(cfg_path, developer ? "S_236BBD.DEV" : "GATE.CFG");
    int32_t fd = fx_port_card_open(new_path, 0x301u, 0u);
    if (fd < 0 || fx_port_media_removed()) {
        atomic_store_explicit(&fs->gate.save_error, 1u, memory_order_release);
        atomic_store_explicit(&fs->gate.last_save_rc, (uint32_t)fd, memory_order_release);
        fs->gate.last_result = Z63_GATE_ERR_STORE;
        return Z63_GATE_ERR_STORE;
    }
    uint32_t done = 0u;
    fx_port_dma_clean_buf(rec, bytes);
    uint32_t wrc = FX_PORT_FN(FX_PORT_CARD_WRITE,
        uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(fd, rec, bytes, &done, 0);
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    uint32_t crc = FX_PORT_CLOSE_FILE(fd);
    if (wrc || crc || done != bytes) {
        atomic_store_explicit(&fs->gate.save_error, 1u, memory_order_release);
        atomic_store_explicit(&fs->gate.last_save_rc, wrc ? wrc : crc, memory_order_release);
        fs->gate.last_result = Z63_GATE_ERR_STORE;
        return Z63_GATE_ERR_STORE;
    }
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    /* A failed promotion can leave no file, even if the next choice matches the old one. */
    if (developer) atomic_store(&fs->gate.dev_disk, Z63_DEV_UNCERTAIN);
    else fs->gate.on_card_bytes = 0u;
    (void)fx_port_card_unlink(cfg_path);
    if (fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    uint32_t rrc = fx_port_card_rename(new_path, cfg_path);
    if (rrc) {
        atomic_store_explicit(&fs->gate.save_error, 1u, memory_order_release);
        atomic_store_explicit(&fs->gate.last_save_rc, rrc, memory_order_release);
        fs->gate.last_result = Z63_GATE_ERR_STORE;
        return Z63_GATE_ERR_STORE;
    }
    return Z63_GATE_OK;
}

#include "z63_dev_profile.h"

static int save_record(FxPortState *s, FxZ63FeatureState *fs) {
    if (!fx_z63_app_ready || !fx_z63_app_ready() || fx_port_media_removed()) return Z63_GATE_ERR_STORE;
    uint8_t rec[Z63_GATE_V7_BYTES] __attribute__((aligned(512)));
    int master_on = atomic_load_explicit(&fs->gate.master_on, memory_order_acquire) != 0u;
    /* A master or factory reset can remove the debug slot before its first tick.
     * Discover an existing record for saving only. This path never grants access. */
    if (atomic_load(&fs->gate.dev_choice) && atomic_load(&fs->gate.dev_checked) != Z63_DEV_CHECKED) {
        if (!atomic_load(&s->boot_settled)) {
            int old_master;
            uint64_t mask;
            if (!fx_z63_gate_record_decode(fs->gate.on_card, fs->gate.on_card_bytes, &old_master, &mask)
                && (mask & Z63_GATE_DEBUG_MODULE)) return Z63_GATE_ERR_STORE;
        } else {
            uint8_t disk = read_dev_choice(&fs->gate);
            if (disk == Z63_DEV_UNCERTAIN || fx_port_media_removed()) {
                atomic_store(&fs->gate.save_error, 1u);
                return Z63_GATE_ERR_STORE;
            }
            atomic_store(&fs->gate.dev_disk, disk);
            atomic_store(&fs->gate.dev_checked, Z63_DEV_CHECKED);
        }
    }
    /* Process a local revocation before writing unrelated changes. */
    if (save_dev_choice(fs, rec, master_on) != Z63_GATE_OK) return Z63_GATE_ERR_STORE;
    uint32_t bytes = encode_grants(fs, master_on, rec);
    if (fs->gate.on_card_bytes != bytes || memcmp(fs->gate.on_card, rec, bytes)) {
        if (replace_record(fs, rec, bytes, 0) != Z63_GATE_OK) return Z63_GATE_ERR_STORE;
        memcpy(fs->gate.on_card, rec, bytes);
        fs->gate.on_card_bytes = bytes;
    }
    atomic_store_explicit(&fs->gate.save_error, 0u, memory_order_release);
    fs->gate.last_result = Z63_GATE_OK;
    return Z63_GATE_OK;
}

#endif
