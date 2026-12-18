/* Callee-saved frame pointers at the stock TDEC/teardown call sites. */
.text
.p2align 2
.global fx_z63_pc_keep_gate
.type fx_z63_pc_keep_gate,%function
fx_z63_pc_keep_gate:
    mov x2, sp
    mov x1, x23
    str x30, [sp, #-16]!
    bl fx_z63_pc_keep
    ldr x30, [sp], #16
    ret
.size fx_z63_pc_keep_gate, .-fx_z63_pc_keep_gate

.p2align 2
.global fx_z63_pc_restore_gate
.type fx_z63_pc_restore_gate,%function
fx_z63_pc_restore_gate:
    mov x1, x23
    str x30, [sp, #-16]!
    bl fx_z63_pc_restore
    ldr x30, [sp], #16
    ret
.size fx_z63_pc_restore_gate, .-fx_z63_pc_restore_gate
