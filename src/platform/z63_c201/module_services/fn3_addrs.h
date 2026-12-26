/* Verified Nikon Z6III C2.01 address boundaries and filter constants for
 * camera.controls.fn3. Shared by fn3_svc.c and fn3_gates.S (R-ARCH-11).
 * Note: generated layout tables live exclusively in a local fn3_sites.h
 * (never committed with stock firmware bytes). */
#ifndef FENESTRA_Z63_FN3_ADDRS_H
#define FENESTRA_Z63_FN3_ADDRS_H

#ifdef __ASSEMBLER__
#define FN3_U64(x) x
#define FN3_U32(x) x
#else
#include <stdint.h>
#define FN3_U64(x) UINT64_C(x)
#define FN3_U32(x) UINT32_C(x)
#endif

/* Stock switch-report consumer and hook entry point for Fn1+Fn2 -> Fn3. */
#define Z63_FN3_REPORT_CONSUME FN3_U64(0x40d2b658)
#define Z63_FN3_REPORT_CAVE    FN3_U64(0x416f6000)
#define Z63_FN3_HOOK_SITE      FN3_U64(0x40d2bd94)
#define Z63_FN3_HOOK_STOCK     FN3_U32(0x17fffe31)

/* Managed DataService assignments, in f2, f3, g2 wire order. */
#define Z63_FN3_KEY_F2         FN3_U32(0x020015bf)
#define Z63_FN3_KEY_F3         FN3_U32(0x0200182d)
#define Z63_FN3_KEY_G2         FN3_U32(0x020015ca)
#define Z63_FN3_HOOK_PREV      FN3_U32(0xf9400400)

/* Bounded readable/writable address limits enforced by fn3_svc.c. */
#define Z63_FN3_READ_MIN       FN3_U64(0x40000000)
#define Z63_FN3_CODE_LIMIT     FN3_U64(0x43000000)
#define Z63_FN3_WORD_LIMIT     FN3_U64(0xa40000000)
#define Z63_FN3_TEXT_END       FN3_U64(0x41800000)
#define Z63_FN3_DATA_BASE      FN3_U64(0xa00000000)

/* Switch-report bit masks used by fn3_gates.S. */
#define Z63_FN3_KEY_BIT        FN3_U32(0x4000)
#define Z63_FN3_OUT_BIT        FN3_U32(0x2000)

#ifndef __ASSEMBLER__
#define Z63_FN3_CFG_REL_PATH   "FENESTRA\\FN3.CFG"
#define Z63_FN3_ALIAS_SLOTS    16u
#endif

#endif
