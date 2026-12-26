/* Internal cross-TU interface for camera.video.r3d_ne v1 module service. */
#ifndef FX_Z63_R3D_NE_INTERNAL_H
#define FX_Z63_R3D_NE_INTERNAL_H

#include "services.h"
#include "firmware.h"
#include "recording_state.h"
#include "r3d_ne_addrs.h"
#include "port_r3d_ne.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

typedef struct {
    uint64_t va;
    uint32_t stock;
    uint32_t target;
} R3dWordSlot;

__attribute__((visibility("hidden"))) void fxi_r3d_fill_slots(R3dWordSlot s[Z63_R3D_SLOTS]);
__attribute__((visibility("hidden"))) int fxi_r3d_inspect_slots(const FxZ63R3dMemIo *io,
                                                                const R3dWordSlot *slots,
                                                                uint32_t count);
__attribute__((visibility("hidden"))) int fxi_r3d_range_matches(const FxZ63R3dMemIo *io,
                                                                uint64_t cave_va,
                                                                const uint8_t *expected,
                                                                uint32_t total_len,
                                                                int *out_all_zero,
                                                                int *out_all_expected);
__attribute__((visibility("hidden"))) int fxi_r3d_build_cave(const FxZ63R3dMemIo *io,
                                                             uint8_t cave[Z63_R3D_CAVE_BYTES]);
__attribute__((visibility("hidden"))) int fxi_r3d_cave_all_zero(const FxZ63R3dMemIo *io);
__attribute__((visibility("hidden"))) int fxi_r3d_cave_writable(const FxZ63R3dMemIo *io);
__attribute__((visibility("hidden"))) int fxi_r3d_zero_cave(const FxZ63R3dMemIo *io);
__attribute__((visibility("hidden"))) int fxi_r3d_write_stock_words(const FxZ63R3dMemIo *io,
                                                                    const R3dWordSlot *slots);
__attribute__((visibility("hidden"))) int fxi_r3d_rollback_enable(const FxZ63R3dMemIo *io,
                                                                  const R3dWordSlot *slots);

#endif
