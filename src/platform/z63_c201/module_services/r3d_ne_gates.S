/* Shared dispatch after either preallocation or fresh allocation. */
#include "r3d_ne_addrs.h"
.text
.p2align 2
.global fx_z63_r3d_prepare_gate
.type fx_z63_r3d_prepare_gate,%function
fx_z63_r3d_prepare_gate:
    stp x0, x1, [sp, #-0x90]!
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x9, x10, [sp, #0x40]
    stp x11, x12, [sp, #0x50]
    stp x13, x14, [sp, #0x60]
    stp x15, x17, [sp, #0x70]
    stp x18, x30, [sp, #0x80]
    ldr w0, [x26]
    ldr w1, [x21, #0x20]
    bl fx_z63_r3d_prepare
    mov w8, w0
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x9, x10, [sp, #0x40]
    ldp x11, x12, [sp, #0x50]
    ldp x13, x14, [sp, #0x60]
    ldp x15, x17, [sp, #0x70]
    ldp x18, x30, [sp, #0x80]
    ldp x0, x1, [sp], #0x90
    ldr x16, 99f
    br x16
    .balign 8
99: .quad Z63_R3D_PREPARE_RESUME
