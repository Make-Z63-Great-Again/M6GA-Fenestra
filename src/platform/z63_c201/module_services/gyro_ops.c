/* camera.motion.gyro v1 command handlers, metadata builder and file ops. */
#include "gyro_internal.h"
#include "core/power_status.h"
#include "../../common/port_media.h"

/* Protected by the service lock. Only a successful OPEN owns a temporary. */
typedef struct {
    char path[FX_Z63_GYRO_PATH_BYTES];
    uint32_t fd, wrote, failed, motion;
    uint32_t clip, offered, written, expected, format, dropped, remove_tries;
} GyroTemp;

static GyroTemp csv, raw;
static uint32_t live, live_csv_error, live_retries;
static uint64_t live_first;
static int live_seek(uint32_t fd, uint64_t offset);
static uint32_t export_clip, export_stage;
#define GCSV_OFFER (((uint32_t)'G' << 24) | ((uint32_t)'C' << 16) | ((uint32_t)'S' << 8) | 'V')
/* The service lock owns this aligned buffer through the synchronous card
 * call. No recording callback or worker stack carries a card-sized block. */
_Alignas(64) uint8_t fxi_gyro_bounce[FX_Z63_GYRO_DRAIN_ROWS * sizeof(GyroPacket)];

static GyroTemp *by_fd(uint32_t fd)
{
    if (fd == GYRO_OPEN_FD_NONE) return 0;
    if (csv.path[0] && csv.fd == fd) return &csv;
    if (raw.path[0] && raw.fd == fd) return &raw;
    return 0;
}

static int path_ok(const char *path)
{
    if (!path || !path[0]) return 0;
    uint32_t n = 0u;
    while (n < FX_Z63_GYRO_PATH_BYTES && path[n]) {
        unsigned char c = (unsigned char)path[n];
        if (c < 0x20u || c == 0x7fu || c == '*' || c == '?' ||
            c == '"' || c == '<' || c == '>' || c == '|')
            return 0;
        if (c == ':' && n != 1u) return 0;
        ++n;
    }
    if (!n || n >= FX_Z63_GYRO_PATH_BYTES) return 0;
    uint32_t seg = 0u;
    for (uint32_t i = 0u; i <= n; ++i) {
        if (i < n && path[i] != '\\' && path[i] != '/') continue;
        uint32_t len = i - seg;
        if (len == 2u && path[seg] == '.' && path[seg + 1u] == '.') return 0;
        seg = i + 1u;
    }
    return 1;
}

#include "gyro_clip_meta.h"

static void fill_status_v2(FxZ63GyroStatus *out)
{
    memset(out, 0, sizeof(*out));
    out->start_ticks = atomic_load_explicit(&fxi_gyro.start_ticks, memory_order_acquire);
    out->revision = atomic_load_explicit(&fxi_gyro_revision, memory_order_acquire);
    out->writable = (atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire) &&
                     fx_z63_service_master_allowed()) ? 1u : 0u;
    out->enabled = atomic_load_explicit(&fxi_gyro.enabled, memory_order_acquire);
    out->app_ready = atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire);
    out->route_installed = atomic_load_explicit(&fxi_gyro.route_installed, memory_order_acquire);
    out->hook_armed = atomic_load_explicit(&fx_z63_gyro_hook_armed, memory_order_acquire);
    out->recording = atomic_load_explicit(&fxi_gyro.recording, memory_order_acquire);
    out->clips_done = atomic_load_explicit(&fxi_gyro.clips_done, memory_order_acquire);
    out->rows = atomic_load_explicit(&fxi_gyro.rows, memory_order_acquire);
    out->last_error = atomic_load_explicit(&fxi_gyro.last_result, memory_order_acquire);
    out->movie_state = fxi_gyro_movie_state();
    out->samples = atomic_load_explicit(&fxi_gyro.samples, memory_order_acquire);
    out->ring_dropped = atomic_load_explicit(&fxi_gyro.ring.dropped, memory_order_acquire);
    uint32_t head = atomic_load_explicit(&fxi_gyro.ring.head, memory_order_acquire);
    uint32_t tail = atomic_load_explicit(&fxi_gyro.ring.tail, memory_order_acquire);
    uint32_t capacity = fxi_gyro.ring.packets ? GYRO_PACKET_CAP : FX_Z63_GYRO_RING_CAP;
    out->ring_count = head >= tail ? head - tail : capacity - tail + head;
    out->tick_hz = atomic_load_explicit(&fxi_gyro.tick_hz, memory_order_acquire);
    out->path_sequence = atomic_load_explicit(&fxi_gyro_video_path_seq, memory_order_acquire);
    out->video_start_events = atomic_load_explicit(&fxi_gyro.video_start_events, memory_order_acquire);
    out->video_end_events = atomic_load_explicit(&fxi_gyro.video_end_events, memory_order_acquire);
    out->path_captured = atomic_load_explicit(&fxi_gyro.path_captured, memory_order_acquire);
    out->open_rc = atomic_load_explicit(&fxi_gyro.open_rc, memory_order_acquire);
    out->write_rc = atomic_load_explicit(&fxi_gyro.write_rc, memory_order_acquire);
    out->close_rc = atomic_load_explicit(&fxi_gyro.close_rc, memory_order_acquire);
    out->commit_rc = atomic_load_explicit(&fxi_gyro.commit_rc, memory_order_acquire);
    out->last_movie_state = atomic_load_explicit(&fxi_gyro.last_movie_state, memory_order_acquire);
    out->last_live = atomic_load_explicit(&fxi_gyro.last_live, memory_order_acquire);
}

static FxResult op_status(const FxServiceRequest *request, FxServiceReply *reply)
{
    if (request->bytes) return FX_ARGUMENT;
    uint32_t status[4];
    status[0] = atomic_load_explicit(&fxi_gyro.clips_done, memory_order_acquire);
    status[1] = atomic_load_explicit(&fxi_gyro.rows, memory_order_acquire);
    status[2] = atomic_load_explicit(&fxi_gyro.recording, memory_order_acquire);
    status[3] = atomic_load_explicit(&fxi_gyro.last_result, memory_order_acquire);
    memcpy(reply->data, status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

static FxResult op_status_v2(const FxServiceRequest *request, FxServiceReply *reply)
{
    if (request->bytes) return FX_ARGUMENT;
    FxZ63GyroStatus status;
    fill_status_v2(&status);
    memcpy(reply->data, &status, sizeof(status));
    reply->bytes = (uint32_t)sizeof(status);
    return FX_OK;
}

static FxResult op_sample_read(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroReadRequest req;
    if (request->bytes != sizeof(req)) return FX_ARGUMENT;
    memcpy(&req, request->data, sizeof(req));
    if (!req.max_samples || req.max_samples > FX_Z63_GYRO_MAX_READ_SAMPLES || req.reserved)
        return FX_ARGUMENT;
    FxZ63GyroSampleWire out[FX_Z63_GYRO_MAX_READ_SAMPLES] = {0};
    uint32_t count = 0u;
    for (; count < req.max_samples; ++count) {
        FxZ63GyroSample sample;
        if (!fxi_gyro_ring_pop(&fxi_gyro.ring, &sample)) break;
        out[count].ticks = sample.ticks;
        for (uint32_t axis = 0u; axis < 3u; ++axis) out[count].v[axis] = sample.v[axis];
    }
    if (count) memcpy(reply->data, out, count * (uint32_t)sizeof(out[0]));
    reply->value[0] = count;
    reply->bytes = count * (uint32_t)sizeof(out[0]);
    return FX_OK;
}

static FxResult op_video_path(const FxServiceRequest *request, FxServiceReply *reply)
{
    if (request->bytes) return FX_ARGUMENT;
    char path[FX_Z63_GYRO_VIDEO_PATH_BYTES];
    uint32_t seq = 0u;
    fxi_gyro_copy_video_path(path, &seq);
    memcpy(reply->data, path, sizeof(path));
    reply->value[0] = seq;
    reply->bytes = (uint32_t)sizeof(path);
    return FX_OK;
}

static FxResult op_clip_get(const FxServiceRequest *request, FxServiceReply *reply)
{
    if (request->bytes) return FX_ARGUMENT;
    uint32_t id;
    if (!fxi_gyro_clip_finished(&id)) return FX_OK;
    GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
    FxZ63GyroClip clip;
    memset(&clip, 0, sizeof(clip));
    clip.id = id;
    clip.start_ticks = atomic_load_explicit(&slot->start_ticks, memory_order_acquire);
    clip.tick_hz = atomic_load_explicit(&slot->tick_hz, memory_order_acquire);
    clip.samples = atomic_load_explicit(&slot->samples, memory_order_acquire);
    clip.dropped = atomic_load_explicit(&slot->dropped, memory_order_acquire);
    memcpy(clip.path, slot->path, sizeof(clip.path));
    clip.path[sizeof(clip.path) - 1u] = '\0';
    FxZ63GyroClipMeta meta;
    fill_clip_meta(id, &meta);
    memcpy(reply->data, &clip, sizeof(clip));
    reply->value[0] = 1u;
    reply->value[1] = ((uint64_t)meta.fps_num << 32) | (uint64_t)meta.fps_den;
    reply->value[2] = meta.gscale_ppb;
    reply->value[3] = meta.sample_rate_hz;
    reply->bytes = (uint32_t)sizeof(clip);
    return FX_OK;
}

/* Caller holds the stream lock. Release skips unread packets without
 * crossing a clip boundary, even when the ring wraps. */
static uint32_t read_packets(uint32_t id, uint32_t limit, uint8_t *out)
{
    FxZ63GyroRing *ring = &fxi_gyro.ring;
    const GyroPacketSlot *items = (const void *)atomic_load_explicit(&ring->items, memory_order_acquire);
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    uint32_t count = 0;
    while (items && tail != head && count < limit && items[tail].clip == id) {
        if (out) memcpy(out + count * sizeof(GyroPacket), &items[tail].wire, sizeof(GyroPacket));
        ++count;
        tail = (tail + 1u) % GYRO_PACKET_CAP;
    }
    atomic_store_explicit(&ring->tail, tail, memory_order_release);
    return count;
}

static FxResult reply_packets(uint32_t id, uint32_t limit, FxServiceReply *reply)
{
    if (raw.path[0] && raw.written) return FX_STATE;
    if (!fxi_gyro.ring.packets) return FX_CAPABILITY;
    if (!limit || limit > 4u ||
        limit > FX_SERVICE_BYTES / sizeof(GyroPacket)) return FX_ARGUMENT;
    uint32_t count = read_packets(id, limit, reply->data);
    reply->value[0] = count;
    reply->bytes = count * sizeof(GyroPacket);
    return FX_OK;
}

static FxResult op_clip_samples_or_release(uint32_t command, const FxServiceRequest *request,
                                           FxServiceReply *reply)
{
    FxZ63GyroClipRequest wanted;
    uint32_t id, count = 0u;
    FxZ63GyroSample sample;
    if (request->bytes != sizeof(wanted)) return FX_ARGUMENT;
    memcpy(&wanted, request->data, sizeof(wanted));
    if (!fxi_gyro_clip_finished(&id) || wanted.id != id) return FX_STALE;
    if (command == FX_Z63_GYRO_CLIP_PACKETS)
        return reply_packets(id, wanted.max_samples, reply);
    if (command == FX_Z63_GYRO_CLIP_RELEASE) {
        if (wanted.max_samples) return FX_ARGUMENT;
        if (csv.path[0] || raw.path[0]) return FX_STATE;
        export_stage = 0u;
        if (fxi_gyro.ring.packets) read_packets(id, GYRO_PACKET_CAP, NULL);
        else while (fxi_gyro_ring_pop_clip(&fxi_gyro.ring, id, &sample)) {}
        GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
        FxZ63GyroRing *ring = &fxi_gyro.ring;
        ring->motion_tail = (ring->motion_tail + slot->motion_rows - slot->motion_read) & ring->motion_mask;
        ring->result_tail = (ring->result_tail + slot->result_rows - slot->result_read) & ring->result_mask;
        fxi_gyro_clip_clear(id);
        uint32_t word = atomic_load_explicit(&fxi_gyro_clip, memory_order_acquire);
        atomic_store_explicit(&fxi_gyro_clip_oldest, (id + 1u) & GYRO_CLIP_MASK,
                              memory_order_release);
        if (id == fxi_gyro_clip_id(word)) (void)fxi_gyro_clip_observe(fxi_gyro_movie_snapshot());
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_CLIP_RESULTS || command == FX_Z63_GYRO_CLIP_MOTION) {
        const int results = command == FX_Z63_GYRO_CLIP_RESULTS;
        GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
        FxZ63GyroRing *ring = &fxi_gyro.ring;
        if (results ? !ring->result_enabled : !ring->motion) return FX_CAPABILITY;
        const uint32_t stride = results ? sizeof(*ring->results) : sizeof(*ring->motion);
        const uint32_t limit = results ? FX_Z63_GYRO_MAX_RESULTS : FX_Z63_GYRO_MAX_MOTION_SAMPLES;
        const uint32_t mask = results ? ring->result_mask : ring->motion_mask;
        const uint8_t *data = results ? (const uint8_t *)ring->results : (const uint8_t *)ring->motion;
        const uint32_t rows = results ? slot->result_rows : slot->motion_rows;
        uint32_t *cursor = results ? &slot->result_read : &slot->motion_read;
        uint32_t *tail = results ? &ring->result_tail : &ring->motion_tail;
        if (!wanted.max_samples || wanted.max_samples > limit || wanted.max_samples > FX_SERVICE_BYTES / stride)
            return FX_ARGUMENT;
        count = rows - *cursor;
        if (count > wanted.max_samples) count = wanted.max_samples;
        uint32_t contiguous = mask + 1u - *tail;
        uint32_t first = count < contiguous ? count : contiguous;
        memcpy(reply->data, data + *tail * stride, first * stride);
        if (count > first) memcpy(reply->data + first * stride, data, (count - first) * stride);
        *tail = (*tail + count) & mask;
        *cursor += count;
        reply->value[0] = count;
        reply->bytes = count * stride;
        return FX_OK;
    }
    int six = command == FX_Z63_GYRO_CLIP_RAW_SAMPLES;
    uint32_t bytes = six ? sizeof(FxZ63GyroRawWire) : sizeof(FxZ63GyroSampleWire);
    if (!wanted.max_samples || wanted.max_samples > FX_SERVICE_BYTES / bytes)
        return FX_ARGUMENT;
    while (count < wanted.max_samples && fxi_gyro_ring_pop_clip(&fxi_gyro.ring, id, &sample)) {
        /* Never expose the private clip id or uninitialized legacy padding. */
        uint8_t *dest = reply->data + count * bytes;
        memset(dest, 0, bytes);
        memcpy(dest, &sample.ticks, sizeof(sample.ticks));
        memcpy(dest + sizeof(sample.ticks), sample.v, (six ? 6u : 3u) * sizeof(sample.v[0]));
        ++count;
    }
    reply->value[0] = count;
    reply->bytes = count * bytes;
    return FX_OK;
}

static FxResult op_clip_meta(uint32_t command, const FxServiceRequest *request, FxServiceReply *reply)
{
    uint32_t id;
    if (request->bytes == 0u) {
        if (!fxi_gyro_clip_finished(&id)) return FX_OK;
    } else if (request->bytes == sizeof(FxZ63GyroClipRequest)) {
        FxZ63GyroClipRequest wanted;
        memcpy(&wanted, request->data, sizeof(wanted));
        if (wanted.max_samples) return FX_ARGUMENT;
        if (!fxi_gyro_clip_finished(&id) || wanted.id != id) return FX_STALE;
    } else {
        return FX_ARGUMENT;
    }
    if (command == FX_Z63_GYRO_CLIP_TIMING) {
        FxZ63GyroClipTiming timing;
        fxi_gyro_clip_timing(id, &timing);
        memcpy(reply->data, &timing, sizeof(timing));
        reply->value[0] = 1u;
        const GyroClipSlot *slot = &fxi_gyro_clips[id % GYRO_CLIPS];
        reply->value[1] = fxi_gyro.ring.result_enabled ? FX_Z63_GYRO_MOTION_WITH_RESULTS :
                          fxi_gyro.ring.motion ? FX_Z63_GYRO_MOTION_VERSION : 0u;
        reply->value[2] = ((uint64_t)slot->result_rows << 32) | slot->motion_rows;
        reply->value[3] = ((uint64_t)slot->result_lost << 32) | slot->motion_lost;
        if (fxi_gyro.ring.packets) {
            reply->value[1] = 3u;
            reply->value[2] = atomic_load_explicit(&slot->samples, memory_order_relaxed);
            reply->value[3] = 0u;
        }
        reply->bytes = sizeof(timing);
        return FX_OK;
    }
    FxZ63GyroClipMeta meta;
    fill_clip_meta(id, &meta);
    memcpy(reply->data, &meta, sizeof(meta));
    reply->value[0] = 1u;
    reply->value[1] = ((uint64_t)meta.fps_num << 32) | (uint64_t)meta.fps_den;
    reply->value[2] = meta.gscale_ppb;
    reply->value[3] = meta.sample_rate_hz;
    reply->bytes = (uint32_t)sizeof(meta);
    return FX_OK;
}

static FxResult op_rate_config(const FxServiceRequest *request, FxServiceReply *reply)
{
    FxZ63GyroRateConfig cfg;
    if (request->bytes == sizeof(cfg)) {
        memcpy(&cfg, request->data, sizeof(cfg));
        if (!fxi_gyro_fps_pair_valid(cfg.fps_num, cfg.fps_den) ||
            !fxi_gyro_fps_pair_valid(cfg.ref_fps_num, cfg.ref_fps_den) ||
            cfg.calibrated > 1u)
            return FX_ARGUMENT;
        if (cfg.base_gscale_ppb && cfg.base_gscale_ppb > UINT32_MAX / 2u)
            return FX_ARGUMENT;
        (void)fx_z63_gyro_set_video_fps(cfg.fps_num, cfg.fps_den);
        if (cfg.base_gscale_ppb)
            atomic_store_explicit(&fxi_gyro_base_gscale_ppb, cfg.base_gscale_ppb, memory_order_release);
        atomic_store_explicit(&fxi_gyro_ref_fps_num, cfg.ref_fps_num, memory_order_release);
        atomic_store_explicit(&fxi_gyro_ref_fps_den, cfg.ref_fps_den, memory_order_release);
        atomic_store_explicit(&fxi_gyro_scale_calibrated, cfg.calibrated, memory_order_release);
    } else if (request->bytes != 0u) {
        return FX_ARGUMENT;
    }
    memset(&cfg, 0, sizeof(cfg));
    cfg.fps_num = atomic_load_explicit(&fxi_gyro_fps_num, memory_order_acquire);
    cfg.fps_den = atomic_load_explicit(&fxi_gyro_fps_den, memory_order_acquire);
    cfg.base_gscale_ppb = atomic_load_explicit(&fxi_gyro_base_gscale_ppb, memory_order_acquire);
    cfg.ref_fps_num = atomic_load_explicit(&fxi_gyro_ref_fps_num, memory_order_acquire);
    cfg.ref_fps_den = atomic_load_explicit(&fxi_gyro_ref_fps_den, memory_order_acquire);
    cfg.calibrated = atomic_load_explicit(&fxi_gyro_scale_calibrated, memory_order_acquire);
    memcpy(reply->data, &cfg, sizeof(cfg));
    reply->bytes = (uint32_t)sizeof(cfg);
    return FX_OK;
}

static FxResult op_publish(const FxServiceRequest *request)
{
    if (request->bytes != sizeof(FxZ63GyroPublish)) return FX_ARGUMENT;
    FxZ63GyroPublish published;
    memcpy(&published, request->data, sizeof(published));
    atomic_store_explicit(&fxi_gyro.clips_done, published.clips_done, memory_order_release);
    atomic_store_explicit(&fxi_gyro.rows, published.rows, memory_order_release);
    atomic_store_explicit(&fxi_gyro.last_result, published.last_error, memory_order_release);
    atomic_store_explicit(&fxi_gyro.open_rc, published.open_rc, memory_order_release);
    atomic_store_explicit(&fxi_gyro.write_rc, published.write_rc, memory_order_release);
    atomic_store_explicit(&fxi_gyro.close_rc, published.close_rc, memory_order_release);
    atomic_store_explicit(&fxi_gyro.commit_rc, published.commit_rc, memory_order_release);
    uint32_t revision = atomic_load_explicit(&fxi_gyro_revision, memory_order_acquire);
    atomic_store_explicit(&fxi_gyro_revision, revision + 1u, memory_order_release);
    return FX_OK;
}

#include "gyro_files.h"
#include "gyro_write.h"
#include "gyro_live.h"
#include "gyro_finalize.h"

/* Validate ownership before retiring any unclaimed live companion. A
 * failed raw close must never advance to a new take with a borrowed fd. */
FxResult fxi_gyro_release(const FxServiceRequest *request, FxServiceReply *reply)
{
    if (!fxi_gyro_stream_try()) return FX_BUSY;
    if (live || raw.path[0] || csv.path[0]) {
        FxZ63GyroClipRequest q;
        uint32_t id;
        if (request->bytes != sizeof(q)) {
            fxi_gyro_stream_give();
            return FX_ARGUMENT;
        }
        memcpy(&q, request->data, sizeof(q));
        if (q.max_samples || !fxi_gyro_clip_finished(&id) || q.id != id ||
            ((live || raw.path[0]) && raw.clip != id) || (csv.path[0] && csv.clip != id)) {
            fxi_gyro_stream_give();
            return FX_STALE;
        }
        fxi_gyro_stream_give();
        fxi_gyro_finish_file();
        if (!fxi_gyro_stream_try()) return FX_BUSY;
    }
    FxResult rc = op_clip_samples_or_release(FX_Z63_GYRO_CLIP_RELEASE, request, reply);
    fxi_gyro_stream_give();
    return rc;
}

static FxResult op_file(uint32_t command, const FxServiceRequest *request, FxServiceReply *reply)
{
    if (!fxi_gyro_allowed() || fxi_gyro_media_removed() || !atomic_load_explicit(&fxi_gyro.app_ready, memory_order_acquire))
        return FX_INTERRUPTED;
    if (command == FX_Z63_GYRO_WRITE_PACKETS) return write_packets(request, reply);
    if (command == FX_Z63_GYRO_FILE_OPEN) return open_sidecar(request, reply);
    if (command == FX_Z63_GYRO_FILE_WRITE) return write_chunk(request, reply);
    if (command == FX_Z63_GYRO_FILE_CLOSE) {
        FxZ63GyroFileHandle handle;
        if (request->bytes != sizeof(handle)) return FX_ARGUMENT;
        memcpy(&handle, request->data, sizeof(handle));
        if (handle.reserved) return FX_ARGUMENT;
        if (handle.handle == FX_Z63_GYRO_HANDLE_ANY) {
            int c = csv.path[0] && csv.fd != GYRO_OPEN_FD_NONE;
            int r = raw.path[0] && raw.fd != GYRO_OPEN_FD_NONE;
            if (c == r) return FX_STALE;
            handle.handle = c ? csv.fd : raw.fd;
        }
        GyroTemp *temp = by_fd(handle.handle);
        if (!temp) return FX_STALE;
        temp->fd = GYRO_OPEN_FD_NONE;
        reply->value[0] = fxi_gyro_card_close((int32_t)handle.handle);
        if (reply->value[0]) temp->failed = 1u;
        return FX_OK;
    }
    if (command == FX_Z63_GYRO_FILE_REMOVE) {
        FxZ63GyroFilePath file;
        if (request->bytes != sizeof(file)) return FX_ARGUMENT;
        memcpy(&file, request->data, sizeof(file));
        GyroTemp *temp = owned_temp(file.path);
        if (!temp) return FX_ARGUMENT;
        if (temp->fd != GYRO_OPEN_FD_NONE || recoverable(temp)) return FX_STATE;
        reply->value[0] = fxi_gyro_card_remove(file.path);
        if (reply->value[0] && ++temp->remove_tries < 3u) return FX_BUSY;
        temp->path[0] = 0;
        return FX_OK;
    }
    return commit_sidecar(request, reply);
}

FxResult fxi_gyro_call(uint32_t command, const FxServiceRequest *request, FxServiceReply *reply)
{
    if (fxi_gyro.ring.packets && (command == FX_Z63_GYRO_SAMPLE_READ ||
        command == FX_Z63_GYRO_CLIP_RAW_SAMPLES || command == FX_Z63_GYRO_CLIP_SAMPLES ||
        command == FX_Z63_GYRO_CLIP_MOTION || command == FX_Z63_GYRO_CLIP_RESULTS))
        return FX_CAPABILITY;
    switch (command) {
    case FX_Z63_GYRO_CLIP_PACKETS: return op_clip_samples_or_release(command, request, reply);
    case FX_Z63_GYRO_STATUS:       return op_status(request, reply);
    case FX_Z63_GYRO_STATUS_V2:    return op_status_v2(request, reply);
    case FX_Z63_GYRO_SAMPLE_READ:  return op_sample_read(request, reply);
    case FX_Z63_GYRO_VIDEO_PATH:   return op_video_path(request, reply);
    case FX_Z63_GYRO_CLIP_DONE:
        if (request->bytes) return FX_ARGUMENT;
        if (csv.path[0] || raw.path[0]) return FX_STATE;
        fxi_gyro_reset_capture();
        fxi_gyro_clear_video_path();
        return FX_OK;
    case FX_Z63_GYRO_CLIP_GET:
        return request->bytes ? live_poll(request, reply) : op_clip_get(request, reply);
    case FX_Z63_GYRO_CLIP_RESULTS:
    case FX_Z63_GYRO_CLIP_MOTION:
    case FX_Z63_GYRO_CLIP_RAW_SAMPLES:
    case FX_Z63_GYRO_CLIP_SAMPLES:
    case FX_Z63_GYRO_CLIP_RELEASE: return op_clip_samples_or_release(command, request, reply);
    case FX_Z63_GYRO_CLIP_TIMING:
    case FX_Z63_GYRO_CLIP_META:    return op_clip_meta(command, request, reply);
    case FX_Z63_GYRO_RATE_CONFIG:  return op_rate_config(request, reply);
    case FX_Z63_GYRO_PUBLISH:      return op_publish(request);
    case FX_Z63_GYRO_WRITE_PACKETS:
    case FX_Z63_GYRO_FILE_OPEN:
    case FX_Z63_GYRO_FILE_WRITE:
    case FX_Z63_GYRO_FILE_CLOSE:
    case FX_Z63_GYRO_FILE_REMOVE:
    case FX_Z63_GYRO_FILE_RENAME:  return op_file(command, request, reply);
    default:                       return FX_ARGUMENT;
    }
}
