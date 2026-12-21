/* C2.01 ProRes remaining-time row store gates.
 *
 * Stock 0x40D223F0 (ProRes 422 row) and 0x40D224B0 (ProRes RAW row) store
 * the copied rate row's bps word after stp wrote its first 16 bytes.
 * Recompute it from the active ProRes 422/LT/Proxy grade and the latched
 * open-gate plan, write the same field and jump to the stock epilog;
 * HQ/master-off/no-plan returns stock bps. */

.section .data.rel.ro.fx_z63_prores_row_service,"aw",%progbits
.p2align 3
.global fx_z63_prores_row_service
.type fx_z63_prores_row_service,%object
fx_z63_prores_row_service:
    .quad fx_z63_prores_row_bps
.size fx_z63_prores_row_service, .-fx_z63_prores_row_service

.text
.p2align 2
.global fx_z63_prores_row_store_gate
.type fx_z63_prores_row_store_gate,%function
fx_z63_prores_row_store_gate:
    mov x1, x8
    mov x0, x19
    adrp x16, fx_z63_prores_row_service
    add x16, x16, :lo12:fx_z63_prores_row_service
    ldr x16, [x16]
    blr x16
    mov x8, x0
    str x8, [x19, #0x10]
    b fx_z63_prores_row_epilog
.size fx_z63_prores_row_store_gate, .-fx_z63_prores_row_store_gate

.global fx_z63_prores_raw_row_store_gate
.type fx_z63_prores_raw_row_store_gate,%function
fx_z63_prores_raw_row_store_gate:
    mov x1, x8
    mov x0, x19
    adrp x16, fx_z63_prores_row_service
    add x16, x16, :lo12:fx_z63_prores_row_service
    ldr x16, [x16]
    blr x16
    mov x8, x0
    str x8, [x19, #0x10]
    b fx_z63_prores_raw_row_epilog
.size fx_z63_prores_raw_row_store_gate, .-fx_z63_prores_raw_row_store_gate

/* Stock ProRes rate table 0x42B72828: 12 rows of three u64 words. */
.p2align 2
.global fx_z63_prores_stock_rate_word
.type fx_z63_prores_stock_rate_word,%function
fx_z63_prores_stock_rate_word:
    movz x16, #0x2828
    movk x16, #0x42b7, lsl #16
    mov w17, #3
    madd w1, w0, w17, w1
    ldr x0, [x16, x1, lsl #3]
    ret
.size fx_z63_prores_stock_rate_word, .-fx_z63_prores_stock_rate_word

.p2align 2
.global fx_z63_prores_movie_state_raw
.type fx_z63_prores_movie_state_raw,%function
fx_z63_prores_movie_state_raw:
    movz x16, #0x57e0
    movk x16, #0x03d8, lsl #16
    movk x16, #0x000a, lsl #32
    ldr w0, [x16]
    ret
.size fx_z63_prores_movie_state_raw, .-fx_z63_prores_movie_state_raw
