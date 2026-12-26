/* "camera.video.r3d_ne" version 1 ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/r3d_ne/include/r3d_ne_policy.h wire layout
 * byte-for-byte. All messages are little-endian with no pointers. */
#ifndef PORT_R3D_NE_H
#define PORT_R3D_NE_H

#include <stdint.h>

#define FX_Z63_R3D_NE_BINDING        "camera.video.r3d_ne"
#define FX_Z63_R3D_NE_VERSION        1u
#define FX_Z63_R3D_NE_FILE_TYPE_NRAW 6u
#define FX_Z63_R3D_NE_FILE_TYPE_NEV  7u
#define FX_Z63_R3D_NE_FLAG_BUSY      UINT32_C(1)
#define FX_Z63_R3D_NE_FLAG_READY     UINT32_C(2)

enum {
    FX_Z63_R3D_NE_STATUS = 0u,
    FX_Z63_R3D_NE_SET = 1u,
    FX_Z63_R3D_NE_CLEAR = 2u,
};

enum {
    FX_Z63_R3D_FOREIGN = -1, /* mixed/foreign site word or unexpected cave */
    FX_Z63_R3D_STOCK = 0,    /* 26 stock words, W2 cave all zero */
    FX_Z63_R3D_CAVE = 1,     /* stock sites, W2 cave occupied by unknown data */
    FX_Z63_R3D_ARMED = 2,    /* 26 target words and the expected cave image */
};

typedef struct {
    uint32_t expected_revision, enabled, mode_selector, flags;
} FxZ63R3dNeSet;

typedef struct {
    uint32_t revision, state, enabled, mode_id, last_result, flags;
} FxZ63R3dNeStatus;

_Static_assert(sizeof(FxZ63R3dNeSet) == 16u, "Z63 R3D NE set ABI");
_Static_assert(sizeof(FxZ63R3dNeStatus) == 24u, "Z63 R3D NE status ABI");

typedef struct {
    uint32_t (*read32)(void *ctx, uint64_t va);
    int32_t (*patch32)(void *ctx, uint64_t va, uint32_t value);
    int32_t (*patch_block)(void *ctx, uint64_t va, const void *bytes, uint32_t len);
    int (*writable)(void *ctx, uint64_t va, uint32_t len);
    void *ctx;
} FxZ63R3dMemIo;

/* 1 when the word at `site` is `stock`, or is exactly the word R3D NE writes
 * over `stock` with its stub in place (for photo_tools compatibility). */
int fx_z63_r3d_ne_site_intact(uint64_t site, uint32_t stock);

int fx_z63_r3d_ne_state(void);
int fx_z63_r3d_ne_detect(const FxZ63R3dMemIo *io);
int fx_z63_r3d_ne_apply(const FxZ63R3dMemIo *io, int enable);
int fx_z63_r3d_ne_io(FxZ63R3dMemIo *io);
void fx_z63_r3d_ne_mark_app_ready(int ready);

#endif
