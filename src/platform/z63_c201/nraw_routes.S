/* C2.01 N-RAW budget call-site gate.
 *
 * Both stock BL sites preserve x0..x7. The gate saves LR, calls the C
 * adapter with the original arguments, then returns to the stock call's
 * continuation. The adapter calls 0x40E67D0C exactly once.
 */

.section .data.rel.ro.fx_z63_nraw_service,"aw",%progbits
.p2align 3
.global fx_z63_nraw_service
.type fx_z63_nraw_service,%object
fx_z63_nraw_service:
    .quad fx_z63_nraw_budget
    .quad fx_z63_r3d_nraw_row_bps
.size fx_z63_nraw_service, .-fx_z63_nraw_service

.text

.macro FX_NRAW_GATE name
.global \name
.type \name,%function
\name:
    str x30, [sp, #-16]!
    adrp x16, fx_z63_nraw_service
    add x16, x16, :lo12:fx_z63_nraw_service
    ldr x16, [x16]
    blr x16
    ldr x30, [sp], #16
    ret
.size \name, .-\name
.endm

FX_NRAW_GATE fx_z63_nraw_budget_gate

/* Stock 0x40D22220 copies a 24-byte row from the 46-row bitrate table at
 * 0x42B723B0. Replace only the final bps store at 0x40D2225C; [sp,#0xC] is
 * the row index, x8 the stock bps and x19 the output row. The stock epilog
 * at 0x40D22260 reloads x30 from its frame. */
.text
.p2align 2
.global fx_z63_nraw_row_store_gate
.type fx_z63_nraw_row_store_gate,%function
fx_z63_nraw_row_store_gate:
    ldr w0, [sp, #0xc]
    mov x1, x8
    adrp x16, fx_z63_nraw_service
    add x16, x16, :lo12:fx_z63_nraw_service
    ldr x16, [x16, #8]
    blr x16
    mov x8, x0
    str x8, [x19, #0x10]
    b fx_z63_r3d_row_epilog
.size fx_z63_nraw_row_store_gate, .-fx_z63_nraw_row_store_gate

/* Stock remaining-time row table 0x42B723B0, 46 rows of six u32 words.
 * Keeping the address here leaves the generic C hook address-free. */
.p2align 2
.global fx_z63_nraw_stock_row_word
.type fx_z63_nraw_stock_row_word,%function
fx_z63_nraw_stock_row_word:
    movz x16, #0x23b0
    movk x16, #0x42b7, lsl #16
    mov w17, #6
    madd w1, w0, w17, w1
    ldr w0, [x16, x1, lsl #2]
    ret
.size fx_z63_nraw_stock_row_word, .-fx_z63_nraw_stock_row_word
