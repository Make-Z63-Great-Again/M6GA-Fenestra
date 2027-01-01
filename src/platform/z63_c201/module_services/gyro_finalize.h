/* Private to gyro_ops.c. A normal owner DETACH may arrive after the
 * recorder stopped but before the next EL0 poll. Use only the existing
 * live pair, and never turn an active or unverified prefix into a take. */
#ifndef FX_Z63_GYRO_FINALIZE_H
#define FX_Z63_GYRO_FINALIZE_H

static int finalize_allowed(void)
{
    return fx_z63_app_ready() && atomic_load(&fxi_gyro.app_ready) &&
        fxi_gyro_allowed() && !fxi_gyro_media_removed() &&
        !power_status_refuses(POWER_WRITE_FILE);
}

static int finalize_closed_file(GyroTemp *file, const char *suffix)
{
    char dst[FX_Z63_GYRO_PATH_BYTES] = {0};
    uint32_t len = 0;
    while (len < sizeof(dst) && file->path[len]) ++len;
    if (len < 5u || len + 2u > sizeof(dst) || !file->wrote || file->failed ||
        file->written != file->expected || !finalize_allowed()) return 0;
    memcpy(dst, file->path, len - 4u);
    memcpy(dst + len - 4u, suffix, 6u);
    if (!matches_sidecar(file->path, dst, suffix, 6u)) return 0;
    if (file->fd != GYRO_OPEN_FD_NONE) {
        int32_t fd = (int32_t)file->fd;
        file->fd = GYRO_OPEN_FD_NONE;
        if (fxi_gyro_card_close(fd)) {
            file->failed = 1u;
            return 0;
        }
    }
    if (!finalize_allowed() || fxi_gyro_card_rename(file->path, dst)) return 0;
    file->path[0] = 0;
    return 1;
}

void fxi_gyro_finalize_pending(void)
{
    if (!live || raw.failed || !raw.written || !finalize_allowed() || !fxi_gyro_stream_try()) return;
    uint32_t id;
    int stopped = fxi_gyro_clip_finished(&id);
    struct {
        char magic[8];
        FxZ63GyroClipMeta meta;
        FxZ63GyroClipTiming timing;
    } h = {0};
    memcpy(h.magic, "M6GAGRY2", 8u);
    _Static_assert(sizeof(h) == 144u, "GRAW2 header size");
    if (stopped && id == raw.clip) {
        fill_clip_meta(id, &h.meta);
        fxi_gyro_clip_timing(id, &h.timing);
    }
    fxi_gyro_stream_give();
    if (!h.meta.samples || !h.meta.tick_hz || h.timing.id != id ||
        !(h.timing.flags & FX_Z63_GYRO_TIMING_SAMPLES) || h.timing.tick_hz != h.meta.tick_hz ||
        h.timing.first_ticks != h.meta.start_ticks || h.timing.last_ticks < h.timing.first_ticks ||
        h.timing.last_ticks - h.timing.first_ticks != h.meta.duration_ticks) return;
    if (raw.path[0]) {
        if (!raw.wrote) {
            if (raw.fd == GYRO_OPEN_FD_NONE) return;
            for (unsigned n = 0; n < GYRO_LIVE_BATCHES && raw.written < h.meta.samples; ++n) {
                uint32_t left;
                if (!finalize_allowed() || live_batch(NULL, &left) != FX_OK) return;
            }
            if (raw.written != h.meta.samples || patch_live_header(&h)) return;
            raw.expected = raw.written;
            raw.wrote = 1u;
        }
        if (raw.written != h.meta.samples || !finalize_closed_file(&raw, ".graw")) return;
    }
    if (csv.path[0] && !h.meta.dropped && !live_csv_error && csv.clip == id &&
        csv.written == h.meta.samples && csv.written >= 2u) {
        csv.expected = csv.written;
        csv.wrote = 1u;
        (void)finalize_closed_file(&csv, ".gcsv");
    }
}

#endif
