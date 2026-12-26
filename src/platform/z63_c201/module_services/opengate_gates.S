/* PIE-safe AArch64 tail adapters for z63.opengate v2 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * Route sites (all non-link B replacements):
 *   Z63_OG_GEOM_TAIL_D78C_SITE -> fx_z63_og_tail_d78c -> Z63_OG_STOCK_SZ_DD44
 *   Z63_OG_GEOM_TAIL_D804_SITE -> fx_z63_og_tail_d804 -> Z63_OG_STOCK_SZ_E078
 *   Z63_OG_GEOM_TAIL_DA18_SITE -> fx_z63_og_tail_da18 -> Z63_OG_STOCK_SZ_E184
 *
 * Note: fx_z63_imenu_dial_cur_gate (which was mistakenly appended to the
 * legacy opengate_routes.S) is intentionally excluded from this file. */
#include "opengate_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

/* FX_CARD_ROUTE_GATE_PREFIX already popped the veneer's x16/x17 before
 * branching here, so save the caller's registers directly. */
.macro og_tail_begin name
.p2align 2
.global \name
.type \name,%function
\name:
    stp x29, x30, [sp, #-0xB0]!
    stp x0, x1, [sp, #0x10]
    stp x2, x3, [sp, #0x20]
    stp x4, x5, [sp, #0x30]
    stp x6, x7, [sp, #0x40]
    stp x8, x9, [sp, #0x50]
    stp x10, x11, [sp, #0x60]
    stp x12, x13, [sp, #0x70]
    stp x14, x15, [sp, #0x80]
    stp x16, x17, [sp, #0x90]
    mrs x16, nzcv
    str x16, [sp, #0xA0]
.endm

/* Save-slot update for caller-saved registers (x0..x17). */
.macro og_set_saved reg, stock, open, size
    mov w0, #\stock
    mov w1, #\open
    mov w2, #\size
    bl fx_z63_opengate_value
    str x0, [sp, #(0x10 + 8 * \reg)]
.endm

/* Direct update for callee-saved registers (x19..x28), which AAPCS64 C calls
 * preserve across og_tail_begin / og_tail_end. */
.macro og_set_callee reg, stock, open, size
    mov w0, #\stock
    mov w1, #\open
    mov w2, #\size
    bl fx_z63_opengate_value
    mov x\reg, x0
.endm

.macro og_tail_end name, target
    ldr x16, [sp, #0xA0]
    msr nzcv, x16
    ldp x0, x1, [sp, #0x10]
    ldp x2, x3, [sp, #0x20]
    ldp x4, x5, [sp, #0x30]
    ldp x6, x7, [sp, #0x40]
    ldp x8, x9, [sp, #0x50]
    ldp x10, x11, [sp, #0x60]
    ldp x12, x13, [sp, #0x70]
    ldp x14, x15, [sp, #0x80]
    ldp x16, x17, [sp, #0x90]
    ldp x29, x30, [sp], #0xB0
    PIE_JUMP \target
.size \name, .-\name
.endm

/* (site register, stock rows, open rows, plan kind). */
og_tail_begin fx_z63_og_tail_d78c
og_set_callee 20, 3432, 4040, 6     /* N-RAW 6K size readout rows */
og_tail_end fx_z63_og_tail_d78c, Z63_OG_STOCK_SZ_DD44

og_tail_begin fx_z63_og_tail_d804
og_set_callee 23, 3432, 4040, 4     /* 4K size readout rows */
og_set_callee 20, 2288, 2692, 4     /* 4K size reduced rows */
og_tail_end fx_z63_og_tail_d804, Z63_OG_STOCK_SZ_E078

og_tail_begin fx_z63_og_tail_da18
og_set_callee 20, 3432, 4040, 6     /* size readout rows (plan 5 branch) */
og_set_saved  13, 3402, 4032, 6     /* size active rows (plan 5 branch) */
og_tail_end fx_z63_og_tail_da18, Z63_OG_STOCK_SZ_E184

/* Both copies end in str x8, [x19, #0x10], then restore x30/x19 from the
 * stock frame. Only the 422 row passes through the grade writer's rate gate. */
.macro og_row_store name, file, epilog
.p2align 2
.global \name
.type \name,%function
\name:
    str x0, [sp, #-16]!
.if \file == 4
    mov x0, x8
    bl rwpr_current_rate
    mov x1, x0
.else
    mov x1, x8
.endif
    mov x0, x19
    mov w2, #\file
    bl og_i_prores_row_bps
    mov x8, x0
    ldr x0, [sp], #16
    str x8, [x19, #0x10]
    PIE_JUMP \epilog
.size \name, .-\name
.endm

og_row_store fx_z63_og_prores_row_store_gate, 4, Z63_OG_PRORES_ROW_EPILOG
og_row_store fx_z63_og_prores_raw_row_store_gate, 5, Z63_OG_PRORES_RAW_ROW_EPILOG
