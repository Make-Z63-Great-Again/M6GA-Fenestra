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

/* Preserve the stock RAW+JPEG tier and star inputs while the C15/C30
 * setting callbacks hold the property lock. The next CMP overwrites NZCV. */
.p2align 2
.global fx_z63_pc_tier_gate
.type fx_z63_pc_tier_gate,%function
fx_z63_pc_tier_gate:
    stp x0,x1,[sp,#-144]!
    stp x2,x3,[sp,#16]
    stp x4,x5,[sp,#32]
    stp x6,x7,[sp,#48]
    stp x8,x9,[sp,#64]
    stp x10,x11,[sp,#80]
    stp x12,x13,[sp,#96]
    stp x14,x15,[sp,#112]
    stp x18,x30,[sp,#128]
    mov w0,w29
    mov x1,#0x7150
    movk x1,#0x3d5,lsl #16
    movk x1,#0xa,lsl #32
    bl fx_z63_pc_combo_enabled
    mov w17,w0
    ldp x18,x30,[sp,#128]
    ldp x14,x15,[sp,#112]
    ldp x12,x13,[sp,#96]
    ldp x10,x11,[sp,#80]
    ldp x8,x9,[sp,#64]
    ldp x6,x7,[sp,#48]
    ldp x4,x5,[sp,#32]
    ldp x2,x3,[sp,#16]
    ldp x0,x1,[sp],#144
    cbz w17,fx_z63_pc_tier_original
    mov w10,#4
    b fx_z63_pc_tier_resume
.size fx_z63_pc_tier_gate, .-fx_z63_pc_tier_gate

.p2align 2
.global fx_z63_pc_star_gate
.type fx_z63_pc_star_gate,%function
fx_z63_pc_star_gate:
    stp x0,x1,[sp,#-144]!
    stp x2,x3,[sp,#16]
    stp x4,x5,[sp,#32]
    stp x6,x7,[sp,#48]
    stp x8,x9,[sp,#64]
    stp x10,x11,[sp,#80]
    stp x12,x13,[sp,#96]
    stp x14,x15,[sp,#112]
    stp x18,x30,[sp,#128]
    mov w0,w28
    mov x1,#0x7150
    movk x1,#0x3d5,lsl #16
    movk x1,#0xa,lsl #32
    bl fx_z63_pc_combo_enabled
    mov w17,w0
    ldp x18,x30,[sp,#128]
    ldp x14,x15,[sp,#112]
    ldp x12,x13,[sp,#96]
    ldp x10,x11,[sp,#80]
    ldp x8,x9,[sp,#64]
    ldp x6,x7,[sp,#48]
    ldp x4,x5,[sp,#32]
    ldp x2,x3,[sp,#16]
    ldp x0,x1,[sp],#144
    cbz w17,fx_z63_pc_star_original
    mov w9,#4
    b fx_z63_pc_star_resume
.size fx_z63_pc_star_gate, .-fx_z63_pc_star_gate
