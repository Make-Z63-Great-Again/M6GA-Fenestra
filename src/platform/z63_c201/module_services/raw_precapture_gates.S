/* PIE-safe AArch64 gates & trampolines for z63.raw.precapture v1 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * Route sites (11 total: 8 BL call sites + 3 entry replacements):
 *   Z63_PC_MARK_SITE         (call)  -> fx_z63_pc_mark
 *   Z63_PC_KEEP_SITE         (call)  -> fx_z63_pc_keep_gate
 *   Z63_PC_RESTORE_SITE      (call)  -> fx_z63_pc_restore_gate
 *   Z63_PC_FILL_SITE         (call)  -> fx_z63_pc_fill
 *   Z63_PC_QMENU_ICON_SITE   (call)  -> fx_z63_pc_quality_read
 *   Z63_PC_VIEW_Q_A_SITE     (call)  -> fx_z63_pc_quality_read
 *   Z63_PC_VIEW_Q_B_SITE     (call)  -> fx_z63_pc_quality_read
 *   Z63_PC_UI_BATCH_GET_SITE (call)  -> fx_z63_pc_quality_batch
 *   Z63_PC_HSFC_SITE         (entry) -> fx_z63_pc_hsfc
 *   Z63_PC_STAR_SITE         (entry) -> fx_z63_pc_star_gate
 *   Z63_PC_TIER_SITE         (entry) -> fx_z63_pc_tier_gate */
#include "raw_precapture_addrs.h"

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.macro PC_STOCK_TRAMP name, target
.p2align 2
.global \name
.type \name,%function
\name:
    PIE_JUMP \target
.size \name, .-\name
.endm

.section .data.rel.ro.fx_z63_pc_service,"aw",%progbits
.p2align 3
.global fx_z63_pc_service
.type fx_z63_pc_service,%object
fx_z63_pc_service:
    .quad fx_z63_pc_combo_enabled
.size fx_z63_pc_service, .-fx_z63_pc_service

.text

/* Callee-saved frame pointers at the stock TDEC/teardown call sites. */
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
    stp x0, x1, [sp, #-144]!
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x18, x30, [sp, #128]
    mov w0, w29
    ldr x1, 98f
    adrp x16, fx_z63_pc_service
    add x16, x16, :lo12:fx_z63_pc_service
    ldr x16, [x16]
    blr x16
    mov w17, w0
    ldp x18, x30, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #144
    cbz w17, fx_z63_pc_tier_original
    mov w10, #4
    PIE_JUMP Z63_PC_TIER_RESUME
    .balign 8
98: .quad Z63_PC_SHADOW_ADDR
.size fx_z63_pc_tier_gate, .-fx_z63_pc_tier_gate

.p2align 2
.global fx_z63_pc_tier_original
.type fx_z63_pc_tier_original,%function
fx_z63_pc_tier_original:
    sub w10, w29, #3
    PIE_JUMP Z63_PC_TIER_RESUME
.size fx_z63_pc_tier_original, .-fx_z63_pc_tier_original

.p2align 2
.global fx_z63_pc_star_gate
.type fx_z63_pc_star_gate,%function
fx_z63_pc_star_gate:
    stp x0, x1, [sp, #-144]!
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x18, x30, [sp, #128]
    mov w0, w28
    ldr x1, 98f
    adrp x16, fx_z63_pc_service
    add x16, x16, :lo12:fx_z63_pc_service
    ldr x16, [x16]
    blr x16
    mov w17, w0
    ldp x18, x30, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #144
    cbz w17, fx_z63_pc_star_original
    mov w9, #4
    PIE_JUMP Z63_PC_STAR_RESUME
    .balign 8
98: .quad Z63_PC_SHADOW_ADDR
.size fx_z63_pc_star_gate, .-fx_z63_pc_star_gate

.p2align 2
.global fx_z63_pc_star_original
.type fx_z63_pc_star_original,%function
fx_z63_pc_star_original:
    sub w9, w28, #3
    PIE_JUMP Z63_PC_STAR_RESUME
.size fx_z63_pc_star_original, .-fx_z63_pc_star_original

/* PIE-safe trampolines back to stock NOR functions. */
PC_STOCK_TRAMP fx_z63_pc_stock_mark,        Z63_PC_STOCK_MARK
PC_STOCK_TRAMP fx_z63_pc_stock_free,        Z63_PC_STOCK_FREE
PC_STOCK_TRAMP fx_z63_pc_stock_now,         Z63_PC_STOCK_NOW
PC_STOCK_TRAMP fx_z63_pc_stock_fill,        Z63_PC_STOCK_FILL
PC_STOCK_TRAMP fx_z63_pc_stock_setting_get, Z63_PC_STOCK_SETTING_GET
PC_STOCK_TRAMP fx_z63_pc_stock_batch_get,   Z63_PC_STOCK_BATCH_GET
