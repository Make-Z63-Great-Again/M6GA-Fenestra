/* Verified Nikon Z6III C2.01 addresses and instruction preimages for
 * camera.motion.gyro v1. Shared by gyro.c and PIE-safe gyro_gates.S so
 * R-ARCH-11 sees zero raw firmware hex addresses inside .c files. */
#ifndef FENESTRA_Z63_GYRO_ADDRS_H
#define FENESTRA_Z63_GYRO_ADDRS_H

#ifdef __ASSEMBLER__
#define GYRO_U64(x) x
#define GYRO_U32(x) x
#else
#include <stdint.h>
#define GYRO_U64(x) UINT64_C(x)
#define GYRO_U32(x) UINT32_C(x)
#endif

/* --- e-VR six-field capture site (b 0x41025488 after 6-axis block copy) --- */
#define Z63_GYRO_ROUTE_SITE         GYRO_U64(0x41025464)
#define Z63_GYRO_ROUTE_STOCK        GYRO_U32(0x14000009)
#define Z63_GYRO_ROUTE_RESUME       GYRO_U64(0x41025488)
#define Z63_GYRO_EVR_SAMPLE_OFFSET  GYRO_U64(0x1210)

/* Snapshot and seven-field auxiliary decode are populated before the gate.
 * The rolling history belongs to a different producer. Never write these. */
#define Z63_GYRO_SNAPSHOT_ADDR      GYRO_U64(0xa0407d1e0)
#define Z63_GYRO_AUX_ADDR           GYRO_U64(0xa0407d1c4)
#define Z63_GYRO_PUBLICATION_ADDR  GYRO_U64(0xa03d50280)
#define Z63_GYRO_HISTORY_ADDR       GYRO_U64(0xa03d51290)

/* BL sites for read-only observations after the stock calls return. */
#define Z63_GYRO_MIX_SITE          GYRO_U64(0x4104c4c4)
#define Z63_GYRO_MIX_STOCK         GYRO_U32(0x94001db1)
#define Z63_GYRO_MIX_FN            GYRO_U64(0x41053b88)
#define Z63_GYRO_EIS0_SITE         GYRO_U64(0x41155d80)
#define Z63_GYRO_EIS0_STOCK        GYRO_U32(0x97ffb783)
#define Z63_GYRO_EIS1_SITE         GYRO_U64(0x41155e2c)
#define Z63_GYRO_EIS1_STOCK        GYRO_U32(0x97ffb758)
#define Z63_GYRO_EIS_FN            GYRO_U64(0x41143b8c)

/* Ordinary movie descriptor open: BL to the existing stock card open.
 * Both H.26x and ProRes/RAW reach this call with create flags and archive mode. */
#define Z63_GYRO_MOVIE_OPEN_SITE    GYRO_U64(0x408b1e30)
#define Z63_GYRO_MOVIE_OPEN_STOCK   GYRO_U32(0x97e8c611)
#define Z63_GYRO_MOVIE_FLAGS        GYRO_U32(0x101)
#define Z63_GYRO_MOVIE_ATTR         GYRO_U32(0x20)

/* --- exFAT create thunk for movie path capture (mov w3, #1) --- */
#define Z63_GYRO_CREATE_SITE        GYRO_U64(0x40905de0)
#define Z63_GYRO_CREATE_STOCK       GYRO_U32(0x52800023)
#define Z63_GYRO_OPEN_CORE_RESUME   GYRO_U64(0x40905b4c)

/* --- Boot veneer window (legacy branch target check reference) --- */
#define Z63_GYRO_VENEER_BEGIN       GYRO_U64(0x401a0000)
#define Z63_GYRO_VENEER_END         GYRO_U64(0x401fd000)

/* --- Live movie state and recording format RAM observations --- */
#define Z63_GYRO_MOVIE_STATE_ADDR   GYRO_U64(0xa03d857e0)
#define Z63_GYRO_REC_FILE_TYPE_ADDR GYRO_U64(0xa03f0eee0)
#define Z63_GYRO_REC_SIZE_ADDR      GYRO_U64(0xa03f0efc4)

/* C2.01 file-type selectors 1..6 use different size/rate key pairs. */
#define Z63_GYRO_SIZE_0F02          GYRO_U64(0xa03f0eed0)
#define Z63_GYRO_SIZE_0F3F          Z63_GYRO_REC_SIZE_ADDR
#define Z63_GYRO_SIZE_0F41          GYRO_U64(0xa03f0efcc)
#define Z63_GYRO_SIZE_0F43          GYRO_U64(0xa03f0efd4)
#define Z63_GYRO_SIZE_0F4F          GYRO_U64(0xa03f0f114)
#define Z63_GYRO_SIZE_0F4E          GYRO_U64(0xa03f0f110)
#define Z63_GYRO_RATE_0F03          GYRO_U64(0xa03f0eed4)
#define Z63_GYRO_RATE_0F40          GYRO_U64(0xa03f0efc8)
#define Z63_GYRO_RATE_0F42          GYRO_U64(0xa03f0efd0)
#define Z63_GYRO_RATE_0F44          GYRO_U64(0xa03f0efd8)
#define Z63_GYRO_RATE_0F51          GYRO_U64(0xa03f0f11c)
#define Z63_GYRO_RATE_0F50          GYRO_U64(0xa03f0f118)

/* --- Verified C2.01 stock card I/O and heap allocator entry points --- */
#define Z63_GYRO_CARD_OPEN_FN       GYRO_U64(0x402e3674)
#define Z63_GYRO_CARD_WRITE_FN      GYRO_U64(0x402e37e0)
#define Z63_GYRO_CARD_CLOSE_FN      GYRO_U64(0x402e6240)
#define Z63_GYRO_CARD_REMOVE_FN     GYRO_U64(0x402e673c)
#define Z63_GYRO_CARD_RENAME_FN     GYRO_U64(0x402e66ec)

#endif
