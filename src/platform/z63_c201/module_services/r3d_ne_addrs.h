/* Verified Nikon Z6III C2.01 addresses and stock words for camera.video.r3d_ne v1.
 * All 26 runtime patch sites, the 0x400-byte W2 cave, branch-back targets and
 * data tables live here so r3d_ne.c stays free of raw hex addresses (R-ARCH-11). */
#ifndef FENESTRA_Z63_R3D_NE_ADDRS_H
#define FENESTRA_Z63_R3D_NE_ADDRS_H

#ifdef __ASSEMBLER__
#define R3D_U64(x) x
#define R3D_U32(x) x
#else
#include <stdint.h>
#define R3D_U64(x) UINT64_C(x)
#define R3D_U32(x) UINT32_C(x)
#endif

/* --- Memory map boundaries (matches burst_c40_addrs.h) --- */
#define Z63_R3D_TEXT_END        R3D_U64(0x41800000)
#define Z63_R3D_DATA_BASE       R3D_U64(0xa00000000)

/* --- Runtime cave (0x400 bytes, verified all-zero in stock C2.01 EG) --- */
#define Z63_R3D_CAVE_BASE       R3D_U64(0x416f0000)
#define Z63_R3D_CAVE_BYTES      0x400u
#define Z63_R3D_SLOTS           26u

#define Z63_R3D_STUB_TENC       (Z63_R3D_CAVE_BASE + 0x000ULL)
#define Z63_R3D_STUB_APP1       (Z63_R3D_CAVE_BASE + 0x080ULL)
#define Z63_R3D_STUB_APP2       (Z63_R3D_CAVE_BASE + 0x0C0ULL)
#define Z63_R3D_STUB_APPD       (Z63_R3D_CAVE_BASE + 0x100ULL)
#define Z63_R3D_STUB_SVC        (Z63_R3D_CAVE_BASE + 0x140ULL)
#define Z63_R3D_STUB_TPL        (Z63_R3D_CAVE_BASE + 0x180ULL)
#define Z63_R3D_STUB_DCF        (Z63_R3D_CAVE_BASE + 0x1C0ULL)
#define Z63_R3D_STUB_CONT       (Z63_R3D_CAVE_BASE + 0x200ULL)
#define Z63_R3D_STUB_FOURCC     (Z63_R3D_CAVE_BASE + 0x240ULL)
#define Z63_R3D_NR3D_TPL        (Z63_R3D_CAVE_BASE + 0x280ULL)
#define Z63_R3D_NAME_TBL        (Z63_R3D_CAVE_BASE + 0x300ULL)
#define Z63_R3D_STR_R3D_NE      (Z63_R3D_CAVE_BASE + 0x380ULL)
#define Z63_R3D_STR_R3D         (Z63_R3D_CAVE_BASE + 0x388ULL)
#define Z63_R3D_NR3D_DESC       (Z63_R3D_CAVE_BASE + 0x390ULL)

/* --- Stock tables & video property helpers --- */
#define Z63_R3D_VA_NAME_TABLE    R3D_U64(0x4408a060)
#define Z63_R3D_VA_NRAW_TEMPLATE R3D_U64(0x42b71590)
#define Z63_R3D_VIDEO_GET        R3D_U64(0x41006700)
#define Z63_R3D_VIDEO_SET        R3D_U64(0x403ffcd4)
#define Z63_R3D_FILE_TYPE_KEY    R3D_U32(0x06000f06)

/* --- 26 stock patch sites (verified 26/26 against C2.01 EG) --- */
#define Z63_R3D_SLOT0_VA        R3D_U64(0x40519a20)
#define Z63_R3D_SLOT0_STOCK     R3D_U32(0xd2940c15)
#define Z63_R3D_SLOT1_VA        R3D_U64(0x40519a28)
#define Z63_R3D_SLOT1_STOCK     R3D_U32(0xf2a88115)
#define Z63_R3D_SLOT2_VA        R3D_U64(0x40519a30)
#define Z63_R3D_SLOT2_STOCK     R3D_U32(0xf2c00015)
#define Z63_R3D_SLOT3_VA        R3D_U64(0x40519a38)
#define Z63_R3D_SLOT3_STOCK     R3D_U32(0xf2e00015)
#define Z63_R3D_SLOT4_VA        R3D_U64(0x40519a44)
#define Z63_R3D_SLOT4_STOCK     R3D_U32(0x528000e1)
#define Z63_R3D_SLOT5_VA        R3D_U64(0x403b3d0c)
#define Z63_R3D_SLOT5_STOCK     R3D_U32(0x7100091f)
#define Z63_R3D_SLOT6_VA        R3D_U64(0x406ddc14)
#define Z63_R3D_SLOT6_STOCK     R3D_U32(0x7100181f)
#define Z63_R3D_SLOT7_VA        R3D_U64(0x406ddc38)
#define Z63_R3D_SLOT7_STOCK     R3D_U32(0x71001c1f)
#define Z63_R3D_SLOT8_VA        R3D_U64(0x40e99364)
#define Z63_R3D_SLOT8_STOCK     R3D_U32(0xf9452c08)
#define Z63_R3D_SLOT9_VA        R3D_U64(0x40761cd0)
#define Z63_R3D_SLOT9_STOCK     R3D_U32(0x71001adf)
#define Z63_R3D_SLOT10_VA       R3D_U64(0x40761d14)
#define Z63_R3D_SLOT10_STOCK    R3D_U32(0xb876d908)
#define Z63_R3D_SLOT11_VA       R3D_U64(0x407618ec)
#define Z63_R3D_SLOT11_STOCK    R3D_U32(0x71001d1f)
#define Z63_R3D_SLOT12_VA       R3D_U64(0x40761944)
#define Z63_R3D_SLOT12_STOCK    R3D_U32(0xb8687939)
#define Z63_R3D_SLOT13_VA       R3D_U64(0x40762658)
#define Z63_R3D_SLOT13_STOCK    R3D_U32(0x7100191f)
#define Z63_R3D_SLOT14_VA       R3D_U64(0x40762674)
#define Z63_R3D_SLOT14_STOCK    R3D_U32(0x3868692b)
/* Slot 15 (0x40d1b764) is 12 bytes before prores_grades RWPR_DESCRIBE_CALL (0x40d1b770).
 * Only 0x40d1b764 is rewritten; 0x40d1b768/0x40d1b76c/0x40d1b770 stay untouched. */
#define Z63_R3D_SLOT15_VA       R3D_U64(0x40d1b764)
#define Z63_R3D_SLOT15_STOCK    R3D_U32(0x350015c8)
#define Z63_R3D_SLOT16_VA       R3D_U64(0x40cf003c)
#define Z63_R3D_SLOT16_STOCK    R3D_U32(0x7100093f)
#define Z63_R3D_SLOT17_VA       R3D_U64(0x40cf007c)
#define Z63_R3D_SLOT17_STOCK    R3D_U32(0xd282b201)
#define Z63_R3D_SLOT18_VA       R3D_U64(0x40cf0080)
#define Z63_R3D_SLOT18_STOCK    R3D_U32(0xf2a856e1)
#define Z63_R3D_SLOT19_VA       R3D_U64(0x40cf0084)
#define Z63_R3D_SLOT19_STOCK    R3D_U32(0xf2c00001)
#define Z63_R3D_SLOT20_VA       R3D_U64(0x40cf0088)
#define Z63_R3D_SLOT20_STOCK    R3D_U32(0xf2e00001)
#define Z63_R3D_SLOT21_VA       R3D_U64(0x4035268c)
#define Z63_R3D_SLOT21_STOCK    R3D_U32(0x7100111f)
#define Z63_R3D_SLOT22_VA       R3D_U64(0x403526a8)
#define Z63_R3D_SLOT22_STOCK    R3D_U32(0x3868692b)
#define Z63_R3D_SLOT23_VA       R3D_U64(0x408bc518)
#define Z63_R3D_SLOT23_STOCK    R3D_U32(0x7100301f)
#define Z63_R3D_SLOT24_VA       R3D_U64(0x40ceb32c)
#define Z63_R3D_SLOT24_STOCK    R3D_U32(0x54000220)
#define Z63_R3D_SLOT25_VA       R3D_U64(0x408bc4b0)
#define Z63_R3D_SLOT25_STOCK    R3D_U32(0x7100329f)

/* --- Cave stub continuation targets in stock NOR --- */
#define Z63_R3D_TENC_DEFAULT    R3D_U64(0x40e9938c)
#define Z63_R3D_TENC_NRAW_CONT  R3D_U64(0x40e99374)
#define Z63_R3D_APP1_RESUME     R3D_U64(0x40761d18)
#define Z63_R3D_APP2_RESUME     R3D_U64(0x40761948)
#define Z63_R3D_APPD_RESUME     R3D_U64(0x40762678)
#define Z63_R3D_SVC_NRAW        R3D_U64(0x40d1b814)
#define Z63_R3D_SVC_DEFAULT     R3D_U64(0x40d1ba1c)
#define Z63_R3D_SVC_PRORES_FALL R3D_U64(0x40d1b768)
#define Z63_R3D_TPL_RESUME      R3D_U64(0x40cf00f8)
#define Z63_R3D_DCF_JOIN        R3D_U64(0x408bc520)
#define Z63_R3D_CONT_RESUME     R3D_U64(0x403526ac)
#define Z63_R3D_FOURCC_NRAW     R3D_U64(0x40ceb370)
#define Z63_R3D_FOURCC_NEXT     R3D_U64(0x40ceb330)
#define Z63_R3D_FOURCC_JOIN     R3D_U64(0x40ceb380)

#endif
