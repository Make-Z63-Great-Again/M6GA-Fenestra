/* Private to gyro_ops.c. Both paths use the same service-owned DMA buffer. */
#ifndef FX_Z63_GYRO_WRITE_H
#define FX_Z63_GYRO_WRITE_H

#include "gyro_gcsv.h"

/* The completed clip stays pinned until RELEASE. Each file starts at row
 * zero. Copy one batch and its two neighbours under the stream lock, then
 * release that lock before formatting or touching the card. */
static GyroPacket window_rows[FX_Z63_GYRO_DRAIN_ROWS + 2u];
static uint32_t format_rows(uint32_t pos, uint32_t left, uint32_t count, uint64_t first, int vr)
{
    uint32_t bytes = 0u;
    if (!pos) {
        bytes = (vr ? sizeof(gyro_gcsv_vr_header) : sizeof(gyro_gcsv_base_header)) - 1u;
        memcpy(fxi_gyro_bounce, vr ? gyro_gcsv_vr_header : gyro_gcsv_base_header, bytes);
    }
    for (uint32_t i = 1u; i <= count; ++i) {
        const GyroPacket *r = &window_rows[i];
        int before = i > 1u || pos;
        if (before && (r->previous != r[-1].stamp || r->sequence != r[-1].sequence + 1u)) {
            return 0;
        }
        unsigned len = gyro_gcsv_row((char *)fxi_gyro_bounce + bytes,
            sizeof(fxi_gyro_bounce) - bytes, before ? (const void *)(r - 1) : NULL,
            (const void *)r, i < left ? (const void *)(r + 1) : NULL, first, vr);
        if (!len) return 0;
        bytes += len;
    }
    return bytes;
}

static FxResult write_packets(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroClipRequest q;
    if (request->bytes != sizeof(q)) return FX_ARGUMENT;
    memcpy(&q, request->data, sizeof(q));
    if (!q.max_samples || q.max_samples > FX_Z63_GYRO_DRAIN_ROWS) return FX_ARGUMENT;
    GyroTemp *file = csv.path[0] && csv.format ? &csv : &raw;
    if (!file->path[0] || file->fd == GYRO_OPEN_FD_NONE || file->failed ||
        (!file->format && (!file->wrote || !file->offered)) || file->motion ||
        file->clip != q.id || !fxi_gyro.ring.packets || file->written >= file->expected)
        return FX_STATE;
    if (power_status_refuses(POWER_WRITE_FILE)) return FX_INTERRUPTED;
    if (!fxi_gyro_stream_try()) return FX_BUSY;
    uint32_t id, pos = file->written, left = file->expected - pos;
    uint32_t count = q.max_samples < left ? q.max_samples : left;
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    const GyroPacketSlot *items = (const void *)atomic_load(&ring->items);
    uint32_t tail = atomic_load(&ring->tail);
    uint32_t avail = (atomic_load(&ring->head) + GYRO_PACKET_CAP - tail) % GYRO_PACKET_CAP;
    int valid = items && avail >= file->expected && fxi_gyro_clip_finished(&id) &&
                id == q.id && items[tail].clip == id;
    uint64_t first = valid ? items[tail].wire.stamp : 0;
    uint32_t start = file->format && pos ? 0u : 1u;
    uint32_t stop = count + 1u + (file->format && count < left);
    for (uint32_t i = start; valid && i < stop; ++i) {
        const GyroPacketSlot *item = &items[(tail + pos + i - 1u) % GYRO_PACKET_CAP];
        valid = item->clip == id;
        if (file->format) memcpy(&window_rows[i], &item->wire, sizeof(GyroPacket));
        else memcpy(fxi_gyro_bounce + (i - 1u) * sizeof(GyroPacket), &item->wire, sizeof(GyroPacket));
    }
    fxi_gyro_stream_give();
    uint32_t bytes = count * (uint32_t)sizeof(GyroPacket);
    if (valid && file->format) {
        bytes = format_rows(pos, left, count, first, file->format == 2u);
        valid = bytes != 0u;
    }
    if (!valid) {
        file->failed = 1u;
        return FX_INTEGRITY;
    }
    uint32_t done = 0u;
    uint32_t rc = fxi_gyro_card_write((int32_t)file->fd, fxi_gyro_bounce, bytes, &done);
    if (rc || done != bytes) {
        file->failed = 1u;
        return FX_IO;
    }
    file->offered = file->wrote = 1u;
    file->written += count;
    reply->value[0] = count;
    reply->value[1] = file->written;
    return FX_OK;
}

/* A short header must be retried from byte zero, never from the partial
 * write cursor. Do not retry a close or leave an unbounded service loop. */
static uint32_t patch_live_header(const void *data)
{
    uint32_t rc = (uint32_t)FX_IO;
    for (unsigned attempt = 0; attempt < 3u; ++attempt) {
        uint32_t done = 0u;
        if (fxi_gyro_media_removed() || !fx_z63_app_ready() ||
            !atomic_load(&fxi_gyro.app_ready) || power_status_refuses(POWER_WRITE_FILE))
            return (uint32_t)FX_INTERRUPTED;
        if (!live_seek(raw.fd, 0u)) continue;
        rc = fxi_gyro_card_write((int32_t)raw.fd, data, 144u, &done);
        if (!rc && done == 144u) return 0u;
        if (!rc) rc = (uint32_t)FX_IO;
    }
    return rc;
}

static FxResult write_chunk(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroFileWrite write;
    if (request->bytes != sizeof(write)) return FX_ARGUMENT;
    memcpy(&write, request->data, sizeof(write));
    if (!write.bytes || write.bytes > FX_Z63_GYRO_WRITE_BYTES) return FX_ARGUMENT;
    GyroTemp *temp = by_fd(write.handle);
    if (!temp) return FX_STALE;
    if (live && temp == &raw) {
        if (power_status_refuses(POWER_WRITE_FILE)) return FX_BUSY;
        if (temp->wrote || temp->failed || write.bytes != 144u ||
            memcmp(write.data, "M6GAGRY2", 8u) || !temp->expected ||
            temp->written != temp->expected) return FX_IO;
        reply->value[0] = patch_live_header(write.data);
        if (reply->value[0]) temp->failed = 1u;
        else {
            temp->wrote = temp->offered = 1u;
            reply->value[1] = FX_Z63_GYRO_DRAIN_ROWS;
        }
        return FX_OK;
    } else if (temp->written || temp->format) return FX_STATE;
    temp->offered = 0u;
    uint32_t done = 0u;
    uint32_t rc = fxi_gyro_card_write((int32_t)write.handle, write.data, write.bytes, &done);
    reply->value[0] = rc ? rc : (done == write.bytes ? 0u : (uint32_t)FX_IO);
    if (reply->value[0]) temp->failed = 1u;
    else {
        if (temp == &raw && !temp->motion && !temp->wrote && fxi_gyro.ring.packets &&
            write.bytes == 144u && !memcmp(write.data, "M6GAGRY2", 8u)) {
            temp->offered = 1u;
            reply->value[1] = FX_Z63_GYRO_DRAIN_ROWS;
        }
        temp->wrote = 1u;
    }
    return FX_OK;
}

static FxResult commit_sidecar(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroFileRename rename_req;
    if (request->bytes != sizeof(rename_req)) return FX_ARGUMENT;
    memcpy(&rename_req, request->data, sizeof(rename_req));
    GyroTemp *temp = owned_temp(rename_req.from);
    if (!temp || !temp->wrote || temp->failed ||
        (temp->offered && temp->written != temp->expected) ||
        !matches_sidecar(temp->path, rename_req.to, temp->motion ? ".gvr" :
                         temp == &raw ? ".graw" : ".gcsv",
                         temp->motion ? sizeof(".gvr") : sizeof(".gcsv"))) return FX_ARGUMENT;
    if (temp->fd != GYRO_OPEN_FD_NONE) return FX_STATE;
    reply->value[0] = fxi_gyro_card_rename(rename_req.from, rename_req.to);
    if (!reply->value[0]) {
        if (temp == &raw && live) reply->value[2] = live_csv_error;
        if (temp == &raw && temp->offered && !temp->motion && !temp->dropped && temp->expected >= 2u &&
            (!live || (csv.path[0] && csv.written == temp->expected))) {
            uint32_t n = 0;
            while (n < sizeof(temp->path) && temp->path[n]) ++n;
            if (n + sizeof(".gcsv") - sizeof(".grt") <= sizeof(temp->path)) {
                export_clip = temp->clip;
                export_stage = 1u;
                reply->value[1] = GCSV_OFFER;
            }
        }
        temp->path[0] = '\0';
    }
    return FX_OK;
}

#endif
