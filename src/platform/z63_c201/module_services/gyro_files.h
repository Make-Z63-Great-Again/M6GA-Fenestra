/* Private to gyro_ops.c. Validate paths and bind each temporary to the
 * oldest clip before accepting any writes or handing out a descriptor. */
#ifndef FX_Z63_GYRO_FILES_H
#define FX_Z63_GYRO_FILES_H

static int matches_sidecar(const char *movie, const char *path, const char *ext, uint32_t bytes)
{
    if (!path_ok(path)) return 0;
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && movie[n]) ++n;
    if (n <= 4u || n >= FX_Z63_GYRO_PATH_BYTES || n - 4u + bytes > FX_Z63_GYRO_PATH_BYTES)
        return 0;
    uint32_t stem = n - 4u;
    return movie[stem - 1u] != '/' && movie[stem - 1u] != '\\' &&
           !memcmp(movie, path, stem) && !memcmp(path + stem, ext, bytes);
}

static GyroTemp *owned_temp(const char *path)
{
    const char *suffix = csv.format ? ".gct" : ".tmp";
    if (csv.path[0] && matches_sidecar(csv.path, path, suffix, sizeof(".tmp"))) return &csv;
    if (raw.path[0] && matches_sidecar(raw.path, path, raw.motion ? ".gvt" : ".grt", sizeof(".grt"))) return &raw;
    return 0;
}

/* A confirmed packet prefix can be recovered even when the final header,
 * close or rename failed. Never remove such a file through RELEASE. */
static int recoverable(const GyroTemp *temp)
{
    return temp->written && (live || (temp->offered && temp->written == temp->expected));
}

static void retire_file(GyroTemp *temp, int keep)
{
    if (!temp->path[0]) return;
    if (temp->fd != GYRO_OPEN_FD_NONE && fx_z63_app_ready() && !fxi_gyro_media_removed() &&
        atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire))
        (void)fxi_gyro_card_close((int32_t)temp->fd);
    if (!keep && fx_z63_app_ready() && !fxi_gyro_media_removed() && atomic_load(&fxi_gyro.app_ready)) {
        for (unsigned i = 0; i < 3; ++i) {
            if (!fxi_gyro_card_remove(temp->path)) break;
            if (fxi_gyro_media_removed()) break;
        }
    }
    temp->fd = GYRO_OPEN_FD_NONE;
    temp->path[0] = 0;
}

static void discard_file(GyroTemp *temp)
{
    retire_file(temp, 0);
}

void fxi_gyro_finish_file(void)
{
    retire_file(&raw, recoverable(&raw));
    retire_file(&csv, recoverable(&csv));
    export_stage = live = live_csv_error = 0u;
}

static FxResult open_sidecar(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroFileOpen file;
    if (request->bytes != sizeof(file)) return FX_ARGUMENT;
    memcpy(&file, request->data, sizeof(file));
    if (!path_ok(file.path) || file.flags != FX_Z63_GYRO_OPEN_FLAGS || file.attributes)
        return FX_ARGUMENT;
    if (!fxi_gyro_stream_try()) return FX_BUSY;
    uint32_t id;
    int finished = fxi_gyro_clip_finished(&id);
    const GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    GyroTemp *temp = 0;
    uint32_t motion = 0u, format = 0u;
    if (finished && slot->samples && slot->tick_hz && fxi_gyro_movie_name(slot->path)) {
        if (export_stage && export_clip == id &&
            matches_sidecar(slot->path, file.path, ".gct", sizeof(".gct"))) {
            temp = &csv;
            format = slot->compensate_vr ? 2u : 1u;
        }
        if (matches_sidecar(slot->path, file.path, ".tmp", sizeof(".tmp"))) temp = &csv;
        if (matches_sidecar(slot->path, file.path, ".grt", sizeof(".grt"))) temp = &raw;
        if (matches_sidecar(slot->path, file.path, ".gvt", sizeof(".gvt"))) {
            temp = &raw;
            motion = 1u;
        }
    }
    uint32_t dropped = temp ? atomic_load(&slot->dropped) : 0u;
    uint32_t expected = temp ? atomic_load_explicit(&slot->samples, memory_order_relaxed) : 0u;
    fxi_gyro_stream_give();
    if (!temp) return FX_ARGUMENT;
    if (power_status_refuses(POWER_WRITE_FILE)) return live ? FX_BUSY : FX_INTERRUPTED;
    if (live) {
        if (!temp->path[0] || temp->clip != id || temp->failed ||
            temp->fd == GYRO_OPEN_FD_NONE || temp->written != expected ||
            temp->format != format || motion || !matches_sidecar(temp->path, file.path,
                format ? ".gct" : ".grt", 5u)) return FX_IO;
        temp->expected = expected;
        temp->dropped = dropped;
        temp->offered = temp->wrote = format != 0u;
        export_stage = 0u;
        reply->value[0] = temp->fd;
        reply->value[1] = expected;
        return FX_OK;
    }
    if (temp->path[0]) return FX_BUSY;
    int32_t fd = fxi_gyro_card_open(file.path, file.flags, file.attributes);
    reply->value[0] = (uint32_t)fd;
    if (fd >= 0) {
        memcpy(temp->path, file.path, sizeof(temp->path));
        if (format || temp == &raw) export_stage = 0u;
        temp->remove_tries = 0u;
        temp->format = format;
        temp->dropped = dropped;
        temp->motion = motion;
        temp->clip = id;
        temp->expected = expected;
        temp->written = temp->offered = 0u;
        temp->wrote = temp->failed = 0u;
        temp->fd = (uint32_t)fd;
    }
    return FX_OK;
}

#endif
