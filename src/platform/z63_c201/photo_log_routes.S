/* Replace the two still/LV curve-copy BLs with the same stock curve call plus
 * a photo-only N-Log curve override.  All other registers remain untouched. */
.text
.p2align 2
.global fx_z63_photo_log_curve
.type fx_z63_photo_log_curve,%function
fx_z63_photo_log_curve:
    stp x29, x30, [sp, #-32]!
    stp x0, x1, [sp, #16]
    bl fx_z63_photo_log_stock_curve
    ldp x0, x1, [sp, #16]
    bl fx_z63_photo_log_curve_c
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #32
    ret
.size fx_z63_photo_log_curve, .-fx_z63_photo_log_curve
