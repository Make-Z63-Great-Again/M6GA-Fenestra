#include "pixel_shift_file.h"
#include "save_diag.h"
#include "fenestra_memory.h"

_Static_assert(FX_Z63_NEFX_TEMP_OPEN_FLAGS == 0x301u,
               "stale NEFX temp requires C2.01 truncate-create");

static size_t text_len(const char *text)
{
    size_t length = 0u;
    while (text && text[length])
        ++length;
    return length;
}

#if defined(__aarch64__)
#include "../../card_boot_native.h"
#include "fenestra_text.h"
extern int32_t fx_z63_journal_native_open(const char *, uint32_t, uint32_t);
extern uint32_t fx_z63_journal_native_write(int32_t, const void *, uint32_t,
                                            uint32_t *, void *);
extern uint32_t fx_z63_journal_native_remove(const char *);
extern uint32_t fx_z63_pixel_card_rename(const char *, const char *);
#endif

static void put_u16(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value & 0xffu);
    p[1] = (uint8_t)((value >> 8) & 0xffu);
}

static void put_u32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value & 0xffu);
    p[1] = (uint8_t)((value >> 8) & 0xffu);
    p[2] = (uint8_t)((value >> 16) & 0xffu);
    p[3] = (uint8_t)((value >> 24) & 0xffu);
}

static void put_u64(uint8_t *p, uint64_t value)
{
    for (uint32_t i = 0u; i < 8u; ++i)
        p[i] = (uint8_t)((value >> (8u * i)) & 0xffu);
}

static uint32_t crc32(const uint8_t *bytes, uint32_t length)
{
    uint32_t crc = UINT32_C(0xffffffff);
    for (uint32_t i = 0u; i < length; ++i) {
        crc ^= bytes[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static void header_bytes(uint8_t header[FX_Z63_NEFX_HEADER_BYTES],
                         const FxZ63NefxFileSink *sink, const nefx_output *output)
{
    memset(header, 0, FX_Z63_NEFX_HEADER_BYTES);
    memcpy(header, "FNX1", 4u);
    put_u32(header + 4u, 1u);
    put_u32(header + 8u, FX_Z63_NEFX_HEADER_BYTES);
    put_u32(header + 12u, 0u);
    put_u32(header + 16u, output->width);
    put_u32(header + 20u, output->height);
    put_u32(header + 24u, sink->frame_count);
    put_u16(header + 28u, output->sample_bits);
    put_u16(header + 30u, output->channels);
    put_u16(header + 32u, output->ref_x);
    put_u16(header + 34u, output->ref_y);
    put_u16(header + 36u, (uint32_t)output->cfa);
    put_u16(header + 38u, (uint32_t)output->layout);
    put_u64(header + 40u, output->byte_count);
    put_u32(header + 48u, crc32(header, 48u));
}

int fx_z63_nefx_file_sink_prepare(FxZ63NefxFileSink *sink,
                                  const FxZ63NefxFileOps *ops,
                                  const char *final_path, uint32_t frame_count)
{
    if (!sink || !ops || !final_path || !ops->open_write || !ops->write ||
        !ops->close || !ops->exists || !ops->rename_path || !ops->remove_path)
        return 0;
    if (!(frame_count == 4u || frame_count == 8u ||
          frame_count == 16u || frame_count == 32u))
        return 0;
    size_t length = text_len(final_path);
    if (length == 0u || length >= sizeof(sink->final_path) ||
        length + sizeof(FX_Z63_NEFX_TEMP_SUFFIX) > sizeof(sink->temp_path))
        return 0;
    memset(sink, 0, sizeof(*sink));
    sink->ops = ops;
    memcpy(sink->final_path, final_path, length + 1u);
    memcpy(sink->temp_path, final_path, length);
    memcpy(sink->temp_path + length, FX_Z63_NEFX_TEMP_SUFFIX,
           sizeof(FX_Z63_NEFX_TEMP_SUFFIX));
    sink->frame_count = frame_count;
    sink->fd = -1;
    return 1;
}

static int sink_begin(void *ctx, const nefx_output *output)
{
    FxZ63NefxFileSink *sink = (FxZ63NefxFileSink *)ctx;
    if (!sink || !sink->ops || !output || sink->state != 0u)
        return -1;
    int fd = sink->ops->open_write(sink->ops->ctx, sink->temp_path);
    if (fd < 0)
        return -1;
    uint8_t header[FX_Z63_NEFX_HEADER_BYTES];
    header_bytes(header, sink, output);
    if (sink->ops->write(sink->ops->ctx, fd, header,
                         FX_Z63_NEFX_HEADER_BYTES) != 0) {
        (void)sink->ops->close(sink->ops->ctx, fd);
        (void)sink->ops->remove_path(sink->ops->ctx, sink->temp_path);
        return -1;
    }
    sink->fd = fd;
    sink->state = 1u;
    sink->channels = output->channels;
    sink->payload_bytes = output->byte_count;
    sink->written = 0u;
    return 0;
}

static int sink_stage(void *ctx, uint32_t row, uint32_t x, uint32_t pixels,
                      const uint8_t *bytes)
{
    (void)row;
    (void)x;
    FxZ63NefxFileSink *sink = (FxZ63NefxFileSink *)ctx;
    if (!sink || !sink->ops || sink->state != 1u || sink->fd < 0 || !bytes ||
        !pixels || !sink->channels || sink->channels > 3u)
        return -1;
    uint64_t length64 = (uint64_t)pixels * sink->channels * 2u;
    if (length64 > UINT32_MAX)
        return -1;
    uint32_t length = (uint32_t)length64;
    /* The caller's span length is validated by the core; reject overruns. */
    if (sink->written > sink->payload_bytes ||
        (uint64_t)length > sink->payload_bytes - sink->written)
        return -1;
    /* The core caps Bayer spans at 2*4096 and RGB spans at 6*4096. */
    if (sink->ops->write(sink->ops->ctx, sink->fd, bytes, length) != 0)
        return -1;
    sink->written += length;
    return 0;
}

static int sink_commit(void *ctx)
{
    FxZ63NefxFileSink *sink = (FxZ63NefxFileSink *)ctx;
    if (!sink || !sink->ops || sink->state != 1u || sink->fd < 0 ||
        sink->written != sink->payload_bytes)
        return -1;
    int fd = sink->fd;
    sink->fd = -1;
    if (sink->ops->close(sink->ops->ctx, fd) != 0)
        return -1;
    if (sink->ops->exists(sink->ops->ctx, sink->final_path) != 0)
        return -1;
    if (sink->ops->rename_path(sink->ops->ctx, sink->temp_path,
                               sink->final_path) != 0)
        return -1;
    sink->state = 0u;
    return 0;
}

static void sink_abort(void *ctx)
{
    FxZ63NefxFileSink *sink = (FxZ63NefxFileSink *)ctx;
    if (!sink || !sink->ops)
        return;
    if (sink->fd >= 0) {
        (void)sink->ops->close(sink->ops->ctx, sink->fd);
        sink->fd = -1;
    }
    if (sink->state == 1u)
        (void)sink->ops->remove_path(sink->ops->ctx, sink->temp_path);
    sink->state = 0u;
}

void fx_z63_nefx_file_sink_bind(FxZ63NefxFileSink *sink, nefx_sink *out)
{
    if (!out)
        return;
    out->ctx = sink;
    out->begin = sink_begin;
    out->stage = sink_stage;
    out->commit = sink_commit;
    out->abort = sink_abort;
}

#if defined(__aarch64__)
static int card_open_write(void *ctx, const char *path)
{
    (void)ctx;
    return fx_z63_journal_native_open(path, FX_Z63_NEFX_TEMP_OPEN_FLAGS, FX_Z63_WRITE_ATTR);
}

static int card_write(void *ctx, int fd, const uint8_t *bytes, uint32_t length)
{
    (void)ctx;
    uint32_t done = 0u;
    uint32_t rc = fx_z63_journal_native_write(fd, bytes, length, &done, 0);
    return rc == 0u && done == length ? 0 : -1;
}

static int card_close(void *ctx, int fd)
{
    (void)ctx;
    return fx_card_boot_close(0, fd) == 0u ? 0 : -1;
}

static int card_exists(void *ctx, const char *path)
{
    (void)ctx;
    int32_t fd = fx_card_boot_open(0, path, FX_TEXT_READ);
    if (fd < 0)
        return 0;
    (void)fx_card_boot_close(0, fd);
    return 1;
}

static int card_rename(void *ctx, const char *from, const char *to)
{
    (void)ctx;
    return fx_z63_pixel_card_rename(from, to) == 0u ? 0 : -1;
}

static int card_remove(void *ctx, const char *path)
{
    (void)ctx;
    return fx_z63_journal_native_remove(path) == 0u ? 0 : -1;
}

const FxZ63NefxFileOps *fx_z63_pixel_shift_card_ops(void)
{
    static const FxZ63NefxFileOps ops = {
        0, card_open_write, card_write, card_close, card_exists, card_rename, card_remove
    };
    return &ops;
}
#else
const FxZ63NefxFileOps *fx_z63_pixel_shift_card_ops(void)
{
    return 0;
}
#endif
