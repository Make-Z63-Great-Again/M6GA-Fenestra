/* C2.01 in-camera Safe Format routes.
 *
 * Two sites are the format dispatch BLs inside the CFexpress and SD storage
 * classes, so LR = site + 4 and the stock epilogue restores x19/x20/x30/sp
 * itself. A gate returns either the stock result or the Safe Format status. */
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

/* Replay the replaced BL 0x402e3d28 and continue at 0x403284f8. */
.p2align 2
.global fx_z63_safe_format_stock
.type fx_z63_safe_format_stock,%function
fx_z63_safe_format_stock:
    ldr x16, 1f
    br x16
1:  .quad 0x402e3d28
.size fx_z63_safe_format_stock, .-fx_z63_safe_format_stock

/* The same for the SD class: BL 0x402e428c at 0x40328388. */
.p2align 2
.global fx_z63_safe_format_sd_gate_thunk
.type fx_z63_safe_format_sd_gate_thunk,%function
fx_z63_safe_format_sd_gate_thunk:
    str x30, [sp, #-16]!
    bl fx_z63_safe_format_sd_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_safe_format_sd_gate_thunk, .-fx_z63_safe_format_sd_gate_thunk

.p2align 2
.global fx_z63_safe_format_sd_stock
.type fx_z63_safe_format_sd_stock,%function
fx_z63_safe_format_sd_stock:
    ldr x16, 1f
    br x16
1:  .quad 0x402e428c
.size fx_z63_safe_format_sd_stock, .-fx_z63_safe_format_sd_stock

/* Whole-card erase of "full format": CardService BL 0x40328aa4 at 0x40327e78. */
.text
.p2align 2
.global fx_z63_safe_format_erase_gate_thunk
.type fx_z63_safe_format_erase_gate_thunk,%function
fx_z63_safe_format_erase_gate_thunk:
    str x30, [sp, #-16]!
    bl fx_z63_safe_format_erase_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_safe_format_erase_gate_thunk, .-fx_z63_safe_format_erase_gate_thunk

.p2align 2
.global fx_z63_safe_format_erase_stock
.type fx_z63_safe_format_erase_stock,%function
fx_z63_safe_format_erase_stock:
    ldr x16, 1f
    br x16
1:  .quad 0x40328aa4
.size fx_z63_safe_format_erase_stock, .-fx_z63_safe_format_erase_stock

/* CardService volume and media driver tables, one pointer a slot. */
.section .rodata.z63_safe_format,"a",%progbits
.p2align 3
.global fx_z63_safe_format_volume
fx_z63_safe_format_volume:
    .quad 0xa0305db30, 0xa0305db60
.size fx_z63_safe_format_volume, .-fx_z63_safe_format_volume
