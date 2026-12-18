/* C2.01 H.265 quality route gates.
 *
 * Selector site 0x402FBFCC is stock "b memcpy 0x4163B5C0" with x8 = row
 * index. The gate becomes the tail branch and lets the C adapter call the
 * stock copy first, then scale the copied 36-byte row.
 *
 * Rate site 0x402FF284 is stock "bl 0x402FFA48", a frameless rate-class
 * leaf. The stock code reads the rate pointer at [caller sp + 0x18], picks
 * divisor 800 when (rate >> 7) > 0x752 and 400 otherwise, and then divides
 * the live w27 and w24 budgets. The gate makes the stock call, then, only
 * inside the 200/240p class and with the stock selector key set, halves both
 * budgets by pre-dividing them (w / 800 * 400) so the stock 400 path gives
 * the 800 result. w9 stays stock; x0/x1 are restored for the caller.
 */

.text

.p2align 2
.global fx_z63_h265_selector_gate
.type fx_z63_h265_selector_gate,%function
fx_z63_h265_selector_gate:
    mov x3, x8
    b fx_z63_h265_select
.size fx_z63_h265_selector_gate, .-fx_z63_h265_selector_gate

.p2align 2
.global fx_z63_h265_rate_gate
.type fx_z63_h265_rate_gate,%function
fx_z63_h265_rate_gate:
    stp x29, x30, [sp, #-0x20]!
    mov x29, sp
    bl fx_z63_h265_stock_rate
    stp x0, x1, [sp, #0x10]
    ldr x16, [x29, #0x38]
    ldr w0, [x16]
    bl fx_z63_h265_rate_rule_active
    cbz w0, 1f
    mov w16, #800
    mov w17, #400
    udiv w27, w27, w16
    mul w27, w27, w17
    udiv w24, w24, w16
    mul w24, w24, w17
1:
    ldp x0, x1, [sp, #0x10]
    ldp x29, x30, [sp], #0x20
    ret
.size fx_z63_h265_rate_gate, .-fx_z63_h265_rate_gate
