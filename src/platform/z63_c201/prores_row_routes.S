/* C2.01 ProRes remaining-time row store gates.
 *
 * Stock 0x40D223F0 (ProRes 422 row) and 0x40D224B0 (ProRes RAW row) store
 * the copied rate row's bps word after stp wrote its first 16 bytes.
 * Recompute it from the active ProRes 422/LT/Proxy grade and the latched
 * open-gate plan, write the same field and jump to the stock epilog;
 * HQ/master-off/no-plan returns stock bps. */

.global fx_z63_prores_row_store_gate
.type fx_z63_prores_row_store_gate,%function
fx_z63_prores_row_store_gate:
    mov x1, x8
    mov x0, x19
    bl fx_z63_prores_row_bps
    mov x8, x0
    str x8, [x19, #0x10]
    b fx_z63_prores_row_epilog
.size fx_z63_prores_row_store_gate, .-fx_z63_prores_row_store_gate

.global fx_z63_prores_raw_row_store_gate
.type fx_z63_prores_raw_row_store_gate,%function
fx_z63_prores_raw_row_store_gate:
    mov x1, x8
    mov x0, x19
    bl fx_z63_prores_row_bps
    mov x8, x0
    str x8, [x19, #0x10]
    b fx_z63_prores_raw_row_epilog
.size fx_z63_prores_raw_row_store_gate, .-fx_z63_prores_raw_row_store_gate
