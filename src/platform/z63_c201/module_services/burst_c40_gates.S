/* PIE-safe AArch64 gates for burst_c40 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * Route sites (both link=true BL replacements):
 *   Z63_C40_CALL0_SITE -> fx_z63_burst_c40_skip_gate
 *   Z63_C40_CALL1_SITE -> fx_z63_pc_cadence -> fx_z63_burst_c40_skip */
#include "burst_c40_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.p2align 2
.global fx_z63_burst_c40_skip_gate
.type fx_z63_burst_c40_skip_gate,%function
fx_z63_burst_c40_skip_gate:
    b fx_z63_burst_c40_skip
.size fx_z63_burst_c40_skip_gate, .-fx_z63_burst_c40_skip_gate

.p2align 2
.global fx_z63_burst_stock_skip
.type fx_z63_burst_stock_skip,%function
fx_z63_burst_stock_skip:
    PIE_JUMP Z63_C40_DIVIDER
.size fx_z63_burst_stock_skip, .-fx_z63_burst_stock_skip
