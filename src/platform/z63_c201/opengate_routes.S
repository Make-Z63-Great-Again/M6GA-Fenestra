/* C2.01 Open Gate adapters that need a caller register at the call site. */

.text

.p2align 2
.global fx_z63_imenu_dial_cur_gate
.type fx_z63_imenu_dial_cur_gate,%function
fx_z63_imenu_dial_cur_gate:
    str x30, [sp, #-16]!
    mov x1, x22
    bl fx_z63_imenu_dial_cur
    ldr x30, [sp], #16
    ret
.size fx_z63_imenu_dial_cur_gate, .-fx_z63_imenu_dial_cur_gate
