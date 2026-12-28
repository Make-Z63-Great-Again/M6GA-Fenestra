/* Wrapper for the H.265 remaining-time display byte-rate call (0x40D07664).
 * link=true route veneer enters here with the original caller's x30 and arguments.
 * rwhq_display_rate(uint32_t stock_byte_rate, uint32_t w0, uint32_t w1, uint32_t w3). */
#include "h265_quality_firmware.h"
.text
.p2align 2
.global rwhq_display_rate_gate
.type rwhq_display_rate_gate, %function
rwhq_display_rate_gate:
    stp x29, x30, [sp, #-0x40]!
    stp x0, x1, [sp, #0x10]
    stp x2, x3, [sp, #0x20]
    mov x29, sp
    ldr x16, 8f
    blr x16
    ldr w1, [sp, #0x10]
    ldr w2, [sp, #0x14]
    ldr w3, [sp, #0x28]
    bl rwhq_display_rate
    ldp x29, x30, [sp], #0x40
    ret
.balign 8
8:  .quad RWHQ_FW_DISPLAY_RATE_FN
.size rwhq_display_rate_gate, .-rwhq_display_rate_gate
