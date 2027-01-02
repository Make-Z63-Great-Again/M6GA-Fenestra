/* Verified Nikon Z6III C2.01 addresses for the video_color_lut service group:
 *   - camera.video.color v2 (log curve caves/slots, M1, ProRes, labels, NCTG, VA)
 *   - camera.video.tone v1 (+ z63.tone v1 compatibility)
 *   - camera.video.log_display v2 (menu labels slots 2/3)
 *
 * Shared by C adapters and PIE-safe video_color_gates.S so R-ARCH-11 sees zero
 * raw firmware hex addresses inside .c files. */
#ifndef FENESTRA_Z63_VIDEO_COLOR_ADDRS_H
#define FENESTRA_Z63_VIDEO_COLOR_ADDRS_H

#ifdef __ASSEMBLER__
#define VC_U64(x) x
#define VC_U32(x) x
#else
#include <stdint.h>
#define VC_U64(x) UINT64_C(x)
#define VC_U32(x) UINT32_C(x)
#endif

/* --- Native video setting accessors (shared by video_tone / VA / interlock) --- */
#define Z63_VC_VIDEO_GET            VC_U64(0x41006700)
#define Z63_VC_VIDEO_SET            VC_U64(0x403ffcd4)

/* --- Log curve dual-cave region & 3 BL-memcpy hook slots --- */
#define Z63_VC_LOG_CAVE_SIZE        VC_U32(0x800)
#define Z63_VC_LOG_CAVE_LOG3G10     VC_U64(0x416f1000)
#define Z63_VC_LOG_CAVE_SLOG3       VC_U64(0x416f1800)

#define Z63_VC_LOG_RGB_COPY_SITE    VC_U64(0x411272d0)
#define Z63_VC_LOG_RGB_COPY_STOCK   VC_U32(0x941450bc)
#define Z63_VC_LOG_NLG_A_SITE       VC_U64(0x411216b4)
#define Z63_VC_LOG_NLG_A_STOCK      VC_U32(0x941467c3)
#define Z63_VC_LOG_NLG_B_SITE       VC_U64(0x411258d4)
#define Z63_VC_LOG_NLG_B_STOCK      VC_U32(0x9414573b)

#define Z63_VC_LOG_NLOG_ROW0        VC_U64(0xa029e93cc)
#define Z63_VC_LOG_NLG_ROW1         VC_U64(0xa029ea808)

/* --- Log pipeline: M1 colour matrix (2 BL sites -> 0x4111CD60) --- */
#define Z63_VC_LOG_M1_SITE0         VC_U64(0x4111c7a8)
#define Z63_VC_LOG_M1_STOCK0        VC_U32(0x9400016e)
#define Z63_VC_LOG_M1_SITE1         VC_U64(0x4111ea5c)
#define Z63_VC_LOG_M1_STOCK1        VC_U32(0x97fff8c1)
#define Z63_VC_LOG_STOCK_M1         VC_U64(0x4111cd60)

/* --- H.265 / ProRes MOV writer: copy an existing colr payload --- */
#define Z63_VC_LOG_COLR_COPY_SITE         VC_U64(0x40cef6b0)
#define Z63_VC_LOG_COLR_COPY_STOCK        VC_U32(0x97ffd96c)
#define Z63_VC_LOG_COLR_COPY_H265_4K_SITE VC_U64(0x40cef8b0)
#define Z63_VC_LOG_COLR_COPY_H265_4K_STOCK VC_U32(0x97ffd8ec)
#define Z63_VC_LOG_COLR_COPY_PRORES_SITE  VC_U64(0x40cefda0)
#define Z63_VC_LOG_COLR_COPY_PRORES_STOCK VC_U32(0x97ffd7b0)
#define Z63_VC_LOG_COLR_STOCK_COPY        VC_U64(0x40ce5c60)

/* --- Log pipeline: ProRes 422 colour keys (kc / copy / next) --- */
#define Z63_VC_PRORES_KC_SITE       VC_U64(0x406f4ef0)
#define Z63_VC_PRORES_KC_STOCK      VC_U32(0x14000005)
#define Z63_VC_PRORES_STOCK_KC      VC_U64(0x406f4f04)

#define Z63_VC_PRORES_COPY_SITE     VC_U64(0x406f54a8)
#define Z63_VC_PRORES_COPY_STOCK    VC_U32(0x943d1846)
#define Z63_VC_STOCK_MEMCPY         VC_U64(0x4163b5c0)

#define Z63_VC_PRORES_NEXT_SITE     VC_U64(0x406f54b0)
#define Z63_VC_PRORES_NEXT_STOCK    VC_U32(0x14000033)
#define Z63_VC_PRORES_STOCK_NEXT    VC_U64(0x406f557c)

#define Z63_VC_PRORES_NLOG_KEY      VC_U64(0x441ba681)

/* --- Log pipeline: file-type menu labels slots 0/1 (2 BL sites -> 0x404066C8) --- */
#define Z63_VC_LOG_LABEL0_SITE      VC_U64(0x40590294)
#define Z63_VC_LOG_LABEL0_STOCK     VC_U32(0x97f9d90d)
#define Z63_VC_LOG_LABEL1_SITE      VC_U64(0x40590304)
#define Z63_VC_LOG_LABEL1_STOCK     VC_U32(0x97f9d8f1)

/* --- camera.video.log_display: menu labels slots 2/3 (2 BL sites -> 0x404066C8) --- */
#define Z63_VC_LOG_DISP_LABEL0_SITE  VC_U64(0x4059037c)
#define Z63_VC_LOG_DISP_LABEL0_STOCK VC_U32(0x97f9d8d3)
#define Z63_VC_LOG_DISP_LABEL1_SITE  VC_U64(0x4059043c)
#define Z63_VC_LOG_DISP_LABEL1_STOCK VC_U32(0x97f9d8a3)

/* Live view Log icons and PNG lookup. */
#define Z63_VC_HUD_VALUE1_SITE VC_U64(0x402f844c)
#define Z63_VC_HUD_VALUE1_STOCK VC_U32(0x9400033d)
#define Z63_VC_HUD_VALUE2_SITE VC_U64(0x402f87dc)
#define Z63_VC_HUD_VALUE2_STOCK VC_U32(0x940002c7)
#define Z63_VC_HUD_INDEX0_SITE VC_U64(0x40329cb4)
#define Z63_VC_HUD_INDEX0_STOCK VC_U32(0x94003f6b)
#define Z63_VC_HUD_INDEX1_SITE VC_U64(0x40336db4)
#define Z63_VC_HUD_INDEX1_STOCK VC_U32(0x94000b2b)
#define Z63_VC_HUD_INDEX2_SITE VC_U64(0x40336f3c)
#define Z63_VC_HUD_INDEX2_STOCK VC_U32(0x94000ac9)
#define Z63_VC_HUD_INDEX3_SITE VC_U64(0x4034eaec)
#define Z63_VC_HUD_INDEX3_STOCK VC_U32(0x97ffabdd)
/* C2.01 native HUD refresh table, entry 36, and its no-argument handler. */
#define Z63_VC_HUD_REFRESH_SLOT VC_U64(0x42ba36c8)
#define Z63_VC_HUD_REFRESH_FN VC_U64(0x40431010)
#define Z63_VC_HUD_REFRESH_FIRST VC_U32(0xa9be57fe)
#define Z63_VC_HUD_REFRESH_LAST VC_U64(0x404311f4)
#define Z63_VC_HUD_REFRESH_TAIL VC_U32(0x140011c8)
#define Z63_VC_HUD_LV_SITE VC_U64(0x404310a8)
#define Z63_VC_HUD_LV_STOCK VC_U32(0x14000040)
#define Z63_VC_HUD_LV_RESUME VC_U64(0x404311a8)
#define Z63_VC_HUD_VALUE1_FN VC_U64(0x402f9140)
#define Z63_VC_HUD_VALUE2_FN VC_U64(0x402f92f8)
#define Z63_VC_HUD_INDEX_FN VC_U64(0x40339a60)
#define Z63_VC_HUD_INDEX_SLOT VC_U64(0xa02fc0d78)
#define Z63_VC_HUD_INDEX_READY VC_U64(0x40339b30)

#define Z63_VC_STOCK_TEXT_STORE     VC_U64(0x404066c8)

/* --- Log pipeline: NCTG RAM descriptor slots 17/56 --- */
#define Z63_VC_NCTG_DESC17_FN       VC_U64(0xa029935b0)
#define Z63_VC_NCTG_DESC56_FN       VC_U64(0xa02993f70)
#define Z63_VC_NCTG_STOCK_TAG       VC_U64(0x40707108)
#define Z63_VC_NCTG_STOCK_NAME      VC_U64(0x40707ea8)

/* --- View Assist matrix/curve join hooks (non-PC-relative displaced words) --- */
#define Z63_VC_VA_MATRIX_SITE       VC_U64(0x402d8ee4)
#define Z63_VC_VA_MATRIX_STOCK      VC_U32(0xd289c508) /* mov x8, #0x4e28 */
#define Z63_VC_VA_MATRIX_RESUME     VC_U64(0x402d8ee8)

#define Z63_VC_VA_CURVE_SITE        VC_U64(0x402d9078)
#define Z63_VC_VA_CURVE_STOCK       VC_U32(0xf9400135) /* ldr x21, [x9] */
#define Z63_VC_VA_CURVE_RESUME      VC_U64(0x402d907c)

/* View Assist cache state & variant bytes */
#define Z63_VC_VA_INDEX_BYTE        VC_U64(0xa02fa4f9e)
#define Z63_VC_VA_CACHE_BYTE        VC_U64(0xa02fa4fa1)
#define Z63_VC_VA_VARIANT_WORD      VC_U64(0xa028104d0)

/* --- Reference only: video_color_lut photo_log curve BL sites
 * (NOT registered as camera.photo.log; mainline photo_finish.c owns that slot) --- */
#define Z63_VC_REF_PHOTO_LOG_SITE0  VC_U64(0x41121670)
#define Z63_VC_REF_PHOTO_LOG_STOCK0 VC_U32(0x940016f8)
#define Z63_VC_REF_PHOTO_LOG_SITE1  VC_U64(0x41125890)
#define Z63_VC_REF_PHOTO_LOG_STOCK1 VC_U32(0x94000670)
#define Z63_VC_REF_PHOTO_LOG_CURVE  VC_U64(0x41127250)

#endif /* FENESTRA_Z63_VIDEO_COLOR_ADDRS_H */
