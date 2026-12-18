#include "config_codec.h"
#include <stddef.h>

#define Z63P_CFG_MAGIC      0x5033365Au
#define Z63P_LIVE_CFG_MAGIC 0x4C33365Au
#define Z63P_LIVE_CFG_VER   1u

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t crc32_update(uint32_t seed, const uint8_t *p, uint32_t len)
{
    uint32_t c = ~seed;
    for (uint32_t i = 0u; i < len; i++) {
        c ^= p[i];
        for (uint32_t k = 0u; k < 8u; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void live_cfg_init(z63p_live_cfg_t *cfg)
{
    for (size_t i = 0; i < sizeof(*cfg); ++i)
        ((uint8_t *)cfg)[i] = 0u;
    cfg->version = Z63P_LIVE_CFG_VER;
}

int z63p_cfg_decode(const uint8_t in16[Z63P_CFG_BYTES], z63p_cfg_t *out)
{
    if (!in16 || !out)
        return -1;
    if (rd32(in16) != Z63P_CFG_MAGIC || in16[4] != 1u)
        return -1;
    if (crc32_update(0u, in16, 12u) != rd32(in16 + 12u))
        return -1;
    out->feature_mask = rd32(in16 + 8u) & Z63P_GRP_ALL_FEATURES;
    out->autoload = in16[5] ? 1u : 0u;
    out->flags = in16[6];
    return 0;
}

int z63p_live_cfg_decode(const uint8_t in24[Z63P_LIVE_CFG_BYTES], z63p_live_cfg_t *out)
{
    if (!in24 || !out)
        return -1;
    if (rd32(in24) != Z63P_LIVE_CFG_MAGIC || in24[4] != Z63P_LIVE_CFG_VER)
        return -1;
    if (crc32_update(0u, in24, 20u) != rd32(in24 + 20u))
        return -1;
    if (in24[7] > 5u || in24[8] > 4u || in24[9] >= Z63_OSD_FRAME_COUNT)
        return -1;
    live_cfg_init(out);
    out->r3d_ne = in24[5] ? 1u : 0u;
    out->log3g10 = in24[6] ? 1u : 0u;
    out->nraw_tier = in24[7];
    out->nraw_crop = in24[8];
    out->osd_frame = in24[9];
    out->osd_fc = in24[10] ? 1u : 0u;
    out->osd_crosshair = in24[11] ? 1u : 0u;
    out->peaking = in24[12] ? 1u : 0u;
    out->quality = in24[13] ? 1u : 0u;
    out->gyro_auto = in24[14] ? 1u : 0u;
    out->quality_manual_off = (!out->quality && in24[15] == 1u) ? 1u : 0u;
    out->movie_orientation = in24[16] == 1u ? 1u : 0u;
    out->osd_battery = in24[17] == 1u ? 1u : 0u;
    return 0;
}
