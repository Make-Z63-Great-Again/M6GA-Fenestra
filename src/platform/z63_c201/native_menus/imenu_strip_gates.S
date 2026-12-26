/* PIE-safe AArch64 gate adapter for Open Gate i-menu dial cursor site.
 *
 * Route site (verified byte-for-byte against original Z6III C2.01 firmware,
 * zero overlap with targets/z63-c201-module-services.json):
 *   Z63_IM_SITE_CUR (0x40505d08, before 0x940000c2, link=true)
 *     -> fx_z63_imenu_dial_cur_gate -> fx_z63_imenu_dial_cur(a0=x0, file_type=x22)
 *
 * FX_CARD_ROUTE_GATE_PREFIX already pops the veneer's (x16, x17) before
 * calling/branching here, so x22 holds the caller's file type directly
 * (saved from w0 at 0x40505d00: mov w22, w0). */
#include "imenu_strip_addrs.h"
.text

.p2align 2
.global fx_z63_imenu_dial_cur_gate
.type fx_z63_imenu_dial_cur_gate,%function
fx_z63_imenu_dial_cur_gate:
    stp x29, x30, [sp, #-16]!
    mov x1, x22
    bl fx_z63_imenu_dial_cur
    ldp x29, x30, [sp], #16
    ret
.size fx_z63_imenu_dial_cur_gate, .-fx_z63_imenu_dial_cur_gate
