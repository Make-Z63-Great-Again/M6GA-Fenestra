/* C2.01 Open Gate adapters that need a caller register at the call site. */

.text

/* Size-function block tails (0x4105D550). The old value sites are "movz wREG,
 * #rows": a non-branch word may not be replaced while another core executes
 * it, so the B that ends each straight-line block holding them is routed here
 * instead. The adapter saves the caller's registers, asks for each site's
 * value (STOCK unless the latched plan is the site's kind), puts it in its
 * register and leaves by a branch to the stock target, so the stock block
 * never sees a difference in PASS.
 *
 * The route veneer pushed x16/x17 before branching here; pop them first so
 * the caller's own x16/x17 are what gets saved. */
.macro og_tail_begin name
.p2align 2
.global \name
.type \name,%function
\name:
    ldp x16, x17, [sp], #16
    /* 0x100: x29/x30, x0-x17, nzcv and x19-x28. Every register slot is
     * 0x10 + 8 * reg, which is also the og_set result slot, so x20 and
     * x23 land in the frame like the caller-saved registers. */
    stp x29, x30, [sp, #-0x100]!
    stp x0, x1, [sp, #0x10]
    stp x2, x3, [sp, #0x20]
    stp x4, x5, [sp, #0x30]
    stp x6, x7, [sp, #0x40]
    stp x8, x9, [sp, #0x50]
    stp x10, x11, [sp, #0x60]
    stp x12, x13, [sp, #0x70]
    stp x14, x15, [sp, #0x80]
    stp x16, x17, [sp, #0x90]
    mrs x16, nzcv
    str x16, [sp, #0xA0]
    stp x19, x20, [sp, #0xA8]
    stp x21, x22, [sp, #0xB8]
    stp x23, x24, [sp, #0xC8]
    stp x25, x26, [sp, #0xD8]
    stp x27, x28, [sp, #0xE8]
.endm

.macro og_set reg, stock, open, size
    mov w0, #\stock
    mov w1, #\open
    mov w2, #\size
    bl fx_z63_opengate_value
    str x0, [sp, #(0x10 + 8 * \reg)]
.endm

.macro og_tail_end name, target
    ldr x16, [sp, #0xA0]
    msr nzcv, x16
    ldp x0, x1, [sp, #0x10]
    ldp x2, x3, [sp, #0x20]
    ldp x4, x5, [sp, #0x30]
    ldp x6, x7, [sp, #0x40]
    ldp x8, x9, [sp, #0x50]
    ldp x10, x11, [sp, #0x60]
    ldp x12, x13, [sp, #0x70]
    ldp x14, x15, [sp, #0x80]
    ldp x16, x17, [sp, #0x90]
    ldp x19, x20, [sp, #0xA8]
    ldp x21, x22, [sp, #0xB8]
    ldp x23, x24, [sp, #0xC8]
    ldp x25, x26, [sp, #0xD8]
    ldp x27, x28, [sp, #0xE8]
    ldp x29, x30, [sp], #0x100
    b \target
.size \name, .-\name
.endm

/* (site register, stock rows, open rows, plan kind). Kind 0: either size. */
og_tail_begin fx_z63_og_tail_d78c
og_set 20, 3432, 4040, 6            /* N-RAW 6K size readout rows */
og_tail_end fx_z63_og_tail_d78c, fx_z63_og_stock_sz_dd44

og_tail_begin fx_z63_og_tail_d804
og_set 23, 3432, 4040, 4            /* 4K size readout rows */
og_set 20, 2288, 2692, 4            /* 4K size reduced rows */
og_tail_end fx_z63_og_tail_d804, fx_z63_og_stock_sz_e078

og_tail_begin fx_z63_og_tail_da18
og_set 20, 3432, 4040, 6            /* size readout rows (plan 5 branch) */
og_set 13, 3402, 4032, 6            /* size active rows (plan 5 branch) */
og_tail_end fx_z63_og_tail_da18, fx_z63_og_stock_sz_e184

/* The block tails at 0x4105D738, 0x4105DCF0 and 0x4105DF5C change only for
 * the H.265 3:2 sizes; with N-RAW open gate they stay stock, so they are not
 * routed. */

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
