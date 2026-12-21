#ifndef FENESTRA_Z63_SDK_PIXEL_SHIFT_H
#define FENESTRA_Z63_SDK_PIXEL_SHIFT_H

#include <stdatomic.h>
#include <stdint.h>
#include "fenestra_platform.h"
#include "fenestra_z63_sdk.h"

struct FxZ63PortState;

/* The WLM owns selection, group, policy and menu state. The Port keeps only
 * the privileged cursor needed to split directory scans and merge steps
 * across bounded service calls. */
enum { FX_Z63_PIXEL_SCAN_STACK=3u };

typedef struct {
    char path[FX_Z63_PIXEL_SHIFT_PATH_BYTES];
    uint64_t bytes;
} FxZ63PixelShiftFrame;

/* One invocation processes at most step_pixels output pixels. Return FX_OK
 * when committed, FX_BUSY when another bounded call is required, or another
 * result code for failure/cancellation. */
typedef int (*FxZ63PixelShiftRunner)(struct FxZ63PortState *port, void *ctx,
                                     uint32_t step_pixels);

typedef struct {
    void *ctx;
    int (*open_write)(void *ctx, const char *path);
    int (*write)(void *ctx, int fd, const uint8_t *bytes, uint32_t length);
    int (*close)(void *ctx, int fd);
    int (*exists)(void *ctx, const char *path);
    int (*rename_path)(void *ctx, const char *from, const char *to);
    int (*remove_path)(void *ctx, const char *path);
} FxZ63PixelShiftFileOps;

typedef struct {
    _Atomic uint32_t lock, state, last_result, progress_staged, progress_total;
    _Atomic uint32_t completion_sequence, cancel;
    uint32_t scan_active, scan_done, scan_stack;
    int32_t scan_fd[FX_Z63_PIXEL_SCAN_STACK];
    char scan_path[FX_Z63_PIXEL_SCAN_STACK][FX_Z63_PIXEL_SHIFT_PATH_BYTES];
    uint32_t scan_count;
    FxZ63PixelShiftFrame frames[FX_Z63_PIXEL_SHIFT_MAX_FRAMES];
    uint32_t select_count;
    uint32_t select_index[FX_Z63_PIXEL_SHIFT_MAX_FRAMES];
    FxZ63PixelShiftRunner runner;
    void *runner_ctx;
} FxZ63PixelShiftService;

void fx_z63_pixel_shift_service_init(FxZ63PixelShiftService *service);
void fx_z63_pixel_shift_hook_reset(struct FxZ63PortState *port);
void fx_z63_pixel_shift_set_runner(struct FxZ63PortState *port,
                                   FxZ63PixelShiftRunner runner, void *ctx);
void fx_z63_pixel_shift_progress(struct FxZ63PortState *port,
                                 uint32_t staged, uint32_t total);
void fx_z63_pixel_shift_notify_complete(struct FxZ63PortState *port,
                                        uint32_t status);
const FxZ63PixelShiftFileOps *fx_z63_pixel_shift_card_ops(void);

FxResult z63_svc_pixel_shift_call(struct FxZ63PortState *port,
                                  const FxServiceRequest *request,
                                  FxServiceReply *reply);

#endif
