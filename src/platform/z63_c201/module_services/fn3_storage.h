/* Private Fn3 card transaction. All callers hold the service lock. */
#ifndef FX_Z63_FN3_STORAGE_H
#define FX_Z63_FN3_STORAGE_H
#include "../../common/port_state.h"
#include "../../common/port_card_dma.h"
#include "core/power_status.h"
#include "fenestra_card_payload.h"

/* Never overwrite an externally replaced file, or recover an old enable
 * flag from a stray backup on boot. A missing primary always means off. */
static uint8_t loaded[FX_Z63_FN3_CFG_MAX_BYTES];
static uint32_t loaded_bytes;

/* Keep activation and DataService writes tied to a validated local record,
 * independently of the module's status claims. */
static int record_valid(const uint8_t *data, uint32_t size)
{
    if (size == 1u) return data[0] == '1' || data[0] == '0';
    if (size != 28u || memcmp(data, "FXF31\0\0", 8u) || data[8] > 1u ||
        (data[8] && !data[9]) || data[9] > 7u || data[10] || data[11]) return 0;
    uint32_t crc;
    memcpy(&crc, data + 24u, 4u);
    if (crc != ~fx_card_payload_crc32_step(UINT32_MAX, data, 24u)) return 0;
    for (uint32_t i = 0; i < 3u; ++i) {
        uint32_t value;
        memcpy(&value, data + 12u + 4u * i, 4u);
        if ((data[9] & (1u << i)) && !value_allowed(i, value)) return 0;
    }
    return 1;
}

static int record_enabled(const uint8_t *data, uint32_t size)
{
    return record_valid(data, size) && (size == 1u ? data[0] == '1' : data[8]);
}

static int cfg_authorizes(uint32_t slot, uint32_t value)
{
    return loaded_bytes == 28u && record_enabled(loaded, loaded_bytes) &&
           (loaded[9] & (1u << slot)) && !memcmp(&value, loaded + 12u + 4u * slot, 4u);
}

static int cfg_ready(void)
{
    return !fx_port_media_removed() && fxi_fn3_app_ready(0, 0u);
}

static int cfg_can_write(void)
{
    return cfg_ready() && fx_z63_service_master_allowed() &&
           !power_status_refuses(POWER_WRITE_SETTINGS);
}

static int missing_file(uint32_t rc)
{
    return rc == UINT32_C(0x80001001) || rc == UINT32_C(0x80000010);
}

static FxResult read_record(const char *path, uint8_t *out, uint32_t *size)
{
    _Alignas(512) uint8_t bounce[512];
    *size = 0u;
    if (!cfg_ready()) return FX_INTERRUPTED;
    int32_t fd = fx_port_card_open(path, 0u, 0u);
    if (!cfg_ready()) return FX_INTERRUPTED;
    if (fd < 0) return missing_file((uint32_t)fd) ? FX_EMPTY : FX_IO;
    FxResult result = FX_OK;
    for (;;) {
        uint32_t got = 0u;
        if (!cfg_ready()) return FX_INTERRUPTED;
        uint32_t rc = fx_port_card_read_aligned(FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn),
                                                  fd, bounce, FX_Z63_FN3_CFG_MAX_BYTES, &got);
        if (rc || got > FX_Z63_FN3_CFG_MAX_BYTES - *size) { result = FX_IO; break; }
        if (!got) break; /* A short read is not proof of a one-byte legacy flag. */
        memcpy(out + *size, bounce, got);
        *size += got;
    }
    if (!cfg_ready()) return FX_INTERRUPTED;
    if (FX_PORT_CLOSE_FILE(fd)) return FX_CLOSE;
    return cfg_ready() ? result : FX_INTERRUPTED;
}

static int matches_record(const char *path, const uint8_t *expected, uint32_t bytes)
{
    uint8_t data[FX_Z63_FN3_CFG_MAX_BYTES];
    uint32_t size;
    return bytes && read_record(path, data, &size) == FX_OK && size == bytes &&
           !memcmp(data, expected, size);
}

static int primary_current(void)
{
    char path[] = "A:\\" Z63_FN3_CFG_REL_PATH;
    path[0] = fx_port_active_drive();
    return matches_record(path, loaded, loaded_bytes);
}

static FxResult cfg_load_native(FxServiceReply *reply)
{
    char path[] = "A:\\" Z63_FN3_CFG_REL_PATH;
    path[0] = fx_port_active_drive();
    loaded_bytes = 0u;
    uint32_t size = 0u;
    FxResult rc = read_record(path, loaded, &size);
    if (rc != FX_OK) return rc;
    if (!record_valid(loaded, size)) return FX_INTEGRITY;
    if (size == 1u || loaded[8]) loaded_bytes = size;
    memcpy(reply->data, loaded, size);
    reply->bytes = size;
    return FX_OK;
}

static FxResult cfg_store_native(const FxZ63Fn3Ops *ops, uint32_t ops_set,
                                 const uint8_t *record, uint32_t bytes, uint32_t confirmed,
                                 FxZ63Fn3SaveDiag *diag)
{
    char cfg[] = "A:\\" Z63_FN3_CFG_REL_PATH;
    char tmp[] = "A:\\FENESTRA\\FN3.NEW";
    char bak[] = "A:\\FENESTRA\\FN3.BAK";
    cfg[0] = tmp[0] = bak[0] = fx_port_active_drive();
    diag->step = diag->bytes = 0u;
    if (bytes != 28u || !record_enabled(record, bytes)) return FX_ARGUMENT;
    if (!loaded_bytes) return FX_STATE;
    FxResult r = check_assignments(ops, ops_set, record, 1, confirmed);
    if (r != FX_OK) return r;
    if (!cfg_can_write()) return FX_INTERRUPTED;
    if (!matches_record(cfg, loaded, loaded_bytes)) return FX_STALE;
    if (!cfg_can_write()) return FX_INTERRUPTED;
    diag->step = 1u;
    int32_t fd = fx_port_card_open(tmp, 0x301u, 0u);
    if (!cfg_ready()) return FX_INTERRUPTED;
    if (fd < 0) return FX_IO;
    _Alignas(512) uint8_t data[512];
    memcpy(data, record, bytes);
    fx_port_dma_sync_buf(data, bytes);
    uint32_t rc = 1u, done = 0u;
    if (cfg_can_write()) {
        rc = FX_PORT_FN(FX_PORT_CARD_WRITE,
            uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(fd, data, bytes, &done, 0);
    }
    if (!cfg_ready()) return FX_INTERRUPTED;
    diag->bytes = done;
    if (FX_PORT_CLOSE_FILE(fd)) return FX_CLOSE;
    if (rc || done != bytes) return FX_IO;
    diag->step = 2u;
    uint32_t size = 0u;
    r = read_record(tmp, data, &size);
    if (r != FX_OK) return r;
    if (size != bytes || memcmp(data, record, size)) return FX_INTEGRITY;
    if (!matches_record(cfg, loaded, loaded_bytes)) return FX_STALE;
    diag->step = 3u;
    if (!cfg_can_write()) return FX_INTERRUPTED;
    rc = fx_port_card_unlink(bak);
    if (rc && !missing_file(rc)) return FX_IO;
    if (!cfg_can_write()) return FX_INTERRUPTED;
    if (fx_port_card_rename(cfg, bak))
        return matches_record(cfg, loaded, loaded_bytes) ? FX_IO : FX_STALE;
    diag->step = 4u;
    /* The primary or the assignment may have changed during the write. */
    if (!cfg_can_write()) return FX_STALE;
    int current = matches_record(bak, loaded, loaded_bytes) &&
                  check_assignments(ops, ops_set, record, 1, confirmed) == FX_OK;
    if (current) {
        if (read_record(cfg, data, &size) != FX_EMPTY || !cfg_can_write()) return FX_STALE;
        if (!fx_port_card_rename(tmp, cfg)) {
            if (!matches_record(cfg, record, bytes)) return FX_STALE;
            memcpy(loaded, record, bytes);
            loaded_bytes = bytes;
            diag->step = 0u;
            return FX_OK;
        }
    }
    /* Return the rotated version only into an empty path. A retry needs
     * proof that the original primary, not a replacement, is back. */
    if (!cfg_can_write() || read_record(cfg, data, &size) != FX_EMPTY || !cfg_can_write())
        return FX_STALE;
    if (fx_port_card_rename(bak, cfg)) return FX_STALE;
    return current && matches_record(cfg, loaded, loaded_bytes) ? FX_IO : FX_STALE;
}
#endif
