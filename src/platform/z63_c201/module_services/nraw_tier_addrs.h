/* Verified Nikon Z6III C2.01 addresses for camera.video.codec_nraw v2.
 * Shared by nraw_tier.c and PIE-safe nraw_tier_gates.S (R-ARCH-11 compliant:
 * zero raw firmware hex addresses inside .c or .S files). */
#ifndef FENESTRA_Z63_NRAW_TIER_ADDRS_H
#define FENESTRA_Z63_NRAW_TIER_ADDRS_H

#ifdef __ASSEMBLER__
#define NRW_U64(x) x
#define NRW_U32(x) x
#else
#include <stdint.h>
#define NRW_U64(x) UINT64_C(x)
#define NRW_U32(x) UINT32_C(x)
#endif

/* --- Hook sites (3 total: 2 BL budget call sites + 1 B row-store tail) --- */
#define Z63_NRAW_BL1_SITE        NRW_U64(0x40e678c4)
#define Z63_NRAW_BL1_STOCK       NRW_U32(0x94000112)
#define Z63_NRAW_BL2_SITE        NRW_U64(0x40e67a4c)
#define Z63_NRAW_BL2_STOCK       NRW_U32(0x940000b0)
#define Z63_NRAW_ROW_STORE_SITE  NRW_U64(0x40d2225c)
#define Z63_NRAW_ROW_STORE_STOCK NRW_U32(0xf9000a68)

/* --- Stock NOR function/table targets --- */
#define Z63_NRAW_STOCK_BUDGET    NRW_U64(0x40e67d0c)
#define Z63_NRAW_ROW_EPILOG      NRW_U64(0x40d22260)
#define Z63_NRAW_ROW_TABLE       NRW_U64(0x42b723b0)
#define Z63_NRAW_ROW_TABLE_ROWS  NRW_U32(46)
#define Z63_NRAW_ROW_TABLE_WORDS NRW_U32(6)
#define Z63_NRAW_VIDEO_GET       NRW_U64(0x41006700)

/* --- DRAM bounds for live budget request pointers --- */
#define Z63_NRAW_DRAM_MIN        NRW_U64(0xa00000000)
#define Z63_NRAW_DRAM_END        NRW_U64(0xa40000000)

/* --- Request layout & MovieFileType constants --- */
#define Z63_NRAW_REQUEST_SPAN    NRW_U32(0xC0)
#define Z63_NRAW_REQUEST_BUDGET  NRW_U32(0x88)
#define Z63_NRAW_REQUEST_FACTOR  NRW_U32(0xB8)
#define Z63_NRAW_FILE_TYPE_KEY   NRW_U32(0x06000f06)
#define Z63_NRAW_FILE_TYPE       NRW_U32(6)

#endif
