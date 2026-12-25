/* PIE-safe layer switch gate for camera.display.scene / camera.stabilizer.guide. */
#include "ms_addrs.h"
.text
.p2align 2
.global fx_z63_layer_switch_gate
.type fx_z63_layer_switch_gate,%function
fx_z63_layer_switch_gate:
    sub sp, sp, #176
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x30, [sp, #144]
    mrs x9, nzcv
    str x9, [sp, #160]
    mov x0, sp
    bl fx_z63_layer_switched
    ldr x9, [sp, #160]
    msr nzcv, x9
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x30, [sp, #144]
    add sp, sp, #176
    ldr x8, [x0, #8]
    ldr x16, 99f
    br x16
    .balign 8
99: .quad Z63_LAYER_SWITCH_RESUME
.size fx_z63_layer_switch_gate, .-fx_z63_layer_switch_gate
