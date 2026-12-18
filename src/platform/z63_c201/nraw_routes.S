/* C2.01 N-RAW budget call-site gate.
 *
 * Both stock BL sites preserve x0..x7. The gate saves LR, calls the C
 * adapter with the original arguments, then returns to the stock call's
 * continuation. The adapter calls 0x40E67D0C exactly once.
 */

.macro FX_NRAW_GATE name, adapter
.global \name
.type \name,%function
\name:
    str x30, [sp, #-16]!
    bl \adapter
    ldr x30, [sp], #16
    ret
.size \name, .-\name
.endm

FX_NRAW_GATE fx_z63_nraw_budget_gate, fx_z63_nraw_budget
