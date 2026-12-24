/* The two calls of the C2.01 recorder task that bound every recording.
 * Both sites are BL, so x30 is site + 4 and each gate returns there. */
.text

.macro stock_if_stopped stock
    adrp x16, fx_card_port_phase
    add x16, x16, :lo12:fx_card_port_phase
    ldar w16, [x16]
    cbnz w16, .Lactive\@
    b \stock
.Lactive\@:
.endm

/* 0x407565AC, right after the task stored 1 in 0xA048BB378. */
.p2align 2
.global fx_z63_recording_start_gate
.type fx_z63_recording_start_gate,%function
fx_z63_recording_start_gate:
    stock_if_stopped fx_z63_recording_stock_start
    stp x0, x1, [sp, #-0x90]!
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x18, x30, [sp, #0x80]
    bl fx_z63_recording_begin
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldp x18, x30, [sp, #0x80]
    ldp x0, x1, [sp], #0x90
    b fx_z63_recording_stock_start
.size fx_z63_recording_start_gate, .-fx_z63_recording_start_gate

/* 0x40756924: the stop of a running recording and of a failed start. The
 * stock call waits for the encoder and the writer. */
.p2align 2
.global fx_z63_recording_stop_gate
.type fx_z63_recording_stop_gate,%function
fx_z63_recording_stop_gate:
    stock_if_stopped fx_z63_recording_stock_stop
    stp x0, x1, [sp, #-0x20]!
    str x30, [sp, #0x10]
    bl fx_z63_recording_stopping
    ldp x0, x1, [sp]
    bl fx_z63_recording_stock_stop
    str x0, [sp]
    bl fx_z63_recording_stopped
    ldr x0, [sp]
    ldr x30, [sp, #0x10]
    add sp, sp, #0x20
    ret
.size fx_z63_recording_stop_gate, .-fx_z63_recording_stop_gate
