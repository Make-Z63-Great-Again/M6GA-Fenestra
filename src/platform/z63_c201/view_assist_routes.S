/* The stock select branches use x10 for the matrix pointer table and x12 for
 * the curve-B table.  Override those registers only for an active custom Log
 * type with View Assist On; every other call keeps the original table. */
.text
.p2align 2
.global fx_z63_view_assist_matrix
.type fx_z63_view_assist_matrix,%function
fx_z63_view_assist_matrix:
    sub sp, sp, #0xb0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x29, x30, [sp, #0x90]
    mrs x16, nzcv
    str x16, [sp, #0xa0]
    bl fx_z63_view_assist_matrix_table
    cbz x0, 1f
    str x0, [sp, #0x50]
1:
    ldr x16, [sp, #0xa0]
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
    ldp x29, x30, [sp, #0x90]
    add sp, sp, #0xb0
    b fx_z63_view_assist_matrix_resume
.size fx_z63_view_assist_matrix, .-fx_z63_view_assist_matrix

.p2align 2
.global fx_z63_view_assist_curves
.type fx_z63_view_assist_curves,%function
fx_z63_view_assist_curves:
    sub sp, sp, #0xb0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x29, x30, [sp, #0x90]
    mrs x16, nzcv
    str x16, [sp, #0xa0]
    bl fx_z63_view_assist_matrix_table
    cbz x0, 1f
    str x0, [sp, #0x50]
    bl fx_z63_view_assist_curve_a_table
    cbz x0, 2f
    str x0, [sp, #0x58]
2:
    bl fx_z63_view_assist_curve_table
    cbz x0, 1f
    str x0, [sp, #0x60]
1:
    ldr x16, [sp, #0xa0]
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
    ldp x29, x30, [sp, #0x90]
    add sp, sp, #0xb0
    b fx_z63_view_assist_curve_resume
.size fx_z63_view_assist_curves, .-fx_z63_view_assist_curves
