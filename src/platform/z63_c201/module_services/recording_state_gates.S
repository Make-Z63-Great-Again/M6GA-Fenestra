/* All sites replace BL. Preserve stock arguments and the caller's LR. */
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

/* At the common setup epilogue, w21 chooses the stock state and w22
 * distinguishes writer dispatch from the branch queuing error cleanup.
 * Both registers are live across the displaced four-argument trace call. */
.p2align 2
.global fx_z63_recording_resolve_gate
.type fx_z63_recording_resolve_gate,%function
fx_z63_recording_resolve_gate:
    stp x0, x1, [sp, #-0x30]!
    stp x2, x3, [sp, #0x10]
    str x30, [sp, #0x20]
    mov w0, w21
    mov w1, w22
    /* Only the dispatched arm has a live writer selector in [x26]. */
    mov w2, wzr
    cmp w21, #1
    ccmp w22, #1, #0, eq
    b.ne 98f
    ldr w2, [x26]
98:
    bl fx_z63_recording_task_reply
    ldr x30, [sp, #0x20]
    ldp x2, x3, [sp, #0x10]
    ldp x0, x1, [sp], #0x30
    ldr x16, 99f
    br x16
    .balign 8
99: .quad Z63_REC_STOCK_RESOLVE
.size fx_z63_recording_resolve_gate, .-fx_z63_recording_resolve_gate

/* Both movie writers wait for event bit 16 with x2 pointing to the flags
 * on their stack. The wait's return value is unconditional. Use the event
 * and the same completion word the caller checks before taking its handle. */
.macro movie_wait name, result, writer
.p2align 2
.global \name
.type \name,%function
\name:
    stp x0, x1, [sp, #-0x30]!
    stp x2, x30, [sp, #0x10]
    bl fx_z63_recording_session
    str w0, [sp, #0x20]
    ldp x0, x1, [sp]
    ldr x2, [sp, #0x10]
    ldr x16, 98f
    blr x16
    str x0, [sp]
    ldr w0, [sp, #0x20]
    cbz w0, 97f
    ldr x2, [sp, #0x10]
    ldr w2, [x2]
    tbz w2, #16, 97f
    ldr x16, 99f
    ldr w1, [x16]
    cbnz w1, 97f
    mov w1, #\writer
    bl fx_z63_recording_opened
97: ldr x0, [sp]
    ldr x30, [sp, #0x18]
    add sp, sp, #0x30
    ret
    .balign 8
98: .quad Z63_REC_STOCK_WAIT
99: .quad \result
.size \name, .-\name
.endm

movie_wait fx_z63_recording_h26x_wait_gate, Z63_REC_H26X_RESULT, 1
movie_wait fx_z63_recording_prores_wait_gate, Z63_REC_PRORES_RESULT, 2

/* Ordinary drain stops the encoders. Files can still be closing. */
.p2align 2
.global fx_z63_recording_drain_gate
.type fx_z63_recording_drain_gate,%function
fx_z63_recording_drain_gate:
    stp x0, x30, [sp, #-0x10]!
    bl fx_z63_recording_stopping
    ldp x0, x30, [sp], #0x10
    ldr x16, 99f
    br x16
    .balign 8
99: .quad Z63_REC_STOCK_DRAIN
.size fx_z63_recording_drain_gate, .-fx_z63_recording_drain_gate

/* An error drain may be the last call for a failed start. A successful
 * writer stays busy until the separate final stop returns. */
.macro movie_end name, enter, stock, final=0
.p2align 2
.global \name
.type \name,%function
\name:
.if \final
    /* The same call also handles state 4, reached through the alternate
     * 3 -> 4 path that bypassed the recorder start and both writers. */
    cmp w0, #2
    b.eq 98f
    ldr x16, 99f
    br x16
98:
.endif
    stp x0, x1, [sp, #-0x20]!
    str x30, [sp, #0x10]
    bl \enter
    str w0, [sp, #0x18]
    ldp x0, x1, [sp]
    ldr x16, 99f
    blr x16
    str x0, [sp]
    ldr w0, [sp, #0x18]
    bl fx_z63_recording_finish
    ldr x0, [sp]
    ldr x30, [sp, #0x10]
    add sp, sp, #0x20
    ret
    .balign 8
99: .quad \stock
.size \name, .-\name
.endm

movie_end fx_z63_recording_abort_gate, fx_z63_recording_aborting, Z63_REC_STOCK_DRAIN
movie_end fx_z63_recording_stop_gate, fx_z63_recording_stopping, Z63_REC_STOCK_STOP, 1
