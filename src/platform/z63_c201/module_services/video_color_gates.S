/* PIE-safe AArch64 entry gates for video_color_lut services on Z6III C2.01:
 *   - camera.video.color v2 (M1, ProRes kc/copy/next, menu labels 0/1, VA hooks)
 *   - camera.video.log_display v2 (menu labels 2/3 and live view icons)
 *   - NCTG RAM descriptor stock trampolines
 *
 * Every exit/call into NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP / PIE_CALL) so DDR Port placement >24 GiB from NOR never overflows
 * b/bl. */
#include "video_color_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, .Ljump_\@
    br x16
    .balign 8
.Ljump_\@:
    .quad \target
.endm

.macro PIE_CALL target
    ldr x16, .Lcall_\@
    blr x16
    b .Lafter_\@
    .balign 8
.Lcall_\@:
    .quad \target
.Lafter_\@:
.endm

/* C2.01 reuses x22/x19/x20 for the other five RGB copies. */
.macro LOG_COPY_GATE name, nlg
.p2align 2
.global \name
.type \name,%function
\name:
    stp x0, x1, [sp, #-0x20]!
    stp x2, x30, [sp, #0x10]
    mov x0, x1
    mov x1, x2
    mov w2, #\nlg
    bl vc_i_log_copy_row
    cbz x0, 1f
    str x0, [sp, #8]
    .if !\nlg
    mov x22, x0
    mov x19, x0
    mov x20, x0
    .endif
1:
    ldp x2, x30, [sp, #0x10]
    ldp x0, x1, [sp], #0x20
    PIE_JUMP Z63_VC_STOCK_MEMCPY
.size \name, .-\name
.endm
LOG_COPY_GATE fx_z63_log_rgb_copy_gate, 0
LOG_COPY_GATE fx_z63_log_nlg_copy_gate, 1

/* Wraps BL 0x4111CD60 at Z63_VC_LOG_M1_SITE0 (0x4111C7A8) / SITE1 (0x4111EA5C). */
.p2align 2
.global fx_z63_log_m1_gate
.type fx_z63_log_m1_gate,%function
fx_z63_log_m1_gate:
    stp x29, x30, [sp, #-0x20]!
    str x0, [sp, #0x10]
    PIE_CALL Z63_VC_LOG_STOCK_M1
    ldr x0, [sp, #0x10]
    bl fx_z63_log_m1_post
    ldp x29, x30, [sp], #0x20
    ret
.size fx_z63_log_m1_gate, .-fx_z63_log_m1_gate

/* Wraps B 0x406F4F04 at Z63_VC_PRORES_KC_SITE (0x406F4EF0). */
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
    PIE_JUMP Z63_VC_PRORES_STOCK_KC
.size fx_z63_log_prores_kc_gate, .-fx_z63_log_prores_kc_gate

/* Wraps BL 0x4163B5C0 at Z63_VC_PRORES_COPY_SITE (0x406F54A8). */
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
    PIE_JUMP Z63_VC_STOCK_MEMCPY
.size fx_z63_log_prores_copy_gate, .-fx_z63_log_prores_copy_gate

/* Wraps B 0x406F557C at Z63_VC_PRORES_NEXT_SITE (0x406F54B0). */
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
    PIE_JUMP Z63_VC_PRORES_STOCK_NEXT
.size fx_z63_log_prores_next_gate, .-fx_z63_log_prores_next_gate

/* Wraps BL 0x404066C8 at Z63_VC_LOG_LABEL0_SITE (0x40590294) / LABEL1 (0x40590304). */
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
    PIE_JUMP Z63_VC_STOCK_TEXT_STORE
.size fx_z63_log_label_gate, .-fx_z63_log_label_gate

/* Wraps BL 0x404066C8 at Z63_VC_LOG_DISP_LABEL0_SITE (0x4059037C) / LABEL1 (0x4059043C). */
.p2align 2
.global fx_z63_log_display_label_gate
.type fx_z63_log_display_label_gate,%function
fx_z63_log_display_label_gate:
    b fx_z63_log_display_label
.size fx_z63_log_display_label_gate, .-fx_z63_log_display_label_gate

.p2align 2
.global fx_z63_log_display_stock_label
.type fx_z63_log_display_stock_label,%function
fx_z63_log_display_stock_label:
    PIE_JUMP Z63_VC_STOCK_TEXT_STORE
.size fx_z63_log_display_stock_label, .-fx_z63_log_display_stock_label

/* Adapted from local/astra-log-hud 8eb13a3 (J-X-C-Z, 2026-12-19). */
.p2align 2
.global fx_log_lv
fx_log_lv:
    /* Mid-function branch target (link=0): all caller-saved registers and
     * NZCV are live at the stock rejoin, so preserve them across the C call.
     * x19..x29 stay callee-saved; x18 is not assumed preserved by the C ABI. */
    stp x0, x1, [sp, #-0xb0]!
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    stp x18, x30, [sp, #0x90]
    mrs x16, nzcv
    str x16, [sp, #0xa0]
    bl fx_log_fill
    cbz w0, 1f
    mov w3, w0
    add w4, w0, #1
    str x3, [sp, #0x18]
    str x4, [sp, #0x20]
1:  ldr x16, [sp, #0xa0]
    msr nzcv, x16
    ldp x18, x30, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    ldp x14, x15, [sp, #0x70]
    ldp x12, x13, [sp, #0x60]
    ldp x10, x11, [sp, #0x50]
    ldp x8, x9, [sp, #0x40]
    ldp x6, x7, [sp, #0x30]
    ldp x4, x5, [sp, #0x20]
    ldp x2, x3, [sp, #0x10]
    ldp x0, x1, [sp], #0xb0
    PIE_JUMP Z63_VC_HUD_LV_RESUME

/* F1 passes the PNG descriptor in x0, F2 in x2. Both keep the object in x19. */
.macro value_gate n, target
.global fx_log_value\n
fx_log_value\n:
    stp x0,x30,[sp,#-80]!
    stp x1,x2,[sp,#16]
    stp x3,x4,[sp,#32]
    stp x5,x6,[sp,#48]
    stp x7,x8,[sp,#64]
.if \n == 1
    mov w1,w21
    mov x2,x0
.else
    ldr w1,[x21,#4]
.endif
    mov x0,x19
    bl fx_log_value
    ldp x7,x8,[sp,#64]
    ldp x5,x6,[sp,#48]
    ldp x3,x4,[sp,#32]
    ldp x1,x2,[sp,#16]
    ldp x0,x30,[sp],#80
    PIE_JUMP \target
.endm
value_gate 1, Z63_VC_HUD_VALUE1_FN
value_gate 2, Z63_VC_HUD_VALUE2_FN

.p2align 2
.global fx_log_stock_index
fx_log_stock_index:
    PIE_JUMP Z63_VC_HUD_INDEX_FN

.p2align 2
.global fx_z63_log_stock_nctg_tag
.type fx_z63_log_stock_nctg_tag,%function
fx_z63_log_stock_nctg_tag:
    PIE_JUMP Z63_VC_NCTG_STOCK_TAG
.size fx_z63_log_stock_nctg_tag, .-fx_z63_log_stock_nctg_tag

.p2align 2
.global fx_z63_log_stock_nctg_name
.type fx_z63_log_stock_nctg_name,%function
fx_z63_log_stock_nctg_name:
    PIE_JUMP Z63_VC_NCTG_STOCK_NAME
.size fx_z63_log_stock_nctg_name, .-fx_z63_log_stock_nctg_name

/* Replaces non-PC-relative `mov x8, #0x4e28` at Z63_VC_VA_MATRIX_SITE (0x402D8EE4).
 * x19 = &matrix_slot. Replays displaced mov x8, #0x4e28 and PIE_JUMPs to resume. */
.p2align 2
.global fx_z63_view_assist_matrix_gate
.type fx_z63_view_assist_matrix_gate,%function
fx_z63_view_assist_matrix_gate:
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
    mov w0, #0
    bl fx_z63_view_assist_table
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
    PIE_JUMP Z63_VC_VA_MATRIX_RESUME
.size fx_z63_view_assist_matrix_gate, .-fx_z63_view_assist_matrix_gate

/* Replaces non-PC-relative `ldr x21, [x9]` at Z63_VC_VA_CURVE_SITE (0x402D9078).
 * x21 = *matrix_slot, x20 = &curve_a_slot, x19 = &curve_b_slot. */
.p2align 2
.global fx_z63_view_assist_curves_gate
.type fx_z63_view_assist_curves_gate,%function
fx_z63_view_assist_curves_gate:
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
    ldr x21, [x9]
    str x21, [sp, #0xb0]
    mov w0, #0
    bl fx_z63_view_assist_table
    cbz x0, 1f
    /* The three adjacent slots must all come from the same publication. */
    ldr x1, [x0]
    str x1, [sp, #0xb0]
    add x1, x0, #8
    str x1, [sp, #0x98]
    add x1, x0, #16
    str x1, [sp, #0x90]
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
    ldr x21, [sp, #0xb0]
    add sp, sp, #0xc0
    PIE_JUMP Z63_VC_VA_CURVE_RESUME
.size fx_z63_view_assist_curves_gate, .-fx_z63_view_assist_curves_gate

.section .note.GNU-stack,"",%progbits
