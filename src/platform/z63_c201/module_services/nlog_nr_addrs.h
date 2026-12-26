/* Verified Nikon Z6III C2.01 addresses for z63.nlog_nr v2.
 * Shared by nlog_nr.c and PIE-safe nlog_nr_gates.S (R-ARCH-11 compliant:
 * zero raw firmware hex addresses inside .c files). */
#ifndef FENESTRA_Z63_NLOG_NR_ADDRS_H
#define FENESTRA_Z63_NLOG_NR_ADDRS_H

#ifdef __ASSEMBLER__
#define NNR_U64(x) x
#define NNR_U32(x) x
#else
#include <stdint.h>
#define NNR_U64(x) UINT64_C(x)
#define NNR_U32(x) UINT32_C(x)
#endif

/* --- Catalog & tone constants --- */
#define Z63_NLOG_NR_FEATURE_ID     NNR_U32(38)
#define Z63_NLOG_NR_TONE_H265      NNR_U32(0x06000f3e)
#define Z63_NLOG_NR_TONE_PRORES    NNR_U32(0x06000f3d)
#define Z63_NLOG_NR_FILE_TYPE      NNR_U32(0x06000f06)
#define Z63_NLOG_NR_LEVEL          NNR_U32(0x40000301)

/* --- Hook sites (2 total, both BL) --- */
#define Z63_NLOG_NR_R115_SITE      NNR_U64(0x403b0394)
#define Z63_NLOG_NR_R115_STOCK     NNR_U32(0x94013e4f)
#define Z63_NLOG_NR_FRAME_SITE     NNR_U64(0x40f10f10)
#define Z63_NLOG_NR_FRAME_STOCK    NNR_U32(0x9400329e)

/* --- Stock NOR function targets --- */
#define Z63_NLOG_NR_STOCK_R115     NNR_U64(0x403ffcd0)
#define Z63_NLOG_NR_STOCK_LEVEL    NNR_U64(0x40f0c1d8)
#define Z63_NLOG_NR_STOCK_FRAME    NNR_U64(0x40f1d988)
#define Z63_NLOG_NR_VIDEO_GET      NNR_U64(0x41006700)
#define Z63_NLOG_NR_VIDEO_SET      NNR_U64(0x403ffcd4)

#endif
