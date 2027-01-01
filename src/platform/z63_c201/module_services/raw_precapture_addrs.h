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

/* --- DRAM / external alias windows & shadow object --- */
#define Z63_PC_RAM_LO              PC_U64(0xa00000000)
#define Z63_PC_RAM_HI              PC_U64(0xa40000000)
#define Z63_PC_EXT_LO              PC_U64(0x840000000)
#define Z63_PC_EXT_HI              PC_U64(0x900000000)
#define Z63_PC_ALIAS               PC_U64(0x400000000)

/* --- Capture call sites (independent of the UI-only quality selector) --- */
#define Z63_PC_MARK_SITE           PC_U64(0x40f7f3e4)
#define Z63_PC_MARK_STOCK          PC_U32(0x97ffc3fc)

#define Z63_PC_KEEP_SITE           PC_U64(0x40e89878)
#define Z63_PC_KEEP_STOCK          PC_U32(0x9406f0e7)

#define Z63_PC_RESTORE_SITE        PC_U64(0x40e89884)
#define Z63_PC_RESTORE_STOCK       PC_U32(0x97f7c35b)

#define Z63_PC_FILL_SITE           PC_U64(0x40e91de0)
#define Z63_PC_FILL_STOCK          PC_U32(0x94000019)

#define Z63_PC_SHOT_SITE           PC_U64(0x40eab964)
#define Z63_PC_SHOT_STOCK          PC_U32(0x9405610e)
#define Z63_PC_SHOT_HS_SITE        PC_U64(0x40eabb98)
#define Z63_PC_SHOT_HS_STOCK       PC_U32(0x94056081)
#define Z63_PC_HS_JPEG_TIER        PC_U32(0x04000f64)

/* --- Stock NOR function targets --- */
#define Z63_PC_SELECTOR            PC_U64(0xa03d57150)
#define Z63_PC_STOCK_FILES         PC_U64(0x40e818a0)
#define Z63_PC_STOCK_SHOT_GET      PC_U64(0x41003d9c)
#define Z63_PC_STOCK_MARK          PC_U64(0x40f703d4)
#define Z63_PC_STOCK_FREE          PC_U64(0x41045c14)
#define Z63_PC_STOCK_NOW           PC_U64(0x40c7a5f0)
#define Z63_PC_STOCK_FILL          PC_U64(0x40e91e44)
#define Z63_PC_STOCK_HSFC          PC_U64(0x403bdd94)
#define Z63_PC_STOCK_SETTING_GET   PC_U64(0x403ffcd0)
#define Z63_PC_STOCK_DISPLAY_GET   PC_U64(0x4040a8f8)

/* C2.01 d3 after full press. These are read-only inputs to the stock calculators. */
#define Z63_PC_POST_CHOICE         PC_U32(0x02001a07)
#define Z63_PC_BURST_STATE         PC_U64(0xa03d84f5c)
#define Z63_PC_BURST_DRIVE         PC_U64(0xa03d84f7c)
#define Z63_PC_BURST_RELEASE       PC_U64(0xa03d84fd4)
#define Z63_PC_STOCK_BURST_COUNT   PC_U64(0x40f82990)
#define Z63_PC_STOCK_BURST_READ    PC_U64(0x41003d6c)

/* Post-release selection, read-only snapshots from the stock producer. */
#define Z63_PC_RUN_STATE          PC_U64(0xa03d80fe0)
#define Z63_PC_RUN_SELECTED       PC_U64(0xa03d811c8)
#define Z63_PC_RUN_REQUEST        PC_U64(0xa03d811c4)
#define Z63_PC_RUN_FLIGHT         PC_U64(0xa03d849d8)
#define Z63_PC_RUN_AVAILABLE      PC_U64(0xa0293d850)
#define Z63_PC_RUN_POOL           PC_U64(0xa03d84fd8)
#define Z63_PC_STOCK_STOP         PC_U64(0x40f831a8)

#endif
