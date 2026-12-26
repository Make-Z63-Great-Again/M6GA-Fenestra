/* Verified Nikon Z6III C2.01 addresses for camera.sensor.black_level v1.
 * Shared by blacklevel.c and PIE-safe blacklevel_gates.S (R-ARCH-11 compliant:
 * zero raw firmware hex addresses inside .c files). */
#ifndef FENESTRA_Z63_BLACKLEVEL_ADDRS_H
#define FENESTRA_Z63_BLACKLEVEL_ADDRS_H

#ifdef __ASSEMBLER__
#define BL_U64(x) x
#define BL_U32(x) x
#else
#include <stdint.h>
#define BL_U64(x) UINT64_C(x)
#define BL_U32(x) UINT32_C(x)
#endif

/* --- Catalog ID (matches origin/thin-all-20261223) --- */
#define Z63_BL_FEATURE_ID        BL_U32(1)

/* --- Runtime state in RAM --- */
#define Z63_BL_CTX_ADDR          BL_U64(0xa02b03f90)
#define Z63_BL_STEP_ADDR         BL_U64(0xa04ce57b8)
#define Z63_BL_SKIP_ADDR         BL_U64(0xa04ce5651)

/* --- Hook sites (11 total: 1 tail B + 10 call BL; matches hooks.json) --- */
#define Z63_BL_GAIN_SITE         BL_U64(0x4116d294)
#define Z63_BL_GAIN_STOCK        BL_U32(0x14000092)

#define Z63_BL_PUBLISH_SITE      BL_U64(0x4116a0d4)
#define Z63_BL_PUBLISH_STOCK     BL_U32(0x97fffe7b)

#define Z63_BL_PASS_SITE         BL_U64(0x40f3f858)
#define Z63_BL_PASS_STOCK        BL_U32(0x9408ab22)

#define Z63_BL_START0_SITE       BL_U64(0x41167bcc)
#define Z63_BL_START0_STOCK      BL_U32(0x9400153b)

#define Z63_BL_START1_SITE       BL_U64(0x41168780)
#define Z63_BL_START1_STOCK      BL_U32(0x9400124e)

#define Z63_BL_CAPTURE_SITE      BL_U64(0x4116b2ac)
#define Z63_BL_CAPTURE_STOCK     BL_U32(0x94000783)

#define Z63_BL_ROW_SHOW_SITE     BL_U64(0x4053b150)
#define Z63_BL_ROW_SHOW_STOCK    BL_U32(0x97fa1f8a)

#define Z63_BL_ROW_VALUE_SITE    BL_U64(0x4053d68c)
#define Z63_BL_ROW_VALUE_STOCK   BL_U32(0x97ffbc9d)

#define Z63_BL_OFFSET_SITE       BL_U64(0x4053b420)
#define Z63_BL_OFFSET_STOCK      BL_U32(0x97ffcd5a)

#define Z63_BL_ADDABLE0_SITE     BL_U64(0x405a7d2c)
#define Z63_BL_ADDABLE0_STOCK    BL_U32(0x9400012b)

#define Z63_BL_ADDABLE1_SITE     BL_U64(0x405a8bac)
#define Z63_BL_ADDABLE1_STOCK    BL_U32(0x97fffd8b)

/* --- Stock NOR function targets --- */
#define Z63_BL_STOCK_GAIN        BL_U64(0x4116d4dc)
#define Z63_BL_STOCK_SEND        BL_U64(0x4116d570)
#define Z63_BL_STOCK_PUBLISH     BL_U64(0x41169ac0)
#define Z63_BL_STOCK_PASS        BL_U64(0x4116a4e0)
#define Z63_BL_STOCK_DISPATCH    BL_U64(0x4116d0b8)
#define Z63_BL_STOCK_ROW_STATE   BL_U64(0x403c2f78)
#define Z63_BL_STOCK_ROW_VALUE   BL_U64(0x4052c900)
#define Z63_BL_STOCK_CS_OFFSET   BL_U64(0x4052e988)
#define Z63_BL_STOCK_ADDABLE     BL_U64(0x405a81d8)

#endif
