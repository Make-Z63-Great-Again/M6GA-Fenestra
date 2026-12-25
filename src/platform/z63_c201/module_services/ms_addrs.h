/* Verified Nikon Z6III C2.01 addresses for Milestone 2B module_services.
 * Shared by C adapters and PIE-safe gates.S so R-ARCH-11 sees zero raw hex
 * addresses inside .c files. */
#ifndef FENESTRA_Z63_MS_ADDRS_H
#define FENESTRA_Z63_MS_ADDRS_H

#ifdef __ASSEMBLER__
#define MS_U64(x) x
#define MS_U32(x) x
#else
#include <stdint.h>
#define MS_U64(x) UINT64_C(x)
#define MS_U32(x) UINT32_C(x)
#endif

/* --- camera.system.language (RAM-only 36-language unlock) --- */
#define Z63_LANG_MENU_SITE      MS_U64(0x405c6248)
#define Z63_LANG_MENU_STOCK     MS_U32(0x340000a0)
#define Z63_LANG_MENU_RESUME    MS_U64(0x405c624c)
#define Z63_LANG_MENU_SKIP      MS_U64(0x405c625c)
#define Z63_LANG_ALLOW_SITE     MS_U64(0x410e9abc)
#define Z63_LANG_ALLOW_STOCK    MS_U32(0x54000061)
#define Z63_LANG_ALLOW_RESUME   MS_U64(0x410e9ac0)
#define Z63_LANG_ALLOW_SKIP     MS_U64(0x410e9ac8)
#define Z63_LANG_INIT_SITE      MS_U64(0x410ea3b4)
#define Z63_LANG_INIT_STOCK     MS_U32(0x540000e1)
#define Z63_LANG_INIT_RESUME    MS_U64(0x410ea3b8)
#define Z63_LANG_INIT_SKIP      MS_U64(0x410ea3d0)
#define Z63_LANG_STOCK_REFRESH  MS_U64(0x410ea394)
#define Z63_LANG_PROP_ADDR      MS_U64(0xa03f14210)
#define Z63_LANG_LOCALE_ADDR    MS_U64(0xa0305f8b0)

/* --- camera.display.grid --- */
#define Z63_GRID_SITE0          MS_U64(0x404388bc)
#define Z63_GRID_STOCK0         MS_U32(0x97ff1d05)
#define Z63_GRID_SITE1          MS_U64(0x40438eac)
#define Z63_GRID_STOCK1         MS_U32(0x97ff1b89)
#define Z63_GRID_STOCK_PROPERTY MS_U64(0x403ffcd0)
#define Z63_GRID_MODE_ADDR      MS_U64(0xa0343bdb0)

/* --- camera.photo.wav_shutter v2 --- */
#define Z63_SHUTTER_REQ_SITE    MS_U64(0x40e4043c)
#define Z63_SHUTTER_REQ_STOCK   MS_U32(0xf81c0ffe)
#define Z63_SHUTTER_REQ_RESUME  MS_U64(0x40e40440)
#define Z63_SHUTTER_SUB_SITE    MS_U64(0x40d28024)
#define Z63_SHUTTER_SUB_STOCK   MS_U32(0xd10243ff)
#define Z63_SHUTTER_SUB_RESUME  MS_U64(0x40d28028)
#define Z63_SHUTTER_SPL_SITE    MS_U64(0x40f88fb4)
#define Z63_SHUTTER_SPL_STOCK   MS_U32(0x7100169f)
#define Z63_SHUTTER_SPL_RESUME  MS_U64(0x40f88fb8)
#define Z63_SHUTTER_SPL_SINGLE  MS_U64(0x40f89004)
#define Z63_SHUTTER_ENGINE      MS_U64(0x40f89678)
#define Z63_SHUTTER_FROM_PIECE  MS_U64(0x40e40408)
#define Z63_SHUTTER_FROM_PLAY   MS_U64(0x40e405a4)
#define Z63_SHUTTER_FROM_BURST  MS_U64(0x40e40608)
#define Z63_SHUTTER_STOCK_STOP  MS_U64(0x40e407bc)
#define Z63_SHUTTER_POOL_SIZE   MS_U64(0x40d32e44)
#define Z63_SHUTTER_POOL_ALLOC  MS_U64(0x40d32d00)
#define Z63_SHUTTER_W1_PHASE1   MS_U32(0x00888802)
#define Z63_SHUTTER_W1_PHASE2   MS_U32(0x01111004)

/* --- camera.video.orientation --- */
#define Z63_ORIENT_SAMPLE_SITE   MS_U64(0x40ce5f54)
#define Z63_ORIENT_SAMPLE_STOCK  MS_U32(0xb9455e88)
#define Z63_ORIENT_SAMPLE_RESUME MS_U64(0x40ce5f58)
#define Z63_ORIENT_COPY_SITE     MS_U64(0x40cf15fc)
#define Z63_ORIENT_COPY_STOCK    MS_U32(0x97ffd199)
#define Z63_ORIENT_STOCK_COPY    MS_U64(0x40ce5c60)
#define Z63_ORIENT_CLOSE_SITE    MS_U64(0x40cf0878)
#define Z63_ORIENT_CLOSE_STOCK   MS_U32(0x94000d5a)
#define Z63_ORIENT_STOCK_CLOSE   MS_U64(0x40cf3de0)
#define Z63_ORIENT_POSTURE_VALID MS_U64(0xa02f88e70)
#define Z63_ORIENT_POSTURE_WORD  MS_U64(0xa02f88f18)

/* --- camera.power.status --- */
#define Z63_POWER_RECORD_ADDR    MS_U64(0xa03d48220)

/* --- camera.exposure.highlight --- */
#define Z63_HL_LIVE_SITE         MS_U64(0x40d82ddc)
#define Z63_HL_LIVE_STOCK        MS_U32(0x97fbce00)
#define Z63_HL_SHOT_SITE         MS_U64(0x40d88578)
#define Z63_HL_SHOT_STOCK        MS_U32(0x97fbb819)
#define Z63_HL_PROG_SITE         MS_U64(0x40d80364)
#define Z63_HL_PROG_STOCK        MS_U32(0x97fbd89e)
#define Z63_HL_STOCK_RESCALE     MS_U64(0x40c765dc)
#define Z63_HL_PHOTO_SETTING     MS_U64(0xa03f09dac)
#define Z63_HL_VIDEO_SETTING     MS_U64(0xa03f0ef64)

/* --- camera.af.subjects --- */
#define Z63_AF_TABLE_ADDR        MS_U64(0xa03d927e0)
#define Z63_AF_RING_ADDR         MS_U64(0xa03d927e8)
#define Z63_AF_REQUEST_ADDR      MS_U64(0xa03ab8a70)
#define Z63_AF_READY_ADDR        MS_U64(0xa04b86200)
#define Z63_AF_REGIONS_ADDR      MS_U64(0xa04cf3098)
#define Z63_AF_DSP_VIEW          MS_U64(0x840000000)
#define Z63_AF_CPU_VIEW          MS_U64(0xc40000000)

/* --- camera.af.prefer --- */
#define Z63_PREFER_SITE          MS_U64(0x410f4010)
#define Z63_PREFER_STOCK         MS_U32(0x97f3162a)
#define Z63_PREFER_STOCK_TAKE    MS_U64(0x40db98b8)
#define Z63_PREFER_TABLE_ADDR    MS_U64(0xa04b88d80)
#define Z63_PREFER_SETTINGS_ADDR MS_U64(0xa03994770)
#define Z63_PREFER_SHUTTER_ADDR  MS_U64(0xa03d8e97c)
#define Z63_PREFER_FOCUSING_ADDR MS_U64(0xa03d8e9d8)

#endif
