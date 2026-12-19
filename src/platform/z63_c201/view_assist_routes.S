/* Stock picks the View Assist matrix/curve record through two table families
 * (0x402D8E54 / 0x402D8F98): device index 0/1 walks the 12-entry IX table,
 * 2/3 walks the variant table.  The old hooks sat on the dev-2/3 rear branch
 * only and never fired for the other three caller combinations, so a custom
 * LUT silently stayed unloaded.  Both families converge before the record is
 * dereferenced; hook that join and swap the final pointers: x19 (matrix),
 * x9 (curve A) and x20 (curve B).  The displaced instructions are PC
 * independent and replayed here. */
.text
.p2align 2
.global fx_z63_view_assist_matrix
.type fx_z63_view_assist_matrix,%function
fx_z63_view_assist_matrix:
    sub sp, sp, #0xc0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x19, x20, [sp, #0x90]
    str x30, [sp, #0xa0]
    mrs x16, nzcv
    str x16, [sp, #0xa8]
    bl fx_z63_view_assist_matrix_table
    cbz x0, 1f
    str x0, [sp, #0x90]
1:
    ldr x16, [sp, #0xa8]
    msr nzcv, x16
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldp x16, x17, [sp, #0x80]
    ldp x19, x20, [sp, #0x90]
    ldr x30, [sp, #0xa0]
    add sp, sp, #0xc0
    mov x8, #0x4e28
    b fx_z63_view_assist_matrix_resume
.size fx_z63_view_assist_matrix, .-fx_z63_view_assist_matrix

.p2align 2
.global fx_z63_view_assist_curves
.type fx_z63_view_assist_curves,%function
fx_z63_view_assist_curves:
    sub sp, sp, #0xc0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x19, x20, [sp, #0x90]
    str x30, [sp, #0xa0]
    mrs x16, nzcv
    str x16, [sp, #0xa8]
    /* Displaced 0x402D9078 (ldr x21,[x9]): x21 keeps the matrix record. */
    ldr x21, [x9]
    str x21, [sp, #0xb0]
    bl fx_z63_view_assist_matrix_table
    cbz x0, 1f
    str x0, [sp, #0xb0]
1:
    bl fx_z63_view_assist_curve_a_table
    cbz x0, 2f
    str x0, [sp, #0x48]
2:
    bl fx_z63_view_assist_curve_table
    cbz x0, 3f
    str x0, [sp, #0x98]
3:
    ldr x16, [sp, #0xa8]
    msr nzcv, x16
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldp x16, x17, [sp, #0x80]
    ldp x19, x20, [sp, #0x90]
    ldr x30, [sp, #0xa0]
    ldr x21, [sp, #0xb0]
    add sp, sp, #0xc0
    b fx_z63_view_assist_curve_resume
.size fx_z63_view_assist_curves, .-fx_z63_view_assist_curves
