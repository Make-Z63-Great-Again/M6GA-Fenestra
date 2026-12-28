// Takes the place of the stock store of the encoder grade: rwpr_on_encoder_start
// may change the value in x8, then the same store is done here.
#include "prores_grades_firmware.h"
    .include "rw_veneer.inc"
    RW_PROBE rwpr_start_stub, rwpr_on_encoder_start, RWPR_START_RESUME, RWPR_START_DISPLACED

/* Display-only ProRes byte-rate wrapper for 0x40D20C20 and 0x40D20CD0
 * (bl 0x40D22150 inside 0x40D20BC4 / 0x40D20C64). link=true veneer enters with
 * the original caller's x30; x0 = stock byte/s from 0x40D22150. */
.text
.p2align 2
.global rwpr_display_rate_gate
.type rwpr_display_rate_gate, %function
rwpr_display_rate_gate:
    stp x29, x30, [sp, #-0x20]!
    mov x29, sp
    ldr x16, 9f
    blr x16
    bl rwpr_display_rate
    ldp x29, x30, [sp], #0x20
    ret
.balign 8
9:  .quad 0x40d22150
.size rwpr_display_rate_gate, .-rwpr_display_rate_gate
    .section .note.GNU-stack,"",%progbits
