/* Entry code of the services whose place in the firmware is not a plain call with C arguments. */
.text

/* At a function's entry: the service may change x0..x8, then the function's first instruction and the rest of it. */
.macro ENTRY_GATE name, service, next, first:vararg
    GATE \name, \service, \next, 0, \first
.endm
/* may_skip: with an answer other than 0 the function is left out; its answer is then the frame's x0 */
.macro GATE name, service, next, may_skip, first:vararg
.p2align 2
.global \name
.type \name,%function
\name:
    sub sp, sp, #80
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x30, [sp, #64]
    mov x0, sp
    bl \service
    .if \may_skip
    cbnz w0, 2f
    .endif
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x30, [sp, #64]
    add sp, sp, #80
    \first
    b \next
    .if \may_skip
2:  ldr x0, [sp, #0]
    ldr x30, [sp, #72]
    add sp, sp, #80
    ret
    .endif
.size \name, .-\name
.endm

/* The interface theme. Its drawing: a filled box, an icon, a tab tile's colour lookup. */
ENTRY_GATE fx_z63_theme_box_gate, fx_z63_theme_box, fx_z63_theme_box_resume, sub sp, sp, #0x40
ENTRY_GATE fx_z63_theme_draw_gate, fx_z63_theme_draw, fx_z63_theme_draw_resume, sub sp, sp, #0x1b0
ENTRY_GATE fx_z63_theme_tile_gate, fx_z63_theme_tile, fx_z63_theme_colour, nop

/* The end of the erase function: x20 the rectangle, x19 the surface's size, [sp, #0x2c] what was erased. */
.p2align 2
.global fx_z63_theme_erase_gate
.type fx_z63_theme_erase_gate,%function
fx_z63_theme_erase_gate:
    stp x0, x1, [sp, #-16]!
    mov x0, x20
    mov x1, x19
    ldr w2, [sp, #0x3c]
    bl fx_z63_theme_erased
    ldp x0, x1, [sp], #16
    ldp x20, x19, [sp, #0x30]
    b fx_z63_theme_erase_resume
.size fx_z63_theme_erase_gate, .-fx_z63_theme_erase_gate

/* Two small functions that read a colour (w0) from the camera's own palette: through the palette variable instead. */
.p2align 2
.global fx_z63_theme_colour_gate
.type fx_z63_theme_colour_gate,%function
fx_z63_theme_colour_gate:
    ldr x8, 9f
    ldr x8, [x8]
    ldr w0, [x8, w0, uxtw #2]
    ret
.size fx_z63_theme_colour_gate, .-fx_z63_theme_colour_gate
.global fx_z63_theme_faded_gate
.type fx_z63_theme_faded_gate,%function
fx_z63_theme_faded_gate:                /* w1: opacity, above 255: the colour as it is */
    ldr x8, 9f
    ldr x8, [x8]
    ldr w0, [x8, w0, uxtw #2]
    cmp w1, #0xff
    b.hi 1f
    b fx_z63_theme_faded_resume
1:  ret
.size fx_z63_theme_faded_gate, .-fx_z63_theme_faded_gate
.p2align 3
9:  .quad 0xa0305f8d8
