/* PIE-safe AArch64 entry gates for camera.motion.gyro v1 on Z6III C2.01.
 * Every return/continuation into NOR stock firmware uses a 64-bit literal
 * indirect jump (PIE_JUMP) so DDR Port placement never overflows b/bl. */
#include "gyro_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, .Ltarget_\@
    br x16
    .balign 8
.Ltarget_\@:
    .quad \target
.endm

/* Route gate for stock Z63_GYRO_ROUTE_SITE (0x41025464: b 0x41025488).
 * When disarmed, jumps directly back to Z63_GYRO_ROUTE_RESUME with zero stack
 * traffic. When armed, saves full caller-saved context + NZCV, passes evr_obj
 * (x19) and source mode (w20) to fx_z63_gyro_evr_mode_hook, restores context, and PIE-jumps to resume. */
.p2align 2
.global fx_z63_gyro_evr_gate
.type fx_z63_gyro_evr_gate,%function
fx_z63_gyro_evr_gate:
    adrp x16, fx_z63_gyro_hook_armed
    add x16, x16, :lo12:fx_z63_gyro_hook_armed
    ldar w17, [x16]
    cbz w17, 1f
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
    mov w1, w20
    bl fx_z63_gyro_evr_mode_hook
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
    ldr x17, [sp, #136]
    ldp x18, x30, [sp, #144]
    add sp, sp, #176
1:  PIE_JUMP Z63_GYRO_ROUTE_RESUME
.size fx_z63_gyro_evr_gate, .-fx_z63_gyro_evr_gate

/* Route gate for stock Z63_GYRO_CREATE_SITE (0x40905de0: mov w3, #1).
 * Calls the stock exFAT open core with w3=1; when armed and the call succeeds
 * (non-negative packed handle), forwards the created path to
 * fx_z63_gyro_note_video_open(path, 1) without altering the return value. */
.p2align 2
.global fx_z63_gyro_create_gate
.type fx_z63_gyro_create_gate,%function
fx_z63_gyro_create_gate:
    mov w3, #1
    adrp x16, fx_z63_gyro_hook_armed
    add x16, x16, :lo12:fx_z63_gyro_hook_armed
    ldar w17, [x16]
    cbnz w17, 1f
#if FX_Z63_SERVICE_COUNT
    /* Event readers never arm the high-frequency EVR gate. */
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldar w17, [x16]
    cbz w17, 3f
    adrp x16, fx_z63_recording_word
    add x16, x16, :lo12:fx_z63_recording_word
    ldar w17, [x16]
    cbnz w17, 1f
3:
#endif
    PIE_JUMP Z63_GYRO_OPEN_CORE_RESUME
1:  sub sp, sp, #32
    stp x0, x19, [sp, #0]
    str x30, [sp, #16]
#if FX_Z63_SERVICE_COUNT
    adrp x16, fx_z63_recording_word
    add x16, x16, :lo12:fx_z63_recording_word
    ldar w17, [x16]
    str w17, [sp, #24]
#endif
    ldr x16, .Lopen_core
    blr x16
    mov x19, x0
    tbnz w0, #31, 2f
    ldr x0, [sp, #0]
#if FX_Z63_SERVICE_COUNT
    ldr w1, [sp, #24]
    bl fx_z63_movie_created
#else
    mov w1, #1
    bl fx_z63_gyro_note_video_open
#endif
2:  mov x0, x19
    ldr x19, [sp, #8]
    ldr x30, [sp, #16]
    add sp, sp, #32
    ret
    .balign 8
.Lopen_core:
    .quad Z63_GYRO_OPEN_CORE_RESUME
.size fx_z63_gyro_create_gate, .-fx_z63_gyro_create_gate

/* Each entry replaces a stock BL. When disabled, tail-call its exact target.
 * Only registers designated volatile by AAPCS64 are used. Keep the two return
 * registers across the observer, which is built with general registers only.
 * The caller owns the output buffer until this wrapper returns. */
.macro GYRO_POST_CALL name, stock, kind
.p2align 2
.global \name
.type \name,%function
\name:
    adrp x16, fx_z63_gyro_hook_armed
    add x16, x16, :lo12:fx_z63_gyro_hook_armed
    ldar w17, [x16]
    cbz w17, 1f
    sub sp, sp, #64
    str x30, [sp]
.if \kind == 1
    str x1, [sp, #8]
    stp x2, x3, [sp, #16]
.else
    str xzr, [sp, #8]
    stp x0, x1, [sp, #16]
.endif
    adrp x16, fxi_gyro_lease
    add x16, x16, :lo12:fxi_gyro_lease
    ldar x17, [x16]
    str x17, [sp, #32]
    adrp x16, fxi_gyro_clip
    add x16, x16, :lo12:fxi_gyro_clip
    ldar w17, [x16]
    str w17, [sp, #40]
    ldr x16, 2f
    blr x16
    stp x0, x1, [sp, #48]
    mov w0, #\kind
    ldp x1, x2, [sp, #16]
    ldr x3, [sp, #8]
    ldr w4, [sp, #40]
    ldr x5, [sp, #32]
    bl fx_z63_gyro_result_hook
    ldp x0, x1, [sp, #48]
    ldr x30, [sp]
    add sp, sp, #64
    ret
1:  ldr x16, 2f
    br x16
    .balign 8
2:  .quad \stock
.size \name, .-\name
.endm

GYRO_POST_CALL fx_z63_gyro_mix_gate,  Z63_GYRO_MIX_FN,  1
GYRO_POST_CALL fx_z63_gyro_eis0_gate, Z63_GYRO_EIS_FN, 2
GYRO_POST_CALL fx_z63_gyro_eis1_gate, Z63_GYRO_EIS_FN, 3
