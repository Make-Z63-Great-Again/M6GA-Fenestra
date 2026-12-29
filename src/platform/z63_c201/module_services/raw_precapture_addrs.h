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

/* --- Stock NOR function targets --- */
#define Z63_PC_STOCK_MARK          PC_U64(0x40f703d4)
#define Z63_PC_STOCK_FREE          PC_U64(0x41045c14)
#define Z63_PC_STOCK_NOW           PC_U64(0x40c7a5f0)
#define Z63_PC_STOCK_FILL          PC_U64(0x40e91e44)
#define Z63_PC_STOCK_HSFC          PC_U64(0x403bdd94)
#define Z63_PC_STOCK_SETTING_GET   PC_U64(0x403ffcd0)
#define Z63_PC_STOCK_DISPLAY_GET   PC_U64(0x4040a8f8)

#endif
