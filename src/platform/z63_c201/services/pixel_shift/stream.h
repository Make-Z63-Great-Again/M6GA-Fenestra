/* Private to the pixel service. One owner holds the service binding and all
 * operations run under its lease. Decoder state is opaque and never mapped. */
#ifndef FX_Z63_PIXEL_STREAM_H
#define FX_Z63_PIXEL_STREAM_H
#include "recording_state.h"
#include "core/power_status.h"
#include "core/module_memory.h"

static struct {
    uint32_t owner, generation, history_bytes, total, written, seen, last;
    uint8_t *slot[FX_Z63_PIXEL_SHIFT_MAX_FRAMES], *allocation, *bounce;
    int32_t fd;
    char tmp[32], dst[32];
    Seek64 seek;
    uint8_t header[512];
    uint32_t created;
} job;

static int medium_ready(void)
{
    return fx_z63_app_ready() && !fx_port_media_removed() && fx_card_port_card_mounted() &&
           job.tmp[0] == fx_port_active_drive();
}

static int can_stream(void)
{
    return allowed() && medium_ready() && fx_z63_recording_phase() == FX_Z63_RECORDING_IDLE &&
           !power_status_refuses(POWER_WRITE_FILE);
}

static int io_supported(const FxPlatformOwner *o)
{
    const uint32_t caps = FX_SDK_BINDING | FX_SDK_FILES | FX_SDK_MEMORY;
    return o && o->owner && o->generation && (o->capabilities & caps) == caps &&
           o->module_image && o->module_bytes && card_seek(o->platform);
}

static FxResult close_output(void)
{
    int32_t fd = job.fd;
    job.fd = -1;
    if (fd < 0) return FX_OK;
    if (!medium_ready()) return FX_INTERRUPTED;
    return FX_PORT_CLOSE_FILE(fd) ? FX_CLOSE : FX_OK;
}

static int path_absent(const char *path)
{
    if (!can_stream()) return 0;
    int32_t fd = fx_port_card_open(path, 0u, 0u);
    if (fd >= 0 && medium_ready()) (void)FX_PORT_CLOSE_FILE(fd);
    return (uint32_t)fd == UINT32_C(0x80001001) || (uint32_t)fd == UINT32_C(0x80000010);
}

/* Recheck the file after close. A path alone cannot identify our staging
 * file after an interruption or a card change. */
static int staging_matches(void)
{
    if (!job.created || job.written < sizeof(job.header) || !medium_ready()) return 0;
    int32_t fd = fx_port_card_open(job.tmp, 0u, 0u);
    if (fd < 0) return 0;
    uint64_t size = 0;
    uint32_t got = 0;
    int match = medium_ready() && !fx_port_card_read_aligned(
        FX_PORT_FN(FX_PORT_CARD_READ, FxPortRawCardReadFn), fd, job.bounce, sizeof(job.header), &got) &&
        got == sizeof(job.header) && !memcmp(job.bounce, job.header, sizeof(job.header)) &&
        medium_ready() && job.seek(fd, 0, FX_SEEK_END, &size) == 1u && size == job.written;
    return medium_ready() && !FX_PORT_CLOSE_FILE(fd) && match;
}

static void end_job(void)
{
    if (!job.owner) return;
    FxResult closed = close_output();
    if (closed == FX_OK && job.created && can_stream() && staging_matches() && can_stream())
        (void)fx_port_card_unlink(job.tmp);
    for (unsigned i = 0; i < FX_Z63_PIXEL_SHIFT_MAX_FRAMES; ++i)
        if (job.slot[i]) fx_port_release(job.slot[i]);
    if (job.allocation) fx_port_release(job.allocation);
    memset(&job, 0, sizeof(job));
}

static void *reserve(uint32_t bytes)
{
    uint32_t left = 0, largest = 0;
    module_memory_pool(&left, &largest);
    if (left < PORT_MEMORY_RESERVE + bytes || largest < bytes || largest < PORT_MEMORY_RESERVE_PIECE)
        return NULL;
    void *p = fx_port_allocate(bytes);
    if (!p) return NULL;
    module_memory_pool(&left, &largest);
    if (left >= PORT_MEMORY_RESERVE && largest >= PORT_MEMORY_RESERVE_PIECE) return p;
    fx_port_release(p);
    return NULL;
}

static FxResult begin_job(FxPlatformOwner *owner, const FxServiceRequest *q, FxServiceReply *a)
{
    if (scan.depth || job.owner) return FX_BUSY;
    if (!scan.complete || !scan.selection.count) return FX_STATE;
    if (!io_supported(owner) || !q->bytes) return FX_CAPABILITY;
    FxZ63PixelShiftRun r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (r.count != scan.selection.count || r.count < 4u || (r.count & (r.count - 1u)) ||
        !r.number || r.number > 0xffffffu || !r.history_bytes || r.history_bytes > FX_Z63_PIXEL_SHIFT_HISTORY ||
        r.output_bytes <= sizeof(job.header) || r.output_bytes > (600u << 20)) return FX_ARGUMENT;
    job.owner = owner->owner;
    job.generation = owner->generation;
    job.fd = -1;
    job.history_bytes = r.history_bytes;
    job.total = r.output_bytes;
    job.last = UINT32_MAX;
    job.seek = card_seek(owner->platform);
    memcpy(job.tmp, "A:\\FENESTRA\\PX000000.TMP", sizeof("A:\\FENESTRA\\PX000000.TMP"));
    job.tmp[0] = fx_port_active_drive();
    for (uint32_t i = 0; i < 6u; ++i) job.tmp[19u - i] = "0123456789ABCDEF"[(r.number >> (4u*i)) & 15u];
    memcpy(job.dst, job.tmp, sizeof(job.dst));
    memcpy(job.dst + 21, "DNG", 4);
    if (!can_stream()) return FX_INTERRUPTED;
    if (!path_absent(job.dst) || !path_absent(job.tmp)) return FX_STALE;
    for (uint32_t i = 0; i < r.count; ++i) {
        uint32_t slot = scan.selection.scan_index[i];
        if (scan.file[slot].path[0] != job.tmp[0] || !can_stream()) return FX_INTERRUPTED;
        job.slot[slot] = reserve(r.history_bytes);
        if (!job.slot[slot]) return FX_BUDGET;
    }
    job.allocation = reserve(FX_Z63_PIXEL_SHIFT_WINDOW + 640u);
    if (!job.allocation) return FX_BUDGET;
    job.bounce = (uint8_t *)(((uintptr_t)job.allocation + 575u) & ~(uintptr_t)511u);
    a->value[0] = FX_Z63_PIXEL_SHIFT_IO;
    return FX_OK;
}

static FxResult exchange_slice(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a)
{
    FxZ63PixelShiftSlice r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (r.reserved || r.scan_index >= scan.count || !job.slot[r.scan_index] ||
        r.bytes > FX_Z63_PIXEL_SHIFT_WINDOW || (uint64_t)r.offset + r.bytes > scan.file[r.scan_index].size ||
        fx_platform_module_range(o, r.history, job.history_bytes, 1u) != FX_OK ||
        (r.bytes && (fx_platform_module_range(o, r.input, r.bytes, 1u) != FX_OK ||
                     (r.history < r.input + r.bytes && r.input < r.history + job.history_bytes)))) return FX_BOUNDS;
    if (job.last != UINT32_MAX) {
        if (fx_platform_module_transfer(o, r.history, job.slot[job.last], job.history_bytes, 0u) != FX_OK)
            return FX_BOUNDS;
        job.seen |= 1u << job.last;
    }
    if ((job.seen & (1u << r.scan_index)) &&
        fx_platform_module_transfer(o, r.history, job.slot[r.scan_index], job.history_bytes, 1u) != FX_OK)
        return FX_BOUNDS;
    job.last = r.scan_index;
    if (r.bytes) {
        FxResult rc = read_window(job.seek, r.scan_index, r.offset, r.bytes, job.bounce);
        if (rc != FX_OK) return rc;
        if (fx_platform_module_transfer(o, r.input, job.bounce, r.bytes, 1u) != FX_OK) return FX_BOUNDS;
    }
    a->value[0] = r.bytes;
    return FX_OK;
}

static FxResult stage(FxPlatformOwner *o, const FxServiceRequest *q, FxServiceReply *a)
{
    FxZ63PixelShiftStage r;
    if (q->bytes != sizeof(r)) return FX_ARGUMENT;
    memcpy(&r, q->data, sizeof(r));
    if (!r.bytes || r.bytes > FX_Z63_PIXEL_SHIFT_WINDOW || r.offset != job.written ||
        r.bytes > job.total - job.written ||
        fx_platform_module_range(o, r.address, r.bytes, 1u) != FX_OK ||
        fx_platform_module_transfer(o, r.address, job.bounce, r.bytes, 0u) != FX_OK) return FX_BOUNDS;
    if (!job.written) {
        if (r.bytes != sizeof(job.header) || memcmp(job.bounce, "II*\0\x08\0\0\0", 8u)) return FX_INTEGRITY;
        memcpy(job.header, job.bounce, sizeof(job.header));
        if (!path_absent(job.tmp) || !can_stream()) return FX_STALE;
        job.fd = fx_port_card_open(job.tmp, 0x101u, 0u); /* FX_FILE_CREATE_EXCLUSIVE */
        if (job.fd < 0) return FX_IO;
        uint64_t size = UINT64_MAX;
        if (!can_stream() || job.seek(job.fd, 0, FX_SEEK_END, &size) != 1u || size) return FX_IO;
        job.created = 1u;
    }
    if (!can_stream()) return FX_INTERRUPTED;
    uint32_t done = 0;
    fx_port_dma_sync_buf(job.bounce, r.bytes);
    uint32_t rc = FX_PORT_FN(FX_PORT_CARD_WRITE,
        uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(job.fd, job.bounce, r.bytes, &done, 0);
    if (done <= r.bytes) job.written += done;
    if (rc || done != r.bytes) return FX_IO;
    a->value[0] = done;
    return FX_OK;
}

static FxResult publish(FxServiceReply *a)
{
    if (!job.created || job.written != job.total) return FX_STATE;
    FxResult rc = close_output();
    if (rc != FX_OK) { job.created = 0; return rc; }
    if (!staging_matches()) return FX_INTEGRITY;
    if (!path_absent(job.dst)) return FX_STALE;
    if (!can_stream()) return FX_INTERRUPTED;
    if (fx_port_card_rename(job.tmp, job.dst)) return FX_IO;
    job.created = 0u;
    a->value[0] = job.written;
    end_job();
    return FX_OK;
}

static FxResult job_call(FxPlatformOwner *o, uint32_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (!job.owner) return FX_STATE;
    if (!io_supported(o)) return FX_CAPABILITY;
    if (!can_stream()) return FX_INTERRUPTED;
    if (op == FX_Z63_PIXEL_SHIFT_STAGE) return stage(o, q, a);
    if (op == FX_Z63_PIXEL_SHIFT_SLICE) return exchange_slice(o, q, a);
    if (op == FX_Z63_PIXEL_SHIFT_COMMIT && !q->bytes) return publish(a);
    return FX_ARGUMENT;
}
#endif
