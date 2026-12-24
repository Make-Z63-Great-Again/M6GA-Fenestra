/* Entry code of camera.stabilizer.guide on C2.01. */
.text

/* At a function's entry: the handler gets the registers and may change them; its answer 1 leaves the function out.
 * Then the function's first instruction and the rest of it. Everything a C function may change is kept: some of
 * these places are reached from code that relies on more than the usual registers. */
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
    b \next
1:  bl guide_registers
    add sp, sp, #176
    ret
.size \name, .-\name
.endm

/* the kept registers again, x30 with them: comes back through x16, whose own value is dead at a function's entry */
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

GUIDE_GATE fx_z63_stabilizer_report_gate, fx_z63_stabilizer_report, fx_z63_stabilizer_report_resume, mov x8, #0x14b8
GUIDE_GATE fx_z63_stabilizer_queue_gate, fx_z63_stabilizer_queue, fx_z63_stabilizer_queue_resume, str x30, [sp, #-0x50]!
GUIDE_GATE fx_z63_stabilizer_stop_gate, fx_z63_stabilizer_stop, fx_z63_stabilizer_stop_resume, str x30, [sp, #-0x10]!
GUIDE_GATE fx_z63_stabilizer_start_gate, fx_z63_stabilizer_start, fx_z63_stabilizer_start_resume, str x30, [sp, #-0x10]!
GUIDE_GATE fx_z63_stabilizer_blank_gate, fx_z63_stabilizer_blank, fx_z63_stabilizer_blank_resume, str x30, [sp, #-0x30]!
GUIDE_GATE fx_z63_stabilizer_monitor_off_gate, fx_z63_stabilizer_monitor_off, fx_z63_stabilizer_monitor_off_resume, sub sp, sp, #0x40
GUIDE_GATE fx_z63_stabilizer_monitor_on_gate, fx_z63_stabilizer_monitor_on, fx_z63_stabilizer_monitor_on_resume, str x30, [sp, #-0x20]!
GUIDE_GATE fx_z63_stabilizer_display_setup_gate, fx_z63_stabilizer_display_setup, fx_z63_stabilizer_display_setup_resume, sub sp, sp, #0x70
GUIDE_GATE fx_z63_stabilizer_displays_start_gate, fx_z63_stabilizer_displays_start, fx_z63_stabilizer_displays_start_resume, str x30, [sp, #-0x30]!

/* the firmware's functions without the Port's branch */
.p2align 2
.global fx_z63_stabilizer_stock_monitor_off
.type fx_z63_stabilizer_stock_monitor_off,%function
fx_z63_stabilizer_stock_monitor_off:
    sub sp, sp, #0x40
    b fx_z63_stabilizer_monitor_off_resume
.global fx_z63_stabilizer_stock_stop
.type fx_z63_stabilizer_stock_stop,%function
fx_z63_stabilizer_stock_stop:
    str x30, [sp, #-0x10]!
    b fx_z63_stabilizer_stop_resume

/* Instead of `cmp w26, #2` (w26: the stabiliser task's state - 2), twice: with 3, a camera command that comes while
 * one of our requests runs (state 4) is queued behind it. The firmware refuses it, and the exposure would go without. */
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

/* Instead of `b.ne` past the zeroing of the correction steps, which a sensor shift causes: always past it while
 * pixel-shift frames are stabilised. */
.p2align 2
.global fx_z63_stabilizer_correction_gate
.type fx_z63_stabilizer_correction_gate,%function
fx_z63_stabilizer_correction_gate:
    b.ne 1f
    adrp x16, fx_z63_stabilizer_steady
    ldr w16, [x16, :lo12:fx_z63_stabilizer_steady]
    cbnz w16, 1f
    b fx_z63_stabilizer_correction_zero
1:  b fx_z63_stabilizer_correction_past

/* Instead of `mov w10, #0x20`, the flag byte of the shift packet: with bit 7 the chip takes exposure commands while
 * a shift is held. */
.p2align 2
.global fx_z63_stabilizer_shift_gate
.type fx_z63_stabilizer_shift_gate,%function
fx_z63_stabilizer_shift_gate:
    adrp x10, fx_z63_stabilizer_steady
    ldr w10, [x10, :lo12:fx_z63_stabilizer_steady]
    cbz w10, 1f
    mov w10, #0xa0
    b fx_z63_stabilizer_shift_resume
1:  mov w10, #0x20
    b fx_z63_stabilizer_shift_resume
