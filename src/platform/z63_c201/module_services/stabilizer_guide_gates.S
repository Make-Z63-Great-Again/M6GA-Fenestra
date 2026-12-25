/* PIE-safe entry gates for camera.stabilizer.guide on Z6III C2.01. */
#include "ms_addrs.h"
.text

.macro SG_PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.macro GUIDE_GATE name, handler, next, first:vararg
.p2align 2
.global \name
.type \name,%function
\name:
    sub sp, sp, #176
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x30, [sp, #144]
    mrs x9, nzcv
    str x9, [sp, #160]
    mov x0, sp
    bl \handler
    cbnz w0, 1f
    bl guide_registers
    add sp, sp, #176
    \first
    SG_PIE_JUMP \next
1:  bl guide_registers
    add sp, sp, #176
    ret
.size \name, .-\name
.endm

.p2align 2
.type guide_registers,%function
guide_registers:
    mov x16, x30
    ldr x9, [sp, #160]
    msr nzcv, x9
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldr x17, [sp, #136]
    ldp x18, x30, [sp, #144]
    br x16
.size guide_registers, .-guide_registers

GUIDE_GATE fx_z63_stabilizer_report_gate, fx_z63_stabilizer_report, Z63_SG_REPORT_RESUME, mov x8, #0x14b8
GUIDE_GATE fx_z63_stabilizer_queue_gate, fx_z63_stabilizer_queue, Z63_SG_QUEUE_RESUME, str x30, [sp, #-0x50]!
GUIDE_GATE fx_z63_stabilizer_stop_gate, fx_z63_stabilizer_stop, Z63_SG_STOP_RESUME, str x30, [sp, #-0x10]!
GUIDE_GATE fx_z63_stabilizer_start_gate, fx_z63_stabilizer_start, Z63_SG_START_RESUME, str x30, [sp, #-0x10]!
GUIDE_GATE fx_z63_stabilizer_blank_gate, fx_z63_stabilizer_blank, Z63_SG_BLANK_RESUME, str x30, [sp, #-0x30]!
GUIDE_GATE fx_z63_stabilizer_monitor_off_gate, fx_z63_stabilizer_monitor_off, Z63_SG_MON_OFF_RESUME, sub sp, sp, #0x40
GUIDE_GATE fx_z63_stabilizer_monitor_on_gate, fx_z63_stabilizer_monitor_on, Z63_SG_MON_ON_RESUME, str x30, [sp, #-0x20]!
GUIDE_GATE fx_z63_stabilizer_display_setup_gate, fx_z63_stabilizer_display_setup, Z63_SG_DISP_SETUP_RESUME, sub sp, sp, #0x70
GUIDE_GATE fx_z63_stabilizer_displays_start_gate, fx_z63_stabilizer_displays_start, Z63_SG_DISPS_START_RESUME, str x30, [sp, #-0x30]!

.p2align 2
.global fx_z63_stabilizer_stock_monitor_off
.type fx_z63_stabilizer_stock_monitor_off,%function
fx_z63_stabilizer_stock_monitor_off:
    sub sp, sp, #0x40
    SG_PIE_JUMP Z63_SG_MON_OFF_RESUME
.size fx_z63_stabilizer_stock_monitor_off, .-fx_z63_stabilizer_stock_monitor_off

.p2align 2
.global fx_z63_stabilizer_stock_stop
.type fx_z63_stabilizer_stock_stop,%function
fx_z63_stabilizer_stock_stop:
    str x30, [sp, #-0x10]!
    SG_PIE_JUMP Z63_SG_STOP_RESUME
.size fx_z63_stabilizer_stock_stop, .-fx_z63_stabilizer_stock_stop

.p2align 2
.global fx_z63_stabilizer_accept_gate
.type fx_z63_stabilizer_accept_gate,%function
fx_z63_stabilizer_accept_gate:
    adrp x16, fx_z63_stabilizer_accept
    ldr w16, [x16, :lo12:fx_z63_stabilizer_accept]
    cbnz w16, 1f
    cmp w26, #2
    ret
1:  cmp w26, #3
    ret
.size fx_z63_stabilizer_accept_gate, .-fx_z63_stabilizer_accept_gate

.p2align 2
.global fx_z63_stabilizer_correction_gate
.type fx_z63_stabilizer_correction_gate,%function
fx_z63_stabilizer_correction_gate:
    b.ne 1f
    adrp x16, fx_z63_stabilizer_steady
    ldr w16, [x16, :lo12:fx_z63_stabilizer_steady]
    cbnz w16, 1f
    SG_PIE_JUMP Z63_SG_CORR_ZERO
1:  SG_PIE_JUMP Z63_SG_CORR_PAST
.size fx_z63_stabilizer_correction_gate, .-fx_z63_stabilizer_correction_gate

.p2align 2
.global fx_z63_stabilizer_shift_gate
.type fx_z63_stabilizer_shift_gate,%function
fx_z63_stabilizer_shift_gate:
    adrp x10, fx_z63_stabilizer_steady
    ldr w10, [x10, :lo12:fx_z63_stabilizer_steady]
    cbz w10, 1f
    mov w10, #0xa0
    SG_PIE_JUMP Z63_SG_SHIFT_RESUME
1:  mov w10, #0x20
    SG_PIE_JUMP Z63_SG_SHIFT_RESUME
.size fx_z63_stabilizer_shift_gate, .-fx_z63_stabilizer_shift_gate
