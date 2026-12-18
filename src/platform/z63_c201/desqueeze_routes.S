/* The view pass carries its change mask in callee-saved w22 across the two
 * stock memcmp calls.  Preserve the stock x0..x2 and replacement result, but
 * deliberately OR the Desqueeze change bit into w22, as the stock view pass
 * consumes it after these sites. */
.text
.p2align 2
.global fx_z63_desq_mask_gate
.type fx_z63_desq_mask_gate,%function
fx_z63_desq_mask_gate:
    stp x29, x30, [sp, #-48]!
    stp x0, x1, [sp, #16]
    str x2, [sp, #32]
    mov w0, w22
    bl fx_z63_desq_mask_bits
    orr w22, w22, w0
    ldp x0, x1, [sp, #16]
    ldr x2, [sp, #32]
    bl fx_z63_desq_stock_memcmp
    ldp x29, x30, [sp], #48
    ret
.size fx_z63_desq_mask_gate, .-fx_z63_desq_mask_gate
