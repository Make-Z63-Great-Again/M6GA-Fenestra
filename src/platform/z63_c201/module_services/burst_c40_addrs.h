/* Verified Nikon Z6III C2.01 addresses and stock words for burst_c40.
 * Shared by burst_c40_svc.c and burst_c40_gates.S (R-ARCH-11).
 * Preimages verified by host/z63_burst_c40_preimages.py. */
#ifndef FENESTRA_Z63_BURST_C40_ADDRS_H
#define FENESTRA_Z63_BURST_C40_ADDRS_H

#ifdef __ASSEMBLER__
#define C40_U64(x) x
#define C40_U32(x) x
#else
#include <stdint.h>
#define C40_U64(x) UINT64_C(x)
#define C40_U32(x) UINT32_C(x)
#endif

/* Stock divider function and its two BL call sites. */
#define Z63_C40_DIVIDER        C40_U64(0x40f6d8bc)
#define Z63_C40_CALL0_SITE     C40_U64(0x40f6ab60)
#define Z63_C40_CALL0_STOCK    C40_U32(0x94000b57)
#define Z63_C40_CALL1_SITE     C40_U64(0x40f6b244)
#define Z63_C40_CALL1_STOCK    C40_U32(0x9400099e)

/* Sensor frame counter (plain RAM). */
#define Z63_C40_FRAME_COUNTER  C40_U64(0xa03d811d0)

/* C60 pre-release / remaining-shots / third count triples (18, 30, 60 -> 12, 20, 40). */
#define Z63_C40_PRE_COUNTS     C40_U64(0xa02b0e8e8)
#define Z63_C40_SHOTS_COUNTS   C40_U64(0x441c1c24)
#define Z63_C40_OTHER_COUNTS   C40_U64(0x441e2578)

/* Post-release C60 branch: mov w8,#60 -> #40, orr w9,wzr,#60 -> mov w9,#40. */
#define Z63_C40_POST_W8_SITE   C40_U64(0x40f829ec)
#define Z63_C40_POST_W8_STOCK  C40_U32(0x52800788)
#define Z63_C40_POST_W8_TARGET C40_U32(0x52800508)
#define Z63_C40_POST_W9_SITE   C40_U64(0x40f829f0)
#define Z63_C40_POST_W9_STOCK  C40_U32(0x321e0fe9)
#define Z63_C40_POST_W9_TARGET C40_U32(0x52800509)

/* Stock release state flags (plain RAM). */
#define Z63_C40_HALF_CONTACT   C40_U64(0xa03d8e97c)
#define Z63_C40_FULL_CONTACT   C40_U64(0xa03d8e980)
#define Z63_C40_RELEASE_STATE  C40_U64(0xa03d8ea40)
#define Z63_C40_BURST_STATE    C40_U64(0xa03d80fe0)
#define Z63_C40_BURST_QUEUED   C40_U64(0xa03d810a8)
#define Z63_C40_PENDING_LOW    C40_U64(0xa03d81260)
#define Z63_C40_PENDING_HIGH   C40_U64(0xa03d81264)

/* Boundary between XIP text/rodata and plain RAM data. */
#define Z63_C40_TEXT_END       C40_U64(0x41800000)
#define Z63_C40_DATA_BASE      C40_U64(0xa00000000)

#endif
