/* Included by gyro_ops.c. One producer ring, one service consumer.
 * The oldest clip owns the temporary pair until RELEASE. A live poll
 * consumes only a bounded batch and leaves one row of lookahead. */
#ifndef FX_Z63_GYRO_LIVE_H
#define FX_Z63_GYRO_LIVE_H

static int live_seek(uint32_t fd, uint64_t offset)
{
#if defined(__aarch64__) && defined(FX_FREESTANDING)
    typedef uint32_t (*Seek)(int32_t, int64_t, uint32_t, uint64_t *);
    uint64_t pos = UINT64_MAX;
    return !fxi_gyro_media_removed() &&
        ((Seek)(uintptr_t)Z63_GYRO_CARD_SEEK_FN)((int32_t)fd, (int64_t)offset, 0, &pos) && pos == offset;
#else
    (void)fd; (void)offset;
    return 0;
#endif
}

static int live_write(GyroTemp *file, uint32_t bytes)
{
    uint32_t done = 0u;
    return !fxi_gyro_card_write((int32_t)file->fd, fxi_gyro_bounce, bytes, &done) && done == bytes;
}

static int live_open(GyroTemp *file, const char *movie, uint32_t id, uint32_t format)
{
    uint32_t n = 0;
    while (n < sizeof(file->path) && movie[n]) ++n;
    if (n < 5u || n >= sizeof(file->path) || !fxi_gyro_movie_name(movie)) return 0;
    char path[FX_Z63_GYRO_PATH_BYTES] = {0};
    memcpy(path, movie, n - 4u);
    memcpy(path + n - 4u, format ? ".gct" : ".grt", 5u);
    if (!path_ok(path)) return 0;
    int32_t fd = fxi_gyro_card_open(path, FX_Z63_GYRO_OPEN_FLAGS, 0u);
    if (fd < 0) return 0;
    memset(file, 0, sizeof(*file));
    memcpy(file->path, path, sizeof(path));
    file->fd = (uint32_t)fd;
    file->clip = id;
    file->format = format;
    return 1;
}

/* No card call under the capture lock. Keep the last completed row in
 * window_rows[0] for the centred derivative across calls and ring wraps. */
#define GYRO_LIVE_BATCHES 4u
static FxResult live_batch(FxServiceReply *reply, uint32_t *remaining)
{
    *remaining = 0u;
    if (!fxi_gyro_stream_try()) return FX_BUSY;
    uint32_t id;
    int stopped = fxi_gyro_clip_finished(&id);
    GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    uint32_t total = atomic_load(&slot->samples);
    uint32_t lost = atomic_load(&slot->dropped);
    uint32_t format = slot->compensate_vr ? 2u : 1u;
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    if (!ring->packets || (!live && (stopped || total < 512u || !slot->path[0] ||
        raw.path[0] || csv.path[0])) || (live && (raw.failed || raw.written == total))) {
        FxResult rc = stopped && reply ? op_clip_get(&(FxServiceRequest){0}, reply) : FX_OK;
        fxi_gyro_stream_give();
        return rc;
    }
    uint32_t pos = live ? raw.written : 0u;
    if (pos > total || (live && raw.clip != id)) {
        fxi_gyro_stream_give();
        return FX_INTEGRITY;
    }
    uint32_t left = total - pos;
    if (!stopped && left <= FX_Z63_GYRO_DRAIN_ROWS) {
        fxi_gyro_stream_give();
        return FX_OK;
    }
    uint32_t count = left < FX_Z63_GYRO_DRAIN_ROWS ? left : FX_Z63_GYRO_DRAIN_ROWS;
    uint32_t tail = atomic_load(&ring->tail);
    uint32_t avail = (atomic_load(&ring->head) + GYRO_PACKET_CAP - tail) % GYRO_PACKET_CAP;
    const GyroPacketSlot *items = (const void *)atomic_load(&ring->items);
    int valid = items && left <= avail && (!live || raw.clip == id);
    char movie[FX_Z63_GYRO_PATH_BYTES];
    if (!live) memcpy(movie, slot->path, sizeof(movie));
    /* The service lease pins the ring. Only this consumer advances tail,
     * so the producer cannot reuse these slots while we copy them. */
    fxi_gyro_stream_give();
    for (uint32_t i = 0; valid && i < count + (count < left); ++i) {
        const GyroPacketSlot *p = &items[(tail + i) % GYRO_PACKET_CAP];
        valid = p->clip == id;
        window_rows[i + 1u] = p->wire;
    }
    if (!valid) return FX_INTEGRITY;
    if (fxi_gyro_media_removed()) {
        /* Let a stopped, invalidated clip reach RELEASE, even on reinsertion. */
        if (live) raw.failed = 1u;
        return FX_INTERRUPTED;
    }
    if (!atomic_load(&fxi_gyro.app_ready)) return FX_INTERRUPTED;
    if (power_status_refuses(POWER_WRITE_FILE)) return FX_BUSY;
    if (!live) {
        if (!live_open(&raw, movie, id, 0u)) return FX_IO;
        memset(fxi_gyro_bounce, 0, 144u);
        if (!live_seek(raw.fd, 0u) || !live_write(&raw, 144u)) {
            discard_file(&raw);
            return FX_IO;
        }
        live = 1u;
        live_retries = 0u;
        live_first = window_rows[1].stamp;
        if (!lost && !live_open(&csv, movie, id, format)) live_csv_error = FX_IO;
    }
    for (uint32_t i = 0u; i < count; ++i)
        memcpy(fxi_gyro_bounce + i * sizeof(GyroPacket), &window_rows[i + 1u], sizeof(GyroPacket));
    if (!live_write(&raw, count * (uint32_t)sizeof(GyroPacket))) {
        /* Do not advance the consumer on a short write. Rewind only to
         * the last confirmed boundary before retrying this same batch. */
        if (++live_retries <= 3u &&
            live_seek(raw.fd, 144u + (uint64_t)pos * sizeof(GyroPacket))) return FX_BUSY;
        raw.failed = 1u;
        return FX_IO;
    }
    live_retries = 0u;
    raw.written += count;
    atomic_store_explicit(&ring->tail, (tail + count) % GYRO_PACKET_CAP, memory_order_release);
    if (csv.path[0]) {
        uint32_t n = lost ? 0u : format_rows(pos, left, count, live_first, csv.format == 2u);
        if (!n || !live_write(&csv, n)) {
            live_csv_error = n ? FX_IO : FX_INTEGRITY;
            discard_file(&csv);
        } else csv.written += count;
    }
    window_rows[0] = window_rows[count];
    *remaining = left - count;
    if (reply) reply->value[1] = raw.written;
    return FX_OK;
}

/* Bound occupancy of the service lock. Each sub-batch rechecks the
 * lease, ring and media. Never repeat a previously acknowledged batch. */
static FxResult live_poll(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroClipRequest q;
    if (request->bytes != sizeof(q)) return FX_ARGUMENT;
    memcpy(&q, request->data, sizeof(q));
    if (q.id || q.max_samples != FX_Z63_GYRO_DRAIN_ROWS) return FX_ARGUMENT;
    for (unsigned n = 0; n < GYRO_LIVE_BATCHES; ++n) {
        uint32_t left;
        FxResult rc = live_batch(reply, &left);
        if (rc != FX_OK || left <= FX_Z63_GYRO_DRAIN_ROWS) return rc;
    }
    return FX_OK;
}
#endif
