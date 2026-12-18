/* C2.01 G4 writer route gates. The generated route word replaces a BL; the
 * gate saves LR (site + 4), calls the C adapter with the original x0..x7 and
 * returns to the stock continuation. The type site also passes x8 as the 9th
 * stack argument. */

.macro FX_PR_GATE name, adapter
.global \name
.type \name,%function
\name:
    str x30, [sp, #-16]!
    bl \adapter
    ldr x30, [sp], #16
    ret
.size \name, .-\name
.endm

FX_PR_GATE fx_z63_prores_template_gate, fx_z63_prores_template_route

/* BL sites whose callers rely on x1..x17 must restore the full caller frame
 * after the C adapter; the stock FourCC reader is documented to preserve it. */
.macro FX_PR_FRAME_GATE name, adapter
.global \name
.type \name,%function
\name:
    sub sp, sp, #160
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x29, x30, [sp, #144]
    mov x0, sp
    bl \adapter
    ldp x1, x2, [sp, #8]
    ldp x3, x4, [sp, #24]
    ldp x5, x6, [sp, #40]
    ldp x7, x8, [sp, #56]
    ldp x9, x10, [sp, #72]
    ldp x11, x12, [sp, #88]
    ldp x13, x14, [sp, #104]
    ldp x15, x16, [sp, #120]
    ldr x17, [sp, #136]
    ldp x29, x30, [sp, #144]
    add sp, sp, #160
    ret
.size \name, .-\name
.endm

FX_PR_FRAME_GATE fx_z63_prores_type_gate, fx_z63_prores_type_route_frame
FX_PR_FRAME_GATE fx_z63_prores_fourcc_gate, fx_z63_prores_fourcc_route_frame
