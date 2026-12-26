/* Verified Nikon Z6III C2.01 addresses for z63.raw.precapture v1.
 * Shared by raw_precapture.c and PIE-safe raw_precapture_gates.S
 * (R-ARCH-11 compliant: zero raw firmware hex addresses inside .c files). */
#ifndef FENESTRA_Z63_RAW_PRECAPTURE_ADDRS_H
#define FENESTRA_Z63_RAW_PRECAPTURE_ADDRS_H

#ifdef __ASSEMBLER__
#define PC_U64(x) x
#define PC_U32(x) x
#else
#include <stdint.h>
#define PC_U64(x) UINT64_C(x)
#define PC_U32(x) UINT32_C(x)
#endif

/* --- Catalog ID (matches origin/thin-all-20261223 & plugins/raw_precapture) --- */
#define Z63_PC_FEATURE_ID          PC_U32(16)

/* --- DRAM / external alias windows & shadow object --- */
#define Z63_PC_RAM_LO              PC_U64(0xa00000000)
#define Z63_PC_RAM_HI              PC_U64(0xa40000000)
#define Z63_PC_EXT_LO              PC_U64(0x840000000)
#define Z63_PC_EXT_HI              PC_U64(0x900000000)
#define Z63_PC_ALIAS               PC_U64(0x400000000)
#define Z63_PC_SHADOW_ADDR         PC_U64(0xa03d57150)

/* --- Call-site hooks (8 total, all BL replacements) --- */
#define Z63_PC_MARK_SITE           PC_U64(0x40f7f3e4)
#define Z63_PC_MARK_STOCK          PC_U32(0x97ffc3fc)

#define Z63_PC_KEEP_SITE           PC_U64(0x40e89878)
#define Z63_PC_KEEP_STOCK          PC_U32(0x9406f0e7)

#define Z63_PC_RESTORE_SITE        PC_U64(0x40e89884)
#define Z63_PC_RESTORE_STOCK       PC_U32(0x97f7c35b)

#define Z63_PC_FILL_SITE           PC_U64(0x40e91de0)
#define Z63_PC_FILL_STOCK          PC_U32(0x94000019)

#define Z63_PC_QMENU_ICON_SITE     PC_U64(0x404fe6d0)
#define Z63_PC_QMENU_ICON_STOCK    PC_U32(0x97fc0580)

#define Z63_PC_VIEW_Q_A_SITE       PC_U64(0x404edfcc)
#define Z63_PC_VIEW_Q_A_STOCK      PC_U32(0x97fc4741)

#define Z63_PC_VIEW_Q_B_SITE       PC_U64(0x404ee0bc)
#define Z63_PC_VIEW_Q_B_STOCK      PC_U32(0x97fc4705)

#define Z63_PC_UI_BATCH_GET_SITE   PC_U64(0x406e8978)
#define Z63_PC_UI_BATCH_GET_STOCK  PC_U32(0x97ffc486)

/* --- Entry-replacement sites (3 total) --- */
#define Z63_PC_HSFC_SITE           PC_U64(0x403bdd94)
#define Z63_PC_HSFC_STOCK          PC_U32(0xf81e0ffe)
#define Z63_PC_HSFC_RESUME         PC_U64(0x403bdd98)

#define Z63_PC_STAR_SITE           PC_U64(0x40ec2ed4)
#define Z63_PC_STAR_STOCK          PC_U32(0x51000f89) /* sub w9, w28, #3 */
#define Z63_PC_STAR_RESUME         PC_U64(0x40ec2ed8)

#define Z63_PC_TIER_SITE           PC_U64(0x40ec13ac)
#define Z63_PC_TIER_STOCK          PC_U32(0x51000faa) /* sub w10, w29, #3 */
#define Z63_PC_TIER_RESUME         PC_U64(0x40ec13b0)

/* --- Stock NOR function targets --- */
#define Z63_PC_STOCK_MARK          PC_U64(0x40f703d4)
#define Z63_PC_STOCK_FREE          PC_U64(0x41045c14)
#define Z63_PC_STOCK_NOW           PC_U64(0x40c7a5f0)
#define Z63_PC_STOCK_FILL          PC_U64(0x40e91e44)
#define Z63_PC_STOCK_SETTING_GET   PC_U64(0x403ffcd0)
#define Z63_PC_STOCK_BATCH_GET     PC_U64(0x406d9b90)

#endif
