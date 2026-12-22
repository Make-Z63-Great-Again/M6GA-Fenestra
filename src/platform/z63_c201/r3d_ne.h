#ifndef FENESTRA_Z63_R3D_NE_H
#define FENESTRA_Z63_R3D_NE_H

#include <stdint.h>
#include "../../../include/fenestra_resources.h"
#include "../../../include/z63_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* C2.01 R3D NE (native Z63-Ultra item 12, baseline 73f9c74): 26 stock words
 * plus a 0x400-byte zero cave at 0x416F0000. */
#define Z63_R3D_CAVE_BASE   UINT64_C(0x416f0000)
#define Z63_R3D_CAVE_BYTES  0x400u
#define Z63_R3D_SLOTS       26u

enum {
    FX_Z63_R3D_FOREIGN = -1, /* mixed/foreign site word or unexpected cave */
    FX_Z63_R3D_STOCK = 0,    /* 26 stock words, W2 cave all zero */
    FX_Z63_R3D_CAVE = 1,     /* stock sites, W2 cave occupied by unknown data */
    FX_Z63_R3D_ARMED = 2,    /* 26 target words and the expected cave image */
};

/* 1 when the word at `va` is `stock`, or is exactly the word this feature
 * writes over `stock` with its stub in place. For services that check code R3D
 * NE also patches: its stubs run the stock instruction for every stock value. */
int fx_z63_r3d_ne_site_intact(uint64_t va, uint32_t stock);

/* Live probe used by the Port attach diagnostics (read-only). */
int fx_z63_r3d_ne_state(void);

/* Privileged probe/patch primitives. Policy and the resource state machine
 * live in the r3d_ne WLM; startup retry and the hooks still enter here. */
int fx_z63_r3d_ne_detect(const z63_mem_io_t *io);
int fx_z63_r3d_ne_apply(const z63_mem_io_t *io, int enable);

/* Fill an IO bound to the live C2.01 image. Returns 1 when read/write paths
 * exist, 0 when the write path is unavailable. */
int fx_z63_r3d_ne_io(z63_mem_io_t *io);

#ifdef __cplusplus
}
#endif

#endif
