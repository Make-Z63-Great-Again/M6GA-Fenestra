// Takes the place of the stock store of the encoder grade: rwpr_on_encoder_start
// may change the value in x8, then the same store is done here.
#include "prores_grades_firmware.h"
    .include "rw_veneer.inc"
    RW_PROBE rwpr_start_stub, rwpr_on_encoder_start, RWPR_START_RESUME, RWPR_START_DISPLACED

/* At 0x40D20C48 C2.01 has resolved the stock video and audio rates.
 * x0 is free bytes, w1 reserved bytes, w2 video, w3 audio. The selector
 * stored at [sp + 16] still holds the original kind (0 = 422).
 * 0x40CA30AC subtracts one second after dividing the usable bytes.
 * A zero result also blocks REC. Preserve that decision before scaling. */
.text
.p2align 2
.global rwpr_standby_time_gate
.type rwpr_standby_time_gate, %function
rwpr_standby_time_gate:
    ldr w8, [sp, #16]
    cbnz w8, 1f
    add w8, w2, w3
    cbz w8, 1f
    uxtw x9, w1
    add x9, x9, x8, lsl #1
    cmp x0, x9
    b.lo 1f
    stp x0, x1, [sp, #-32]!
    stp x3, x30, [sp, #16]
    mov w0, w2
    bl rwpr_display_rate
    mov w2, w0
    ldp x3, x30, [sp, #16]
    ldp x0, x1, [sp], #32
1:  ldr x16, 2f
    br x16
    .balign 8
2:  .quad 0x40ca2ec8
.size rwpr_standby_time_gate, .-rwpr_standby_time_gate

/* At 0x40CEB2C4 (stock: mov w8, #0x7267), w0 holds the MOV ProRes FourCC.
 * Map ProRes 422 (apcn), LT (apcs) and Proxy (apco) to HQ (apch) so the
 * stock playback gate admits files recorded with those grades.
 * Zero stack, zero C calls, zero exclusives. */
.p2align 2
.global rwpr_playback_fourcc_gate
.type rwpr_playback_fourcc_gate, %function
rwpr_playback_fourcc_gate:
    movz w8, #0x636e               /* 'apcn' = ProRes 422 */
    movk w8, #0x6170, lsl #16
    cmp  w0, w8
    b.eq 1f
    movz w8, #0x6373               /* 'apcs' = ProRes 422 LT */
    movk w8, #0x6170, lsl #16
    cmp  w0, w8
    b.eq 1f
    movz w8, #0x636f               /* 'apco' = ProRes 422 Proxy */
    movk w8, #0x6170, lsl #16
    cmp  w0, w8
    b.ne 2f
1:
    movz w0, #0x6368               /* 'apch' = ProRes 422 HQ */
    movk w0, #0x6170, lsl #16
2:
    movz w8, #0x7267               /* displaced insn at RWPR_PLAYBACK_SITE */
    ldr  x16, 3f
    br   x16
    .balign 8
3:  .quad RWPR_PLAYBACK_RESUME
.size rwpr_playback_fourcc_gate, .-rwpr_playback_fourcc_gate

    .section .note.GNU-stack,"",%progbits
