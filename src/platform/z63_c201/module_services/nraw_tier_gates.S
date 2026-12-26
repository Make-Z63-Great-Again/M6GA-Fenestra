/* PIE-safe AArch64 entry gates for camera.video.codec_nraw v2 on Z6III C2.01.
 *
 * Uses PC-relative calls into C adapters and a 64-bit literal indirect jump
 * (PIE_JUMP) back to NOR so DDR Port placement >24 GiB from NOR never
 * overflows b/bl. No absolute pointer tables or hardcoded hex addresses. */
#include "nraw_tier_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

/* Replaces stock BL sites at Z63_NRAW_BL1_SITE and Z63_NRAW_BL2_SITE.
 * Preserves x0..x7 into fx_z63_nraw_budget and returns to the BL caller. */
.p2align 2
.global fx_z63_nraw_budget_gate
.type fx_z63_nraw_budget_gate,%function
fx_z63_nraw_budget_gate:
    str x30, [sp, #-16]!
    bl fx_z63_nraw_budget
    ldr x30, [sp], #16
    ret
.size fx_z63_nraw_budget_gate, .-fx_z63_nraw_budget_gate

/* Replaces the final bps store at Z63_NRAW_ROW_STORE_SITE (str x8, [x19, #0x10]).
 * [sp, #0xc] holds the row index, x8 the stock bps, x19 the destination row.
 * Z63_NRAW_ROW_EPILOG reloads x30 and x19 from the caller's stack frame. */
.p2align 2
.global fx_z63_nraw_row_store_gate
.type fx_z63_nraw_row_store_gate,%function
fx_z63_nraw_row_store_gate:
    ldr w0, [sp, #0xc]
    mov x1, x8
    bl fx_z63_r3d_nraw_row_bps
    str x0, [x19, #0x10]
    PIE_JUMP Z63_NRAW_ROW_EPILOG
.size fx_z63_nraw_row_store_gate, .-fx_z63_nraw_row_store_gate

/* Reads one u32 from Z63_NRAW_ROW_TABLE (46 rows x 6 u32 words). */
.p2align 2
.global fx_z63_nraw_stock_row_word
.type fx_z63_nraw_stock_row_word,%function
fx_z63_nraw_stock_row_word:
    ldr x16, 98f
    mov w17, #6
    madd w1, w0, w17, w1
    ldr w0, [x16, x1, lsl #2]
    ret
    .balign 8
98: .quad Z63_NRAW_ROW_TABLE
.size fx_z63_nraw_stock_row_word, .-fx_z63_nraw_stock_row_word
