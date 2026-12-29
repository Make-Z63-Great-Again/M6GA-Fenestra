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
    // The shared selector takes a descriptor in x0. Only kind 0 is 422.
    ldr x16, 9f
    ldr w17, [x0]
    cbnz w17, 8f
    stp x29, x30, [sp, #-16]!
    mov x29, sp
    blr x16
    ldp x29, x30, [sp], #16
    b rwpr_display_rate      // reuse the original return address and stack
8:  br x16                  // ProRes RAW and N-RAW keep their own rates.
.balign 8
9:  .quad 0x40d22150
.size rwpr_display_rate_gate, .-rwpr_display_rate_gate
    .section .note.GNU-stack,"",%progbits
