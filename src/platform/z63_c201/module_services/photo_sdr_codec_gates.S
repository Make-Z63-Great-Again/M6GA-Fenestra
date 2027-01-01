/* Generated card wrappers restore x16/x17 and SP before these BL handlers.
 * Stock calls return their own x0. No lock is held across a stock callee. */
#include "photo_sdr_codec_addrs.h"
.text
.macro gate name
    .p2align 2
    .global fx_z63_sdr_codec_\name\()_gate
    .type fx_z63_sdr_codec_\name\()_gate,%function
fx_z63_sdr_codec_\name\()_gate:
    stp x29, x30, [sp,#-64]!
    stp x0, x1, [sp,#16]
    stp x2, x3, [sp,#32]
.endm
.macro stock target
    ldr x16, =\target
    blr x16
    str x0, [sp,#48]
.endm
.macro tail target
    ldp x0, x1, [sp,#16]
    ldp x2, x3, [sp,#32]
    ldp x29, x30, [sp],#64
    ldr x16, =\target
    br x16
.endm
.macro finish
    ldr x0, [sp,#48]
    ldp x29, x30, [sp],#64
    ret
.endm

/* The original selector returns a read-only triple. x19 is the private
 * retry state on both paths, x0 the current request's argument block. */
gate quality_again
    b 1f
gate quality
1:
    stock SC_QUALITY
    ldr x1, [sp, #16]
    mov x2, x19
    bl pt_sc_quality
    ldp x29, x30, [sp], #64
    ret

gate prep
    stock SC_PREP
    mov x0,x21
    mov x1,x19
    mov w2,w24
    mov w3,w22
    ldr x4,[sp,#64]
    /* Encoded small uses the original x21, others original x20. */
    ldr x5,[sp,#64+48]
    ldr x6,[sp,#64+40]
    cmp w24,#1
    csel x5,x6,x5,eq
    bl pt_sc_prepare
    finish

gate vui
    stock SC_VUI
    ldp x0,x1,[sp,#16]
    bl pt_sc_vui
    finish

gate wait
    stock SC_WAIT
    mov w1,w0
    mov x0,x19
    bl pt_sc_wait
    finish

gate finish
    stock SC_FINISH
    ldr x0,[sp,#16]
    sub x0,x0,#4
    bl pt_sc_finish
    finish

gate sync
    stock SC_SYNC
    mov w1,w0
    ldr x0,[sp,#16]
    bl pt_sc_sync
    finish

gate copy
    stock SC_COPY
    mov w2,w0
    ldp x0,x1,[sp,#16]
    mov x3,xzr
    bl pt_sc_copy
    finish

gate raw
    ldr x8,[x1]
    str x8,[sp,#56]
    stock SC_RAW
    mov w2,w0
    ldr x0,[sp,#16]
    ldr x1,[sp,#56]
    ldr x3,[sp,#64]
    bl pt_sc_copy
    finish

gate entry
    mov w3,w1
    sub x2,x2,#0x48
    mov x1,x19
    mov x0,x20
    bl pt_sc_entry
    cbz x0,1f
    str x0,[sp,#56]
    ldp x0,x1,[sp,#16]
    ldp x2,x3,[sp,#32]
    stock SC_ENTRY
    mov w4,w0
    ldr x0,[sp,#56]
    mov x1,x20
    mov x2,x19
    ldr x3,[sp,#32]
    bl pt_sc_entry_result
    finish
1:  tail SC_ENTRY

gate bmff
    mov x0,x1
    add x1,sp,#56
    bl pt_sc_box
    cbnz w0,1f
    ldp x0,x1,[sp,#16]
    stock SC_BMFF
    mov w2,w0
    ldr x0,[sp,#24]
    ldr x1,[sp,#56]
    bl pt_sc_check
1:  ldp x29,x30,[sp],#64
    ret

gate nclx
    str x8,[sp,#56]
    stock SC_NCLX
    mov x0,x20
    ldr x1,[sp,#56]
    ldr x2,[sp,#32]
    bl pt_sc_nclx
    finish

.macro release name,callee
gate \name
    bl pt_sc_detach
    str x0,[sp,#56]
    ldp x0,x1,[sp,#16]
    ldp x2,x3,[sp,#32]
    stock \callee
    ldr x0,[sp,#56]
    cbz x0,1f
    bl pt_sdr_retire
1:
    finish
.endm
release release,SC_RELEASE
release free,SC_FREE

.ltorg
