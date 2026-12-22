/* Pre-hook at C2.01 display_layer_request (0x402b39c4, word 0xf9400408).
 * Fast-path checks atomic fx_z63_wf_armed and jumps straight back to 0x402b39c8
 * with the displaced ldr x8, [x0, #8] executed verbatim. */
.text
.p2align 2
.global fx_z63_wf_layer_request
.type fx_z63_wf_layer_request,%function
fx_z63_wf_layer_request:
    adrp x16, fx_z63_wf_armed
    add x16, x16, :lo12:fx_z63_wf_armed
    ldar w17, [x16]
    cbz w17, 1f

    sub sp, sp, #0xb0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x29, [sp, #0x90]
    str x30, [sp, #0xa0]
    bl fx_z63_wf_on_layer_request
    ldr x30, [sp, #0xa0]
    ldp x18, x29, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8, x9, [sp, #0x40]
    ldp x6, x7, [sp, #0x30]
    ldp x4, x5, [sp, #0x20]
    ldp x2, x3, [sp, #0x10]
    ldp x0, x1, [sp, #0x00]
    add sp, sp, #0xb0

1:
    ldr x8, [x0, #8]
    movz x16, #0x39c8
    movk x16, #0x402b, lsl #16
    br x16
.size fx_z63_wf_layer_request, .-fx_z63_wf_layer_request
