/* Clean-room AArch64 route thunks for Nikon Z6III C2.01 custom Log pipeline:
 *   - fx_z63_log_m1_gate:          wraps bl 0x4111CD60 at 0x4111C7A8 / 0x4111EA5C
 *   - fx_z63_log_prores_kc_gate:   wraps b  0x406F4F04 at 0x406F4EF0
 *   - fx_z63_log_prores_copy_gate: wraps bl 0x4163B5C0 at 0x406F54A8
 *   - fx_z63_log_prores_next_gate: wraps b  0x406F557C at 0x406F54B0
 *   - fx_z63_log_label_gate:       wraps bl 0x404066C8 at 0x40590294 / 0x40590304 /
 *                                                        0x4059037C / 0x4059043C
 * All routes are checked=False (build script pops x16,x17 before jumping here). */
.text

.p2align 2
.global fx_z63_log_m1_gate
.type fx_z63_log_m1_gate,%function
fx_z63_log_m1_gate:
    stp x29, x30, [sp, #-0x20]!
    str x0, [sp, #0x10]
    bl fx_z63_log_stock_m1
    ldr x0, [sp, #0x10]
    bl fx_z63_log_m1_post
    ldp x29, x30, [sp], #0x20
    ret
.size fx_z63_log_m1_gate, .-fx_z63_log_m1_gate

.p2align 2
.global fx_z63_log_prores_kc_gate
.type fx_z63_log_prores_kc_gate,%function
fx_z63_log_prores_kc_gate:
    sub sp, sp, #0xa0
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
    mov w0, w24
    bl fx_z63_log_prores_kc_filter
    mov w24, w0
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
    add sp, sp, #0xa0
    b fx_z63_log_prores_stock_kc
.size fx_z63_log_prores_kc_gate, .-fx_z63_log_prores_kc_gate

.p2align 2
.global fx_z63_log_prores_copy_gate
.type fx_z63_log_prores_copy_gate,%function
fx_z63_log_prores_copy_gate:
    stp x0, x1, [sp, #-0x30]!
    stp x2, x30, [sp, #0x10]
    mov x0, x1
    add x1, sp, #0x10
    bl fx_z63_log_prores_copy_filter
    str x0, [sp, #0x08]
    ldp x2, x30, [sp, #0x10]
    ldp x0, x1, [sp], #0x30
    b fx_z63_log_stock_memcpy
.size fx_z63_log_prores_copy_gate, .-fx_z63_log_prores_copy_gate

.p2align 2
.global fx_z63_log_prores_next_gate
.type fx_z63_log_prores_next_gate,%function
fx_z63_log_prores_next_gate:
    sub sp, sp, #0xa0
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
    mov w0, w8
    bl fx_z63_log_prores_next_adjust
    str x0, [sp, #0x40]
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
    add sp, sp, #0xa0
    b fx_z63_log_prores_stock_next
.size fx_z63_log_prores_next_gate, .-fx_z63_log_prores_next_gate

.p2align 2
.global fx_z63_log_label_gate
.type fx_z63_log_label_gate,%function
fx_z63_log_label_gate:
    sub sp, sp, #0x50
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x29, x30, [sp, #0x40]
    bl fx_z63_log_label_filter
    str x0, [sp, #0x00]
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x29, x30, [sp, #0x40]
    add sp, sp, #0x50
    b fx_z63_log_stock_text_store
.size fx_z63_log_label_gate, .-fx_z63_log_label_gate
