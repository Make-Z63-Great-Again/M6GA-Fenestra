/* C2.01 H.265 quality hooks.
 *
 * The assembly keeps the two stock sites and calls the Port hook-service
 * table. Policy (eligible rows, shares, menu labels and rate thresholds)
 * arrives from the h265_quality WLM through camera.video.quality/v2.
 */

.section .data.rel.ro.fx_z63_h265_service,"aw",%progbits
.p2align 3
.global fx_z63_h265_service
.type fx_z63_h265_service,%object
fx_z63_h265_service:
    .quad fx_z63_h265_select
    .quad fx_z63_h265_rate_rule_active
.size fx_z63_h265_service, .-fx_z63_h265_service

.text

/* Stock selector key word, read by the generic rate hook. */
.p2align 2
.global fx_z63_h265_hook_selector_key
.type fx_z63_h265_hook_selector_key,%function
fx_z63_h265_hook_selector_key:
    movz x16, #0xd270
    movk x16, #0x02fc, lsl #16
    movk x16, #0x000a, lsl #32
    ldr w0, [x16]
    ret
.size fx_z63_h265_hook_selector_key, .-fx_z63_h265_hook_selector_key

.p2align 2
.global fx_z63_h265_selector_gate
.type fx_z63_h265_selector_gate,%function
fx_z63_h265_selector_gate:
    mov x3, x8
    adrp x16, fx_z63_h265_service
    add x16, x16, :lo12:fx_z63_h265_service
    ldr x16, [x16]
    br x16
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
    adrp x16, fx_z63_h265_service
    add x16, x16, :lo12:fx_z63_h265_service
    ldr x16, [x16, #8]
    blr x16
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
