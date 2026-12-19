/* Fn1 + Fn2 -> Fn3 switch-report filter, copied into the 0x416F6000 code cave
 * and entered through the stock tail branch at 0x40D2BD94. The last 8 bytes
 * are a literal the Port rewrites to the address of its 8-byte state
 * (enabled, latch) in ordinary RAM. */
    .text
    .p2align 3
    .global fx_z63_fn3_report, fx_z63_fn3_report_end
    .hidden fx_z63_fn3_report, fx_z63_fn3_report_end
fx_z63_fn3_report:
    ldr     x9, .Lstate
    ldr     w10, [x0]
    ldr     w11, [x0, #8]
    ldr     w12, [x9, #4]
    and     w13, w10, #0x4000
    and     w14, w11, #0x4000
    and     w15, w13, w14
    cbnz    w12, .Llatched
    cbz     w15, .Lstock
    ldar    w16, [x9]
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
    bic     w10, w10, #0x4000
    bic     w11, w11, #0x4000
    cmp     w12, #1
    orr     w15, w11, #0x2000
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
.Lconsume:
    .quad   0x40d2b658
    .global fx_z63_fn3_report_consume
    .hidden fx_z63_fn3_report_consume
fx_z63_fn3_report_consume:
.Lstate:
    .quad   0
fx_z63_fn3_report_end:
