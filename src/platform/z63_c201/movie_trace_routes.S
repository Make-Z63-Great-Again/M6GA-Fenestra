/* C2.01 card-slot write trace gate.
 *
 * The site is the BL 0x402E6474 inside the file-service task's op-8 arm, so
 * LR = site + 4. The generic gate saves LR, calls the C adapter with the
 * original x0..x7, restores LR and returns to that continuation. */
.text

.p2align 2
.global fx_z63_movie_write_trace_gate
.type fx_z63_movie_write_trace_gate,%function
fx_z63_movie_write_trace_gate:
    str x30, [sp, #-16]!
    bl fx_z63_movie_write_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_movie_write_trace_gate, .-fx_z63_movie_write_trace_gate
