/* Wire layout shared with the portable pixel_shift v2 client. */
#ifndef PORT_PIXEL_SHIFT_H
#define PORT_PIXEL_SHIFT_H
#include <stdint.h>

#define FX_Z63_PIXEL_SHIFT_BINDING "camera.photo.pixel_shift"
#define FX_Z63_PIXEL_SHIFT_VERSION 2u
#define FX_Z63_PIXEL_SHIFT_MAX_FRAMES 32u
#define FX_Z63_PIXEL_SHIFT_PATH_BYTES 128u
#define FX_Z63_PIXEL_SHIFT_STEP_PIXELS 4096u
enum {
    FX_Z63_PIXEL_SHIFT_STATUS = 0u,
    FX_Z63_PIXEL_SHIFT_SCAN_BEGIN = 1u,
    FX_Z63_PIXEL_SHIFT_SCAN_NEXT = 2u,
    FX_Z63_PIXEL_SHIFT_SCAN_END = 3u,
    FX_Z63_PIXEL_SHIFT_SELECT = 4u,
    FX_Z63_PIXEL_SHIFT_RUN = 5u,
    FX_Z63_PIXEL_SHIFT_STEP = 6u,
    FX_Z63_PIXEL_SHIFT_CANCEL = 7u,
    /* Optional v2 operation. Only selected indices from the current scan. */
    FX_Z63_PIXEL_SHIFT_READ = 8u
};
enum {
    FX_Z63_PIXEL_SHIFT_IDLE = 0u,
    FX_Z63_PIXEL_SHIFT_RUNNING = 1u,
    FX_Z63_PIXEL_SHIFT_DONE = 2u,
    FX_Z63_PIXEL_SHIFT_FAILED = 3u,
    FX_Z63_PIXEL_SHIFT_CANCELLED = 4u
};
typedef struct {
    uint32_t busy, merge_state, last_result, progress_staged, progress_total;
    uint32_t completion_sequence, runner_present, scan_active, reserved;
} FxZ63PixelShiftStatus;
typedef struct { uint32_t preferred_raw, reserved; } FxZ63PixelShiftScanBegin;
typedef struct { uint32_t max_entries, reserved; } FxZ63PixelShiftScanNext;
typedef struct {
    uint32_t bytes_low, bytes_high, has_entry, done, index, count, reserved0, reserved1;
    char path[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
} FxZ63PixelShiftScanEntry;
typedef struct {
    uint32_t count, reserved;
    uint32_t scan_index[FX_Z63_PIXEL_SHIFT_MAX_FRAMES];
} FxZ63PixelShiftSelection;
typedef struct { uint32_t scan_index, offset, bytes, reserved; } FxZ63PixelShiftRead;

/* Optional block I/O on the existing v2 binding. Work addresses must name
 * writable image ranges, never the module stack. The codec lives in EL0. */
#define FX_Z63_PIXEL_SHIFT_IO UINT32_C(0x50585331)
#define FX_Z63_PIXEL_SHIFT_WINDOW 65536u
#define FX_Z63_PIXEL_SHIFT_HISTORY (176u * 1024u)
enum {
    FX_Z63_PIXEL_SHIFT_SLICE = 9u,
    FX_Z63_PIXEL_SHIFT_STAGE = 10u,
    FX_Z63_PIXEL_SHIFT_COMMIT = 11u,
    FX_Z63_PIXEL_SHIFT_SCAN_CONTINUE = 12u
};
typedef struct {
    uint32_t count, number, history_bytes, output_bytes;
} FxZ63PixelShiftRun;
typedef struct {
    uint64_t history, input;
    uint32_t scan_index, offset, bytes, reserved;
} FxZ63PixelShiftSlice;
typedef struct {
    uint64_t address;
    uint32_t offset, bytes;
} FxZ63PixelShiftStage;
_Static_assert(sizeof(FxZ63PixelShiftRun) == 16u, "pixel run ABI");
_Static_assert(sizeof(FxZ63PixelShiftSlice) == 32u, "pixel slice ABI");
_Static_assert(sizeof(FxZ63PixelShiftStage) == 16u, "pixel stage ABI");

_Static_assert(sizeof(FxZ63PixelShiftRead) == 16u, "Z63 pixel shift read ABI");
_Static_assert(sizeof(FxZ63PixelShiftStatus) == 36u, "Z63 pixel shift status ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanBegin) == 8u, "Z63 pixel shift scan begin ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanNext) == 8u, "Z63 pixel shift scan next ABI");
_Static_assert(sizeof(FxZ63PixelShiftScanEntry) == 160u, "Z63 pixel shift scan entry ABI");
_Static_assert(sizeof(FxZ63PixelShiftSelection) == 136u, "Z63 pixel shift selection ABI");

#endif
