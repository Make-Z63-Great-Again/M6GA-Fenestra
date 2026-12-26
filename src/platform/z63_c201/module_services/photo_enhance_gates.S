/* PIE-safe AArch64 gates for camera.photo.enhance v2 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl. */
#include "photo_enhance_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

/* Replaces tail branch at Z63_PE_EXPOSURE_SITE.
 * Filters (key=w0, value=w1) for Shutter/ISO/FNumber while enabled, then
 * jumps to stock setter leaf Z63_PE_STOCK_SET. */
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
    PIE_JUMP Z63_PE_STOCK_SET
.size fx_z63_photo_exposure_gate, .-fx_z63_photo_exposure_gate

/* Replaces CBZ at Z63_PE_LENR_SITE.
 * Consults fx_z63_photo_lenr_should_run(stock_on=w0, exposure_units=[sp+0x7c]).
 * Note: 0x7c = 0x1c original offset + 0x60 frame saved here. */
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
    PIE_JUMP Z63_PE_STOCK_LENR_SKIP
2:
    PIE_JUMP Z63_PE_STOCK_LENR_RUN
.size fx_z63_photo_lenr_gate, .-fx_z63_photo_lenr_gate
