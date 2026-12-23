/* C2.01 end-of-recording route gate.
 *
 * The route word replaces a BL (LR = site + 4). The gate saves LR, calls the
 * C hook with the original x0..x7, restores LR and returns to the stock code.
 */

.text

.global fx_z63_record_release_gate
.type fx_z63_record_release_gate,%function
fx_z63_record_release_gate:
    str x30, [sp, #-16]!
    bl fx_z63_record_release
    ldr x30, [sp], #16
    ret
.size fx_z63_record_release_gate, .-fx_z63_record_release_gate
