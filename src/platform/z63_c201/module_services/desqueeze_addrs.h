/* Verified Nikon Z6III C2.01 addresses for camera.video.desqueeze v1.
 * Shared by desqueeze.c and PIE-safe desqueeze_gates.S (R-ARCH-11 compliant:
 * zero raw firmware hex addresses inside .c files). */
#ifndef FENESTRA_Z63_DESQUEEZE_ADDRS_H
#define FENESTRA_Z63_DESQUEEZE_ADDRS_H

#ifdef __ASSEMBLER__
#define DESQ_U64(x) x
#define DESQ_U32(x) x
#else
#include <stdint.h>
#define DESQ_U64(x) UINT64_C(x)
#define DESQ_U32(x) UINT32_C(x)
#endif

/* --- Catalog ID (matches origin/thin-all-20261223 & plugins/desqueeze) --- */
#define Z63_DESQ_FEATURE_ID        DESQ_U32(23)

/* --- Hook sites (23 total, all BL) --- */
#define Z63_DESQ_WIN_VIEW_SITE     DESQ_U64(0x40f1bad4)
#define Z63_DESQ_WIN_VIEW_STOCK    DESQ_U32(0x9409b681)
#define Z63_DESQ_WIN_FRAME_SITE    DESQ_U64(0x40f1e160)
#define Z63_DESQ_WIN_FRAME_STOCK   DESQ_U32(0x9409acde)

#define Z63_DESQ_STOP_EVENT_SITE   DESQ_U64(0x40f6e398)
#define Z63_DESQ_STOP_EVENT_STOCK  DESQ_U32(0x97ffd0f4)

#define Z63_DESQ_MASK_A_SITE       DESQ_U64(0x40f1b7f0)
#define Z63_DESQ_MASK_A_STOCK      DESQ_U32(0x941c7ef4)
#define Z63_DESQ_MASK_B_SITE       DESQ_U64(0x40f1b880)
#define Z63_DESQ_MASK_B_STOCK      DESQ_U32(0x941c7ed0)

#define Z63_DESQ_AF0_SITE          DESQ_U64(0x40394324)
#define Z63_DESQ_AF0_STOCK         DESQ_U32(0x940002d9)
#define Z63_DESQ_AF1_SITE          DESQ_U64(0x403944fc)
#define Z63_DESQ_AF1_STOCK         DESQ_U32(0x94000263)
#define Z63_DESQ_AF2_SITE          DESQ_U64(0x403945f4)
#define Z63_DESQ_AF2_STOCK         DESQ_U32(0x94000225)
#define Z63_DESQ_AF3_SITE          DESQ_U64(0x40395064)
#define Z63_DESQ_AF3_STOCK         DESQ_U32(0x97ffff89)

#define Z63_DESQ_TOUCH0_SITE       DESQ_U64(0x4045be6c)
#define Z63_DESQ_TOUCH0_STOCK      DESQ_U32(0x940000e4)
#define Z63_DESQ_TOUCH1_SITE       DESQ_U64(0x4045bf3c)
#define Z63_DESQ_TOUCH1_STOCK      DESQ_U32(0x940000b0)
#define Z63_DESQ_TOUCH2_SITE       DESQ_U64(0x4045bf54)
#define Z63_DESQ_TOUCH2_STOCK      DESQ_U32(0x940000aa)
#define Z63_DESQ_TOUCH3_SITE       DESQ_U64(0x4045bf60)
#define Z63_DESQ_TOUCH3_STOCK      DESQ_U32(0x940000a7)
#define Z63_DESQ_TOUCH4_SITE       DESQ_U64(0x4045c0a8)
#define Z63_DESQ_TOUCH4_STOCK      DESQ_U32(0x94000055)

#define Z63_DESQ_LIT_SITE          DESQ_U64(0x40394368)
#define Z63_DESQ_LIT_STOCK         DESQ_U32(0x9401ab92)

#define Z63_DESQ_PB0_SITE          DESQ_U64(0x4074fdd4)
#define Z63_DESQ_PB0_STOCK         DESQ_U32(0x97ffeb17)
#define Z63_DESQ_PB1_SITE          DESQ_U64(0x4074fdec)
#define Z63_DESQ_PB1_STOCK         DESQ_U32(0x97ffeb11)
#define Z63_DESQ_PB2_SITE          DESQ_U64(0x4074fe04)
#define Z63_DESQ_PB2_STOCK         DESQ_U32(0x97ffeb0b)
#define Z63_DESQ_PB3_SITE          DESQ_U64(0x4074fe1c)
#define Z63_DESQ_PB3_STOCK         DESQ_U32(0x97ffeb05)
#define Z63_DESQ_PB4_SITE          DESQ_U64(0x40750880)
#define Z63_DESQ_PB4_STOCK         DESQ_U32(0x97ffe86c)
#define Z63_DESQ_PB5_SITE          DESQ_U64(0x40750898)
#define Z63_DESQ_PB5_STOCK         DESQ_U32(0x97ffe866)
#define Z63_DESQ_PB6_SITE          DESQ_U64(0x407508b0)
#define Z63_DESQ_PB6_STOCK         DESQ_U32(0x97ffe860)
#define Z63_DESQ_PB7_SITE          DESQ_U64(0x407508c8)
#define Z63_DESQ_PB7_STOCK         DESQ_U32(0x97ffe85a)

/* --- Stock NOR functions & table --- */
#define Z63_DESQ_STOCK_WINDOW      DESQ_U64(0x411894d8)
#define Z63_DESQ_STOCK_AF          DESQ_U64(0x40394e88)
#define Z63_DESQ_STOCK_TOUCH       DESQ_U64(0x4045c1fc)
#define Z63_DESQ_STOCK_LIT         DESQ_U64(0x403ff1b0)
#define Z63_DESQ_STOCK_PB_FIT      DESQ_U64(0x4074aa30)
#define Z63_DESQ_STOCK_MEMCMP      DESQ_U64(0x4163b3c0)
#define Z63_DESQ_STOCK_MODE        DESQ_U64(0x40f62768)
#define Z63_DESQ_INSET_TABLE       DESQ_U64(0x44b189a8)

/* --- Live-view / movie pipeline state in RAM --- */
#define Z63_DESQ_LV_WINDOW         DESQ_U64(0xa03d75e78)
#define Z63_DESQ_LV_MODE           DESQ_U64(0xa03d804ac)
#define Z63_DESQ_LV_MODE_REC       DESQ_U32(8)
#define Z63_DESQ_MOVIE_READY       DESQ_U64(0xa048bb160)
#define Z63_DESQ_MOVIE_WORK        DESQ_U64(0xa03324ce0)
#define Z63_DESQ_MOVIE_OUT         DESQ_U64(0xa03324dc8)
#define Z63_DESQ_PIPE_STATE        DESQ_U64(0xa03d42100)
#define Z63_DESQ_PIPE_CLASS        DESQ_U64(0xa03d42108)

#endif
