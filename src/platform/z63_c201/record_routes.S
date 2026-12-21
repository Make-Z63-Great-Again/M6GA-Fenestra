/* C2.01 recording-session route gates.
 *
 * A route word either replaces a BL (LR = site + 4) or a B (LR = caller).
 * The generic gate saves LR, calls the C adapter with the original x0..x7,
 * restores LR and returns to that same continuation.
 */

.section .data.rel.ro.fx_z63_record_service,"aw",%progbits
.p2align 3
.global fx_z63_record_service
.type fx_z63_record_service,%object
fx_z63_record_service:
    .quad fx_z63_record_resv
    .quad fx_z63_record_release
    .quad fx_z63_record_pair
    .quad fx_z63_record_reg
    .quad fx_z63_record_bld
    .quad fx_z63_record_stop
    .quad fx_z63_record_ead0
    .quad fx_z63_record_eb14
    .quad fx_z63_record_rate
    .quad fx_z63_record_nctg
    .quad fx_z63_record_h265_active
.size fx_z63_record_service, .-fx_z63_record_service

.text

.macro FX_REC_GATE name, index
.global \name
.type \name,%function
\name:
    str x30, [sp, #-16]!
    adrp x16, fx_z63_record_service
    add x16, x16, :lo12:fx_z63_record_service
    ldr x16, [x16, #(\index * 8)]
    blr x16
    ldr x30, [sp], #16
    ret
.size \name, .-\name
.endm

FX_REC_GATE fx_z63_record_resv_gate, 0
FX_REC_GATE fx_z63_record_release_gate, 1
FX_REC_GATE fx_z63_record_pair_gate, 2
FX_REC_GATE fx_z63_record_reg_gate, 3
FX_REC_GATE fx_z63_record_bld_gate, 4
FX_REC_GATE fx_z63_record_ead0_gate, 6
FX_REC_GATE fx_z63_record_eb14_gate, 7
FX_REC_GATE fx_z63_record_rate_gate, 8

/* Returns the admitted-session flag in w16 and preserves x0..x15, x18, x19,
 * x20..x29 and x30. The geometry gates save x16/x17 around this call. */
.global fx_z63_record_geom_check
.type fx_z63_record_geom_check,%function
fx_z63_record_geom_check:
    stp x0, x1, [sp, #-176]!
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x19, [sp, #144]
    str x30, [sp, #160]
    adrp x16, fx_z63_record_service
    add x16, x16, :lo12:fx_z63_record_service
    ldr x16, [x16, #80]
    blr x16
    mov w16, w0
    ldr x30, [sp, #160]
    ldp x18, x19, [sp, #144]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #176
    ret
.size fx_z63_record_geom_check, .-fx_z63_record_geom_check

.global fx_z63_record_stop_gate
.type fx_z63_record_stop_gate,%function
fx_z63_record_stop_gate:
    str x30, [sp, #-16]!
    mov x4, x23
    adrp x16, fx_z63_record_service
    add x16, x16, :lo12:fx_z63_record_service
    ldr x16, [x16, #40]
    blr x16
    ldr x30, [sp], #16
    ret
.size fx_z63_record_stop_gate, .-fx_z63_record_stop_gate

/* Three 12-10 geometry tails. The gate changes only the two values whose
 * stock movz instructions run in the same straight-line blocks. */
.global fx_z63_record_geom_d738
.type fx_z63_record_geom_d738,%function
fx_z63_record_geom_d738:
    stp x16, x17, [sp, #-16]!
    bl fx_z63_record_geom_check
    cbz w16, fx_rec_d738_stock
    ldp x16, x17, [sp], #16
    mov w20, #0xfc8
    b fx_z63_record_geom_dce0
fx_rec_d738_stock:
    ldp x16, x17, [sp], #16
    b fx_z63_record_geom_dce0
.size fx_z63_record_geom_d738, .-fx_z63_record_geom_d738

.global fx_z63_record_geom_dcf0
.type fx_z63_record_geom_dcf0,%function
fx_z63_record_geom_dcf0:
    stp x16, x17, [sp, #-16]!
    bl fx_z63_record_geom_check
    cbz w16, fx_rec_dcf0_stock
    ldp x16, x17, [sp], #16
    cmp w20, #0xfc8
    b.ne 1f
    mov w12, #0xa00
1:
    b fx_z63_record_geom_e188
fx_rec_dcf0_stock:
    ldp x16, x17, [sp], #16
    b fx_z63_record_geom_e188
.size fx_z63_record_geom_dcf0, .-fx_z63_record_geom_dcf0

.global fx_z63_record_geom_df5c
.type fx_z63_record_geom_df5c,%function
fx_z63_record_geom_df5c:
    stp x16, x17, [sp, #-16]!
    bl fx_z63_record_geom_check
    cbz w16, fx_rec_df5c_stock
    ldp x16, x17, [sp], #16
    mov w20, #0xfc8
    mov w12, #0xa00
    ldr d1, [x9]
    mov w9, #0x132
    ldr q0, [x10]
    mov w11, #0xf00
    b fx_z63_record_geom_e184
fx_rec_df5c_stock:
    ldp x16, x17, [sp], #16
    b fx_z63_record_geom_e170
.size fx_z63_record_geom_df5c, .-fx_z63_record_geom_df5c
