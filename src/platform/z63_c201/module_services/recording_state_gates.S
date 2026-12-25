/* PIE-safe recorder start/stop gates for Z6III C2.01. */
#include "ms_addrs.h"
.text

.p2align 2
.global fx_z63_recording_start_gate
.type fx_z63_recording_start_gate,%function
fx_z63_recording_start_gate:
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
    ldr x16, 99f
    br x16
    .balign 8
99: .quad Z63_REC_STOCK_START
.size fx_z63_recording_start_gate, .-fx_z63_recording_start_gate

.p2align 2
.global fx_z63_recording_stop_gate
.type fx_z63_recording_stop_gate,%function
fx_z63_recording_stop_gate:
    stp x0, x1, [sp, #-0x20]!
    str x30, [sp, #0x10]
    bl fx_z63_recording_stopping
    ldp x0, x1, [sp]
    ldr x16, 99f
    blr x16
    str x0, [sp]
    bl fx_z63_recording_stopped
    ldr x0, [sp]
    ldr x30, [sp, #0x10]
    add sp, sp, #0x20
    ret
    .balign 8
99: .quad Z63_REC_STOCK_STOP
.size fx_z63_recording_stop_gate, .-fx_z63_recording_stop_gate
