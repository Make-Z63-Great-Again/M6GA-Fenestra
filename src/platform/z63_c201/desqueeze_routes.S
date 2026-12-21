/* The view pass carries its change mask in callee-saved w22 across the two
 * stock memcmp calls.  Preserve the stock x0..x2 and replacement result, but
 * deliberately OR the Desqueeze change bit into w22, as the stock view pass
 * consumes it after these sites.  The mask decision is read through the
 * hook-service table published by the thin Port service. */

.section .data.rel.ro.fx_z63_desq_service,"aw",%progbits
.p2align 3
.global fx_z63_desq_service
.type fx_z63_desq_service,%object
fx_z63_desq_service:
    .quad fx_z63_desq_mask_bits
.size fx_z63_desq_service, .-fx_z63_desq_service

.text
.p2align 2
.global fx_z63_desq_mask_gate
.type fx_z63_desq_mask_gate,%function
fx_z63_desq_mask_gate:
    stp x29, x30, [sp, #-48]!
    stp x0, x1, [sp, #16]
    str x2, [sp, #32]
    mov w0, w22
    adrp x16, fx_z63_desq_service
    add x16, x16, :lo12:fx_z63_desq_service
    ldr x16, [x16]
    blr x16
    orr w22, w22, w0
    ldp x0, x1, [sp, #16]
    ldr x2, [sp, #32]
    bl fx_z63_desq_stock_memcmp
    ldp x29, x30, [sp], #48
    ret
.size fx_z63_desq_mask_gate, .-fx_z63_desq_mask_gate

/* Stock inset table 0x44b189a8 lives in the firmware; keep its address in
 * assembly so the C hook service remains address-free. */
.p2align 2
.global fx_z63_desq_stock_inset
.type fx_z63_desq_stock_inset,%function
fx_z63_desq_stock_inset:
    movz x16, #0x89a8
    movk x16, #0x44b1, lsl #16
    ldrsh w0, [x16, x0, lsl #1]
    ret
.size fx_z63_desq_stock_inset, .-fx_z63_desq_stock_inset
