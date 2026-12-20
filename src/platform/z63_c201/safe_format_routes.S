/* C2.01 in-camera Safe Format routes.
 *
 * Both sites are the format dispatch BLs inside the per-slot storage classes,
 * so LR = site + 4 and the stock epilogue restores x19/x20/x30/sp itself.
 * The gate returns either the stock result or the Safe Format status. */
.text

.p2align 2
.global fx_z63_safe_format_gate_thunk
.type fx_z63_safe_format_gate_thunk,%function
fx_z63_safe_format_gate_thunk:
    str x30, [sp, #-16]!
    bl fx_z63_safe_format_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_safe_format_gate_thunk, .-fx_z63_safe_format_gate_thunk

/* Replay the replaced BL 0x402e428c and continue at 0x4032838c. */
.p2align 2
.global fx_z63_safe_format_stock
.type fx_z63_safe_format_stock,%function
fx_z63_safe_format_stock:
    ldr x16, 1f
    br x16
1:  .quad 0x402e428c
.size fx_z63_safe_format_stock, .-fx_z63_safe_format_stock

/* 0x40328998(slot) returns [0xA0305DD28 + slot*0x90 + 8]; the gate compares
 * the x0 object against both rows so only the A: slot is ever protected. */
.section .rodata.z63_safe_format,"a",%progbits
.p2align 3
.global fx_z63_safe_format_slot_rows
fx_z63_safe_format_slot_rows:
    .quad 0xa0305dd28, 0xa0305ddb8
.size fx_z63_safe_format_slot_rows, .-fx_z63_safe_format_slot_rows
