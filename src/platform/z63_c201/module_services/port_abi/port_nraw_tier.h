/* "camera.video.codec_nraw" version 2 ABI for Nikon Z6III C2.01.
 * Matches M6GA-Plugins/plugins/nraw_tier/include/fenestra_nraw_service.h
 * byte-for-byte. All fields are little-endian with no pointers. */
#ifndef PORT_NRAW_TIER_H
#define PORT_NRAW_TIER_H

#include <stdint.h>

#define FX_Z63_NRAW_BINDING "camera.video.codec_nraw"
#define FX_Z63_NRAW_VERSION 2u
/* Optional STATUS.value[3]. value[2] is 0 until a native confirmation,
 * then 1=High, 2=Fine, 3=Normal or 4=Basic. BIND carries one full table. */
#define FX_Z63_NRAW_MENU_V1 UINT32_C(0x4e520101)
#define FX_Z63_NRAW_MAP_INDICES 9u
#define FX_Z63_NRAW_TIER_COUNT 4u

enum {
    FX_Z63_NRAW_STATUS = 0u,
    FX_Z63_NRAW_SET = 1u,
    FX_Z63_NRAW_CLEAR = 2u,
    FX_Z63_NRAW_MENU_BIND = 16u,
};

enum {
    FX_Z63_NRAW_TIER_BASIC = 0u,
    FX_Z63_NRAW_TIER_FINE = 1u,
    FX_Z63_NRAW_TIER_NORMAL = 2u,
    FX_Z63_NRAW_TIER_HIGH = 3u,
};

/* Keep the invalid-tier sentinel an unsigned constant on every ABI. */
#define FX_Z63_NRAW_NONE UINT32_MAX

enum {
    FX_Z63_NRAW_IDLE = 0u,
    FX_Z63_NRAW_ACTIVE = 1u,
};

/* open_rows == 0 is ordinary-only. A 6K policy must cover 6060 x 4040,
 * respect the stock factors and fit its fallback in the usable slot. */
typedef struct {
    uint32_t expected_revision, tier, reserved;
    uint32_t type, index_count, factor_den, bytes_align;
    uint32_t open_rows, open_width_min, open_width_max;
    uint32_t open_usable_bytes, cap_index;
    uint32_t row_count, row_pair, row_high_index, row_norm_index;
    uint32_t row_bias, row_den;
    uint32_t factor10[FX_Z63_NRAW_MAP_INDICES];
    uint32_t lease_map[FX_Z63_NRAW_TIER_COUNT][FX_Z63_NRAW_MAP_INDICES];
    uint32_t open_lease_map[FX_Z63_NRAW_TIER_COUNT][FX_Z63_NRAW_MAP_INDICES];
} FxZ63NrawPolicySet;

typedef struct {
    uint32_t revision, readable, writable, tier;
    uint32_t phase, owner, generation, bound;
    uint32_t last_type, last_dims, last_index, last_bytes;
    uint32_t last_result, capped, source_index, active;
    uint32_t reserved0, reserved1;
} FxZ63NrawStatus;

_Static_assert(sizeof(FxZ63NrawPolicySet) == 396u, "Z63 NRAW policy ABI");
_Static_assert(sizeof(FxZ63NrawStatus) == 72u, "Z63 NRAW status ABI");

uint64_t fx_z63_nraw_budget(uint64_t a0, uint64_t a1, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5, uint64_t a6, uint64_t a7);
uint64_t fx_z63_r3d_nraw_row_bps(uint32_t row_index, uint64_t stock_bps);
uint32_t fx_z63_nraw_stock_row_word(uint32_t row, uint32_t word);
uint32_t fx_z63_nraw_routes_check(int32_t *detail);
void fx_z63_nraw_reset(void);

#endif
