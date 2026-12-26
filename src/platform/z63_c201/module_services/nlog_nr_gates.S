/* PIE-safe AArch64 entry gate for z63.nlog_nr v2 on Z6III C2.01.
 * Replaces the 0x40f10f10 BL with a frame-level fix-up, then tail-jumps to
 * stock 0x40f1d988 using a 64-bit literal indirect jump (PIE_JUMP) so DDR Port
 * placement >24 GiB from NOR never overflows b/bl. */
#include "nlog_nr_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.p2align 2
.global fx_z63_nlog_nr_frame
.type fx_z63_nlog_nr_frame,%function
fx_z63_nlog_nr_frame:
    sub sp, sp, #0xa0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x29, x30, [sp, #0x90]
    mov x0, x19
    mov x1, x20
    mov w2, w21
    bl fx_z63_nlog_nr_frame_c
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldp x16, x17, [sp, #0x80]
    ldp x29, x30, [sp, #0x90]
    add sp, sp, #0xa0
    PIE_JUMP Z63_NLOG_NR_STOCK_FRAME
.size fx_z63_nlog_nr_frame, .-fx_z63_nlog_nr_frame
