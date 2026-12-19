/* C2.01 Item 51 photo-enhancement runtime gates.
 *
 * 0x403FFCD4 is the common DSID setter tail branch.  On every call the C
 * filter sees (key, value); all keys other than Shutter/ISO/FNumber, and all
 * calls while photo_enhance is Off, pass the original arguments to the stock
 * leaf 0x410DF3D0.
 *
 * 0x406294A8 is the interval-duration CBZ that decides whether to add LENR
 * dark-frame time.  The gate reproduces CBZ when disabled and consults the
 * dark-current model only while Extended is active.
 */
.section .text.photo_enhance_routes,"ax",%progbits
.p2align 2
.global fx_z63_photo_exposure_gate
.type fx_z63_photo_exposure_gate,%function
fx_z63_photo_exposure_gate:
    sub sp, sp, #80
    str x30, [sp]
    stp x0, x1, [sp, #16]
    stp x2, x3, [sp, #32]
    stp x4, x5, [sp, #48]
    stp x6, x7, [sp, #64]
    bl fx_z63_photo_exposure_filter
    mov w9, w0
    ldp x0, x1, [sp, #16]
    mov w1, w9
    ldp x2, x3, [sp, #32]
    ldp x4, x5, [sp, #48]
    ldp x6, x7, [sp, #64]
    ldr x30, [sp]
    add sp, sp, #80
    b fx_z63_photo_stock_set
.size fx_z63_photo_exposure_gate, .-fx_z63_photo_exposure_gate

.p2align 2
.global fx_z63_photo_lenr_gate
.type fx_z63_photo_lenr_gate,%function
fx_z63_photo_lenr_gate:
    sub sp, sp, #96
    stp x30, x0, [sp]
    stp x1, x2, [sp, #16]
    stp x3, x4, [sp, #32]
    stp x5, x6, [sp, #48]
    stp x7, x8, [sp, #64]
    ldr w1, [sp, #0x7c]
    bl fx_z63_photo_lenr_should_run
    mov w9, w0
    ldp x7, x8, [sp, #64]
    ldp x5, x6, [sp, #48]
    ldp x3, x4, [sp, #32]
    ldp x1, x2, [sp, #16]
    ldp x30, x0, [sp]
    add sp, sp, #96
    cbnz w9, 2f
    b fx_z63_photo_stock_lenr_skip
2:
    b fx_z63_photo_stock_lenr_run
.size fx_z63_photo_lenr_gate, .-fx_z63_photo_lenr_gate
