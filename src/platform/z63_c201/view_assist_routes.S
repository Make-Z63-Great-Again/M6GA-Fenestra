/* Stock picks the View Assist matrix/curve record through two table families
 * (0x402D8E54 / 0x402D8F98): device index 0/1 walks the 12-entry IX table,
 * 2/3 walks the variant table.  Both families converge before the record is
 * dereferenced; hook both joins and swap the selected table slots:
 *   0x402D8EE4: x19 = &matrix_slot (ldr x9, [x19]).
 *   0x402D9078: x21 = *matrix_slot (ldr x21, [x9]),
 *               x20 = &curve_a_slot (ldr x1, [x20]),
 *               x19 = &curve_b_slot (ldr x1, [x19]).
 * The displaced instructions are PC independent and replayed here. */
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
    str x0, [sp, #0xb0]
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
    /* No user LUT: the View Assist code for custom Log, which does the
     * displaced instruction itself. x8 is free: that instruction sets it. */
    ldr x8, [sp, #0xb0]
    add sp, sp, #0xc0
    cbz x8, rwva_entry_matrix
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
    /* Displaced 0x402D9078 (ldr x21,[x9]): x21 holds the matrix record
     * pointer directly, x20 holds &curve_a_slot, and x19 holds &curve_b_slot. */
    ldr x21, [x9]
    str x21, [sp, #0xb0]
    bl fx_z63_view_assist_matrix_table
    str x0, [sp, #0xb8]
    cbz x0, 1f
    ldr x0, [x0]
    str x0, [sp, #0xb0]
1:
    bl fx_z63_view_assist_curve_a_table
    cbz x0, 2f
    str x0, [sp, #0x98]
2:
    bl fx_z63_view_assist_curve_table
    cbz x0, 3f
    str x0, [sp, #0x90]
3:
    ldr x16, [sp, #0xb8]
    orr x16, x16, x0
    cbz x16, 4f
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
    /* No user LUT: hand the site to the View Assist code for custom Log with
     * the registers and flags stock left (x21 is what the displaced
     * instruction is about to load). It replays the displaced
     * instruction itself and goes back to 0x402D907C. */
4:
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
    ldr x30, [sp, #0xa0]
    ldr x21, [sp, #0xb0]
    add sp, sp, #0xc0
    b rwva_entry_full
.size fx_z63_view_assist_curves, .-fx_z63_view_assist_curves
