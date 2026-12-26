/* PIE-safe AArch64 gate for camera.audio.capture_filter v1 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * Route site: Z63_ACF_SITE (non-link branch). x19 = stock message object.
 * Runs the 5 displaced instructions and resumes at Z63_ACF_RESUME. */
#include "audio_capture_filter_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.p2align 2
.global fx_z63_audio_capture_gate
.type fx_z63_audio_capture_gate,%function
fx_z63_audio_capture_gate:
    sub sp, sp, #176
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    stp x18, x30, [sp, #144]
    mrs x9, nzcv
    str x9, [sp, #160]
    mov x0, x19
    bl fx_z63_audio_filter_block
    ldr x9, [sp, #160]
    msr nzcv, x9
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x30, [sp, #144]
    add sp, sp, #176
    mov x8, #Z63_ACF_DISP_IMM0
    ldr x9, [x19, #Z63_ACF_MSG_PAYLOAD_OFF]
    movk x8, #Z63_ACF_DISP_IMM1, lsl #16
    movk x8, #Z63_ACF_DISP_IMM2, lsl #32
    movk x8, #Z63_ACF_DISP_IMM3, lsl #48
    PIE_JUMP Z63_ACF_RESUME
.size fx_z63_audio_capture_gate, .-fx_z63_audio_capture_gate
