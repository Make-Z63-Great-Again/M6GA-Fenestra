#ifndef CONFIG_CODEC_H
#define CONFIG_CODEC_H
#include <stdint.h>

/* Pure decoders for z63p.cfg and z63live.cfg copied below A:/FENESTRA/. */
#define Z63P_CFG_BYTES      16u
#define Z63P_LIVE_CFG_BYTES 24u

#define Z63P_GRP_PRORES     (1u << 4)
#define Z63P_GRP_H265       (1u << 5)
#define Z63P_GRP_NRAW       (1u << 6)
#define Z63P_GRP_DESQUEEZE  (1u << 7)
#define Z63P_GRP_LOG        (1u << 8)
#define Z63P_GRP_VIEWASSIST (1u << 9)
#define Z63P_GRP_OPENGATE   (1u << 10)
#define Z63P_GRP_PRECAPTURE (1u << 11)
#define Z63P_GRP_NLOGNR     (1u << 12)
#define Z63P_GRP_BLACKLEVEL (1u << 13)
#define Z63P_GRP_ALL_FEATURES \
    (Z63P_GRP_PRORES | Z63P_GRP_H265 | Z63P_GRP_NRAW | Z63P_GRP_DESQUEEZE | \
     Z63P_GRP_LOG | Z63P_GRP_VIEWASSIST | Z63P_GRP_OPENGATE |               \
     Z63P_GRP_PRECAPTURE | Z63P_GRP_NLOGNR | Z63P_GRP_BLACKLEVEL)

typedef struct z63p_cfg {
    uint32_t feature_mask;
    uint8_t autoload;
    uint8_t flags;
} z63p_cfg_t;

typedef enum z63_osd_frame {
    Z63_OSD_FRAME_OFF = 0,
    Z63_OSD_FRAME_239 = 1,
    Z63_OSD_FRAME_185 = 2,
    Z63_OSD_FRAME_4_3 = 3,
    Z63_OSD_FRAME_1_1 = 4,
    Z63_OSD_FRAME_9_16 = 5,
    Z63_OSD_FRAME_5_4 = 6,
    Z63_OSD_FRAME_2_1 = 7,
    Z63_OSD_FRAME_65_24 = 8,
    Z63_OSD_FRAME_COUNT
} z63_osd_frame_t;

typedef struct z63p_live_cfg {
    uint8_t version;
    uint8_t r3d_ne;
    uint8_t log3g10;
    uint8_t nraw_tier;
    uint8_t nraw_crop;
    uint8_t osd_frame;
    uint8_t osd_fc;
    uint8_t osd_crosshair;
    uint8_t peaking;
    uint8_t quality;
    uint8_t gyro_auto;
    uint8_t quality_manual_off;
    uint8_t movie_orientation;
    uint8_t osd_battery;
} z63p_live_cfg_t;

int z63p_cfg_decode(const uint8_t in16[Z63P_CFG_BYTES], z63p_cfg_t *out);
int z63p_live_cfg_decode(const uint8_t in24[Z63P_LIVE_CFG_BYTES], z63p_live_cfg_t *out);
#endif
