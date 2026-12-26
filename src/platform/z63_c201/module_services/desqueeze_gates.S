/* PIE-safe AArch64 gates for camera.video.desqueeze v1 on Z6III C2.01.
 * The view pass carries its change mask in callee-saved w22 across the two
 * stock memcmp calls. Preserve stock x0..x2 and the memcmp return value,
 * OR the desqueeze change bit into w22, and call stock memcmp through a
 * 64-bit literal indirect jump (PIE-safe across DDR <-> NOR >24 GiB). */
#include "desqueeze_addrs.h"

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.section .data.rel.ro.fx_z63_desq_service,"aw",%progbits
.p2align 3
.global fx_z63_desq_service
.type fx_z63_desq_service,%object
fx_z63_desq_service:
    .quad fx_z63_desq_mask_bits
.size fx_z63_desq_service, .-fx_z63_desq_service

.text
.p2align 2
.global fx_z63_desq_mask_gate
.type fx_z63_desq_mask_gate,%function
fx_z63_desq_mask_gate:
    stp x29, x30, [sp, #-48]!
    stp x0, x1, [sp, #16]
    str x2, [sp, #32]
    mov w0, w22
    adrp x16, fx_z63_desq_service
    add x16, x16, :lo12:fx_z63_desq_service
    ldr x16, [x16]
    blr x16
    orr w22, w22, w0
    ldp x0, x1, [sp, #16]
    ldr x2, [sp, #32]
    ldr x16, 99f
    blr x16
    ldp x29, x30, [sp], #48
    ret
    .balign 8
99: .quad Z63_DESQ_STOCK_MEMCMP
.size fx_z63_desq_mask_gate, .-fx_z63_desq_mask_gate

/* Stock inset table address comes from desqueeze_addrs.h (PIE-safe literal). */
.p2align 2
.global fx_z63_desq_stock_inset
.type fx_z63_desq_stock_inset,%function
fx_z63_desq_stock_inset:
    ldr x16, 99f
    ldrsh w0, [x16, w0, uxtw #1]
    ret
    .balign 8
99: .quad Z63_DESQ_INSET_TABLE
.size fx_z63_desq_stock_inset, .-fx_z63_desq_stock_inset

/* PIE-safe trampoline back to stock memcmp if referenced directly. */
.p2align 2
.global fx_z63_desq_memcmp_tramp
.type fx_z63_desq_memcmp_tramp,%function
fx_z63_desq_memcmp_tramp:
    PIE_JUMP Z63_DESQ_STOCK_MEMCMP
.size fx_z63_desq_memcmp_tramp, .-fx_z63_desq_memcmp_tramp
