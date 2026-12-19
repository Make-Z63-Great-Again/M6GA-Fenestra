#ifndef FENESTRA_Z63_LUT3D_H
#define FENESTRA_Z63_LUT3D_H

#include <stdint.h>

#define FX_Z63_LUT3D_SLOTS 4u
#define FX_Z63_LUT3D_OFF FX_Z63_LUT3D_SLOTS
#define FX_Z63_LUT3D_SLOT_COUNT (FX_Z63_LUT3D_SLOTS + 1u)
#define FX_Z63_LUT3D_DIR "A:\\FENESTRA\\LUT"
#define FX_Z63_LUT3D_PREFIX FX_Z63_LUT3D_DIR "\\"
#define FX_Z63_LUT3D_PATH_MAX 128u
#define FX_Z63_LUT3D_NAME_MAX 32u

#define FX_Z63_LUT3D_ERR_FORMAT (-1)
#define FX_Z63_LUT3D_ERR_IO (-2)
#define FX_Z63_LUT3D_ERR_RANGE (-3)

enum {
    FX_Z63_LUT3D_STRENGTH_100 = 100u,
    FX_Z63_LUT3D_STRENGTH_75 = 75u,
    FX_Z63_LUT3D_STRENGTH_50 = 50u,
    FX_Z63_LUT3D_STRENGTH_25 = 25u,
};
#define FX_Z63_LUT3D_STRENGTH_DEFAULT FX_Z63_LUT3D_STRENGTH_100
enum {
    FX_Z63_VA_MODE_OFF = 0u,
    FX_Z63_VA_MODE_MONITOR = 1u,
    FX_Z63_VA_MODE_BURN = 2u,
    FX_Z63_VA_MODE_BOTH = 3u,
    FX_Z63_VA_MODE_COUNT = 4u,
};
#define FX_Z63_LUT3D_ROUTE_MONITOR FX_Z63_VA_MODE_MONITOR
#define FX_Z63_LUT3D_ROUTE_DUAL FX_Z63_VA_MODE_BOTH
#define FX_Z63_LUT3D_ROUTE_COUNT FX_Z63_VA_MODE_COUNT
#define FX_Z63_LUT3D_ROUTE_DEFAULT FX_Z63_VA_MODE_BOTH
#define FX_Z63_LUT3D_ROUTE_LEGACY_MONITOR 0u
#define FX_Z63_LUT3D_ROUTE_LEGACY_DUAL 1u
enum {
    FX_Z63_LUT3D_KIND_CREATIVE = 0u,
    FX_Z63_LUT3D_KIND_PASSTHROUGH = 1u,
    FX_Z63_LUT3D_KIND_COUNT = 2u,
};

/* Returns bytes read, 0 at EOF, or a negative error. */
typedef int (*fx_z63_lut3d_read_fn)(void *ctx, uint8_t *dst, uint32_t cap);

int fx_z63_lut3d_parse_stream(fx_z63_lut3d_read_fn read, void *ctx, uint32_t *out_size);
int fx_z63_lut3d_load_card(const char *path);
void fx_z63_lut3d_clear(void);
int fx_z63_lut3d_active(void);
uint32_t fx_z63_lut3d_size(void);
uint64_t fx_z63_lut3d_generation(void);
/* Normalized full-scale RGB in/out (0..65535), tetrahedral interpolation.
 * Returns 1 when applied. */
int fx_z63_lut3d_sample_q16(uint16_t r, uint16_t g, uint16_t b, uint16_t out[3]);
/* Blend the LUT result with identity RGB using a Q15 strength weight. */
int fx_z63_lut3d_sample_mix_q16(uint16_t r, uint16_t g, uint16_t b,
                                uint32_t strength, uint16_t out[3]);
/* Resample the active LUT along the neutral axis to a 229-point Q15 curve. */
int fx_z63_lut3d_resample_curve229_q15(uint32_t strength, uint16_t out[229]);

#endif
