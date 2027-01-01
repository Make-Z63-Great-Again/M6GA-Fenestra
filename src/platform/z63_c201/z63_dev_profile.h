#ifndef FX_Z63_DEV_PROFILE_H
#define FX_Z63_DEV_PROFILE_H

/* A provisioned test card can remember the physical menu choice. This is
 * separate from FXGT, plugin masks and the USB transport. Both filenames are
 * protected by the existing S_236BBD.* rule in the Port and bridge WLM. */
typedef struct {
    char magic[8];
    uint32_t enabled, crc;
} Z63DevChoice;
_Static_assert(sizeof(Z63DevChoice) == 16u, "developer profile layout");

static int save_dev_choice(FxZ63FeatureState *fs, uint8_t *aligned, int master) {
    uint8_t disk = atomic_load(&fs->gate.dev_disk);
    uint8_t target = master ? atomic_load(&fs->gate.dev_choice) : Z63_DEV_OFF;
    if (!disk || !target || disk == target) return Z63_GATE_OK;
    Z63DevChoice record = { "FXDEV01", target == Z63_DEV_ON, 0u };
    record.crc = gate_crc32(&record, offsetof(Z63DevChoice, crc));
    memcpy(aligned, &record, sizeof(record));
    if (replace_record(fs, aligned, sizeof(record), 1) != Z63_GATE_OK) {
        atomic_store(&fs->gate.save_error, 1u);
        return Z63_GATE_ERR_STORE;
    }
    atomic_store(&fs->gate.dev_disk, target);
    return Z63_GATE_OK;
}

/* Only an explicitly provisioned test build may initialize a missing record.
 * Match the entire selected FXGT6 configuration. A pending rename, an I/O
 * error or a damaged preference must never re-enable a local revocation. */
static uint8_t test_card_default(FxZ63GateState *g) {
#ifdef FX_Z63_TEST_CARD_MASK
    uint8_t want[Z63_GATE_RECORD_BYTES];
    if (g->on_card_bytes != sizeof(want)) return Z63_DEV_NONE;
    int master = g->on_card[8] == 1u;
    if (!master && atomic_load(&g->dev_choice) != Z63_DEV_OFF) return Z63_DEV_NONE;
    if (fx_z63_gate_record_encode(master, FX_Z63_TEST_CARD_MASK, want) ||
        memcmp(want, g->on_card, sizeof(want))) return Z63_DEV_NONE;
    char path[32];
    build_gate_path(path, "S_236BBD.DTP");
    int32_t fd = fx_port_card_open(path, 0u, 0u);
    if (fx_port_media_removed()) return Z63_DEV_UNCERTAIN;
    if ((uint32_t)fd == UINT32_C(0x80000010)) return Z63_DEV_PRESET;
    if (fd < 0) return Z63_DEV_UNCERTAIN;
    (void)FX_PORT_CLOSE_FILE(fd);
#else
    (void)g;
#endif
    return Z63_DEV_NONE;
}

/* Serialized by gate.saving. A temporary file is never an authorization. */
static uint8_t read_dev_choice(FxZ63GateState *g) {
    char path[32];
    build_gate_path(path, "S_236BBD.DEV");
    int32_t fd = fx_port_card_open(path, 0u, 0u);
    if ((uint32_t)fd == UINT32_C(0x80000010) && !fx_port_media_removed()) return test_card_default(g);
    if ((uint32_t)fd == UINT32_C(0x80001001)) return Z63_DEV_NONE;
    if (fd < 0 || fx_port_media_removed()) return Z63_DEV_UNCERTAIN;
    uint8_t raw[sizeof(Z63DevChoice) + 1u];
    uint32_t done = 0u;
    uint32_t rc = fx_port_card_read_bounced(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                              fd, raw, sizeof(raw), &done);
    if (fx_port_media_removed()) return Z63_DEV_UNCERTAIN;
    uint32_t closed = FX_PORT_CLOSE_FILE(fd);
    if (rc || closed || fx_port_media_removed()) return Z63_DEV_UNCERTAIN;
    if (done != sizeof(Z63DevChoice)) return Z63_DEV_NONE;
    Z63DevChoice rec;
    memcpy(&rec, raw, sizeof(rec));
    if (memcmp(rec.magic, "FXDEV01", sizeof(rec.magic)) || rec.enabled > 1u ||
        rec.crc != gate_crc32(&rec, offsetof(Z63DevChoice, crc))) return Z63_DEV_NONE;
    return rec.enabled ? Z63_DEV_ON : Z63_DEV_OFF;
}

void fx_z63_dev_profile_poll(FxPortState *s) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || !atomic_load(&s->boot_settled) || !atomic_load(&fs->gate.booted) ||
        !fx_z63_app_ready || !fx_z63_app_ready() || fx_port_media_removed()) return;
    FxZ63GateState *g = &fs->gate;
    if (!atomic_load(&g->master_on) || atomic_load(&g->dev_checked) == Z63_DEV_CHECKED ||
        !(atomic_load(&g->enabled_mask) & Z63_GATE_DEBUG_MODULE) ||
        (atomic_load(&g->catalog_mask) & ~atomic_load(&g->next_mask) & Z63_GATE_DEBUG_MODULE) ||
        atomic_exchange(&g->saving, 1u)) return;
    uint8_t attempt = atomic_load(&g->dev_checked);
    if (!g->on_card_bytes || attempt == Z63_DEV_CHECKED) {
        atomic_store(&g->saving, 0u);
        return;
    }
    uint8_t disk = read_dev_choice(g);
    /* Retry transient card errors on the next normal tick, never a bad or absent file. */
    int retry = disk == Z63_DEV_UNCERTAIN && attempt == Z63_DEV_UNREAD;
    atomic_store(&g->dev_checked, retry ? Z63_DEV_RETRY : Z63_DEV_CHECKED);
    if (disk == Z63_DEV_NONE || disk == Z63_DEV_UNCERTAIN) {
        atomic_store(&g->saving, 0u);
        return;
    }
    atomic_store(&g->dev_disk, disk);
    uint8_t unset = Z63_DEV_NONE;
    uint8_t choice = disk == Z63_DEV_PRESET ? Z63_DEV_ON : disk;
    uint8_t initial = atomic_load(&g->master_on) ? choice : Z63_DEV_OFF;
    /* A local action that raced this read owns the decision. */
    if (atomic_compare_exchange_strong(&g->dev_choice, &unset, initial) && initial == Z63_DEV_ON) {
        if (atomic_load(&g->master_on) && !fx_port_media_removed()) {
            atomic_store(&g->dev_mode, 1u);
            if (atomic_load(&g->dev_choice) != Z63_DEV_ON || !atomic_load(&g->master_on))
                atomic_store(&g->dev_mode, 0u);
        }
    }
    if (atomic_load(&g->dev_choice) != disk) atomic_store(&g->dirty, 1u);
    atomic_store(&g->saving, 0u);
}

int fx_z63_gate_dev_menu(FxPortState *s, int on) {
    FxZ63FeatureState *fs = fx_z63_fs(s);
    if (!fs || (on && (!atomic_load(&fs->gate.master_on) || fx_port_media_removed())))
        return Z63_GATE_ERR_GATED;
    /* Only the physical menu changes a provisioned preference. Service and
     * debug requests never persist access through the plugin bitmap. */
    atomic_store(&fs->gate.dev_choice, on ? Z63_DEV_ON : Z63_DEV_OFF);
    int rc = fx_z63_gate_set_dev_mode(s, on);
    if (rc != Z63_GATE_OK) atomic_store(&fs->gate.dev_choice, Z63_DEV_OFF);
    if (atomic_load(&fs->gate.dev_disk) || atomic_load(&fs->gate.dev_checked) != Z63_DEV_CHECKED) {
        atomic_store(&fs->gate.dirty, 1u);
        if (fx_z63_wake_gate_writer) fx_z63_wake_gate_writer(s);
    }
    return rc;
}
#endif
