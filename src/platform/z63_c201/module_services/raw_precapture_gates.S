/* PIE-safe AArch64 gates & trampolines for z63.raw.precapture v1 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * Capture routes (6, including two shot-local quality reads). Only quality UI callers select the regular picker.
 * The global HSFC function, setting service and tier/star callbacks stay stock.
 *   Z63_PC_MARK_SITE         (call)  -> fx_z63_pc_mark
 *   Z63_PC_KEEP_SITE         (call)  -> fx_z63_pc_keep_gate
 *   Z63_PC_RESTORE_SITE      (call)  -> fx_z63_pc_restore_gate
 *   Z63_PC_FILL_SITE         (call)  -> fx_z63_pc_fill */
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

/* PIE-safe trampolines back to stock NOR functions. */
PC_STOCK_TRAMP fx_z63_pc_stock_files,       Z63_PC_STOCK_FILES
PC_STOCK_TRAMP fx_z63_pc_stock_mark,        Z63_PC_STOCK_MARK
PC_STOCK_TRAMP fx_z63_pc_stock_free,        Z63_PC_STOCK_FREE
PC_STOCK_TRAMP fx_z63_pc_stock_now,         Z63_PC_STOCK_NOW
PC_STOCK_TRAMP fx_z63_pc_stock_fill,        Z63_PC_STOCK_FILL
PC_STOCK_TRAMP fx_z63_pc_stock_shot_get,    Z63_PC_STOCK_SHOT_GET
PC_STOCK_TRAMP fx_z63_pc_stock_setting_get, Z63_PC_STOCK_SETTING_GET
PC_STOCK_TRAMP fx_z63_pc_stock_hsfc,        Z63_PC_STOCK_HSFC
PC_STOCK_TRAMP fx_z63_pc_stock_display_get, Z63_PC_STOCK_DISPLAY_GET
PC_STOCK_TRAMP fx_z63_pc_stock_burst_count, Z63_PC_STOCK_BURST_COUNT
PC_STOCK_TRAMP fx_z63_pc_stock_burst_read,  Z63_PC_STOCK_BURST_READ

PC_STOCK_TRAMP fx_z63_pc_stock_stop,    Z63_PC_STOCK_STOP

.p2align 2
.global fx_z63_pc_stop_gate
.type fx_z63_pc_stop_gate,%function
fx_z63_pc_stop_gate:
    mov w1, w24
    mov w2, w23
    b fx_z63_pc_stop_observe
.size fx_z63_pc_stop_gate, .-fx_z63_pc_stop_gate
