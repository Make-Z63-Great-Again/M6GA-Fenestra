#ifndef FENESTRA_Z63_PIXEL_SHIFT_FILE_H
#define FENESTRA_Z63_PIXEL_SHIFT_FILE_H

#include <stdint.h>
#include "pixel_shift.h"

#define FX_Z63_NEFX_HEADER_BYTES 64u
#define FX_Z63_NEFX_TEMP_SUFFIX ".TMP"
/* C2.01 write|create|truncate: a stale .TMP from an interrupted merge is reusable. */
#define FX_Z63_NEFX_TEMP_OPEN_FLAGS 0x301u

typedef struct {
    void *ctx;
    int (*open_write)(void *ctx, const char *path);
    int (*write)(void *ctx, int fd, const uint8_t *bytes, uint32_t length);
    int (*close)(void *ctx, int fd);
    int (*exists)(void *ctx, const char *path);
    int (*rename_path)(void *ctx, const char *from, const char *to);
    int (*remove_path)(void *ctx, const char *path);
} FxZ63NefxFileOps;

typedef struct {
    const FxZ63NefxFileOps *ops;
    char final_path[FX_Z63_PIXEL_PATH_BYTES];
    char temp_path[FX_Z63_PIXEL_PATH_BYTES + sizeof(FX_Z63_NEFX_TEMP_SUFFIX)];
    uint32_t frame_count, channels, state;
    int fd;
    uint64_t payload_bytes, written;
} FxZ63NefxFileSink;

int fx_z63_nefx_file_sink_prepare(FxZ63NefxFileSink *sink,
                                  const FxZ63NefxFileOps *ops,
                                  const char *final_path, uint32_t frame_count);
void fx_z63_nefx_file_sink_bind(FxZ63NefxFileSink *sink, nefx_sink *out);
const FxZ63NefxFileOps *fx_z63_pixel_shift_card_ops(void);

#endif
