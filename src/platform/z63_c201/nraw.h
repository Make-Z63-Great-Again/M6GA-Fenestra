#ifndef FENESTRA_Z63_NRAW_H
#define FENESTRA_Z63_NRAW_H

#include "fenestra_platform.h"
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define Z63_NRAW_BINDING "camera.video.codec_nraw"
#define Z63_NRAW_BINDING_VERSION 1u

enum { Z63_NRAW_STATUS, Z63_NRAW_SET, Z63_NRAW_CLEAR };
enum {
    FX_Z63_NRAW_NONE = 0xffffffffu,
    FX_Z63_NRAW_BASIC = 0u,
    FX_Z63_NRAW_FINE = 1u,
    FX_Z63_NRAW_NORMAL = 2u,
    FX_Z63_NRAW_HIGH = 3u,
};
enum { FX_Z63_NRAW_IDLE, FX_Z63_NRAW_ACTIVE };

/* The gate never writes the caller's shared request. When the plan lowers the
 * factor it hands stock a per-call copy (0xC0 bytes cover every field stock
 * reads) and copies back the single 32-bit field stock writes at +0x88. */
typedef struct {
    _Atomic uint32_t phase, token, owner, generation, bound;
    _Atomic uint32_t tier;
    _Atomic uint64_t lease;
    _Atomic uint32_t last_type, last_dims, last_index, last_bytes, last_result, capped;
    _Atomic uint32_t source_index;
    _Atomic uint32_t lock;
    _Atomic uint32_t attach_ok, attach_busy;
    _Atomic uint32_t gate_copies;
} FxZ63Nraw;

typedef struct {
    uint32_t phase, tier, owner, generation, bound;
    uint32_t last_type, last_dims, last_index, last_bytes, last_result, capped, source_index;
} Z63NrawStatus;

_Static_assert(sizeof(Z63NrawStatus) == 48u, "N-RAW status ABI");

void fx_z63_nraw_init(FxZ63Nraw *);
FxResult fx_z63_nraw_resource(uint32_t, FxPlatformOwner *, uint64_t, uint64_t *,
                              const FxServiceRequest *, FxServiceReply *);
/* Returns the factor index left for the stock budget. `capped` is set only
 * when the 6K usable-region cap lowered an otherwise accepted factor. */
uint32_t fx_z63_nraw_plan(uint32_t type, uint32_t dims, uint32_t index, uint32_t tier,
                          int *capped);
/* Native-menu tiers select an absolute factor: High 3.0, Fine 2.0, Normal
 * 1.5, Basic 1.0 bit/px, clamped to the 6K Open Gate usable region. */
uint32_t fx_z63_nraw_menu_plan(uint32_t type, uint32_t dims, uint32_t tier, int *capped);
uint32_t fx_z63_nraw_bytes(uint32_t index, uint32_t dims);
uint64_t fx_z63_nraw_budget(uint64_t, uint64_t, uint64_t, uint64_t,
                            uint64_t, uint64_t, uint64_t, uint64_t);
/* Remaining-time row store (stock 0x40D2225C): scale the stock 46-row
 * High/Normal bitrate pairs only for MovieFileType 6 under the active N-RAW
 * menu or WLM tier. Master off, invalid rows and every other codec keep the
 * caller's stock bps unchanged. */
uint64_t fx_z63_r3d_nraw_row_bps(uint32_t row_index, uint64_t stock_bps);

#endif
