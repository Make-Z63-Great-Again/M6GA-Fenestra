/* Fn1 + Fn2 -> Fn3 switch-report filter for Nikon Z6III C2.01 (PIE-safe).
 * Entered through the checked Port tail route. Its ordinary RAM state is
 * zero on boot and remains disabled until the owning plugin has restored
 * settings. No runtime code copy or writable instruction literal is needed. */
#include "fn3_addrs.h"

    .text
    .p2align 3
    .global fx_z63_fn3_report, fx_z63_fn3_report_end
    .hidden fx_z63_fn3_report, fx_z63_fn3_report_end
fx_z63_fn3_report:
    .hidden fx_z63_fn3_report_slot_ram
    adrp    x9, fx_z63_fn3_report_slot_ram
    add     x9, x9, :lo12:fx_z63_fn3_report_slot_ram
    ldar    w16, [x9]
    ldr     w12, [x9, #4]
    orr     w13, w16, w12
    cbz     w13, .Lstock
    cbz     x0, .Lstock
    ldr     w10, [x0]
    ldr     w11, [x0, #8]
    and     w13, w10, #Z63_FN3_KEY_BIT
    and     w14, w11, #Z63_FN3_KEY_BIT
    and     w15, w13, w14
    cbnz    w12, .Llatched
    cbz     w15, .Lstock
    cbz     w16, .Lstock
    mov     w12, #1
.Llatched:
    orr     w16, w13, w14
    cbnz    w16, .Lheld
    str     wzr, [x9, #4]
    b       .Lstock
.Lheld:
    // A rolling release ends Fn3 and suppresses the remaining single key.
    orr     w16, w12, #2
    cmp     w15, #0
    csel    w12, w16, w12, eq
    str     w12, [x9, #4]
    bic     w10, w10, #Z63_FN3_KEY_BIT
    bic     w11, w11, #Z63_FN3_KEY_BIT
    cmp     w12, #1
    orr     w15, w11, #Z63_FN3_OUT_BIT
    csel    w11, w15, w11, eq

    sub     sp, sp, #0x40
    str     x30, [sp, #0x38]
    ldp     x12, x13, [x0]
    ldp     x14, x15, [x0, #16]
    ldp     x16, x17, [x0, #32]
    ldr     w8, [x0, #48]
    stp     x12, x13, [sp]
    stp     x14, x15, [sp, #16]
    stp     x16, x17, [sp, #32]
    str     w8, [sp, #48]
    str     w10, [sp]
    str     w11, [sp, #8]
    mov     x0, sp
    ldr     x16, .Lconsume
    blr     x16
    ldr     x30, [sp, #0x38]
    add     sp, sp, #0x40
    ret
.Lstock:
    ldr     x16, .Lconsume
    br      x16
    .p2align 3
    .global fx_z63_fn3_report_consume
    .hidden fx_z63_fn3_report_consume
fx_z63_fn3_report_consume:
.Lconsume:
    .quad   Z63_FN3_REPORT_CONSUME
fx_z63_fn3_report_end:
