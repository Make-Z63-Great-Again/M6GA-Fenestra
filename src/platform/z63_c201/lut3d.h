#ifndef FENESTRA_Z63_LUT3D_H
#define FENESTRA_Z63_LUT3D_H

#include <stdint.h>

#define FX_Z63_LUT3D_SLOTS 4u
#define FX_Z63_LUT3D_PAGE_SLOTS FX_Z63_LUT3D_SLOTS
#define FX_Z63_LUT3D_MAX_FILES 64u
#define FX_Z63_LUT3D_OFF FX_Z63_LUT3D_SLOTS
#define FX_Z63_LUT3D_FILE_OFF FX_Z63_LUT3D_MAX_FILES
/* One folder per in-camera Log tone mode (index = FX_Z63_LOG_*); a cube is
 * only listed and read from the folder of the mode being shot. */
#define FX_Z63_LUT3D_NLOG_DIR "A:\\FENESTRA\\LUTS\\NLOG"
#define FX_Z63_LUT3D_NLOG_PREFIX FX_Z63_LUT3D_NLOG_DIR "\\"
#define FX_Z63_LUT3D_SLOG3_DIR "A:\\FENESTRA\\LUTS\\SLOG3"
#define FX_Z63_LUT3D_SLOG3_PREFIX FX_Z63_LUT3D_SLOG3_DIR "\\"
#define FX_Z63_LUT3D_LOG3G10_DIR "A:\\FENESTRA\\LUTS\\LOG3G10"
#define FX_Z63_LUT3D_LOG3G10_PREFIX FX_Z63_LUT3D_LOG3G10_DIR "\\"
#define FX_Z63_LUT3D_PATH_MAX 128u
#define FX_Z63_LUT3D_NAME_MAX 32u
#define FX_Z63_LUT3D_FILE_NAME_MAX 64u
#define FX_Z63_LUT3D_FILE_MAX (16u * 1024u * 1024u)

enum {
    FX_Z63_LUT3D_SRC_USER = 0u,
    FX_Z63_LUT3D_SRC_COUNT = 1u,
};

#define FX_Z63_LUT3D_ERR_FORMAT (-1)
#define FX_Z63_LUT3D_ERR_IO (-2)
#define FX_Z63_LUT3D_ERR_RANGE (-3)
#define FX_Z63_LUT3D_ERR_LIMIT (-4)
#define FX_Z63_LUT3D_ERR_INSTALL (-5)
#define FX_Z63_LUT3D_ERR_SAVE (-6)
/* The folder of the Log being shot holds no cube. */
#define FX_Z63_LUT3D_ERR_INPUT (-7)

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
/* Last load/install failure (FX_Z63_LUT3D_ERR_*) or 0; shown on the LUT menu. */
int fx_z63_lut3d_error(void);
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
/* base is the Log table without a LUT (scene light -> Log code). */
int fx_z63_lut3d_resample_curve229_q15(uint32_t strength,
                                       const uint16_t base[229],
                                       uint16_t out[229]);

#endif
