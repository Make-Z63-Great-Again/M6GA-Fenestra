/* PIE-safe AArch64 entry gates for Milestone 2B Z6III module_services.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl. */
#include "ms_addrs.h"
.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

.macro ENTRY_GATE name, service, next, first:vararg
.p2align 2
.global \name
.type \name,%function
\name:
    sub sp, sp, #80
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x30, [sp, #64]
    mov x0, sp
    bl \service
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x30, [sp, #64]
    add sp, sp, #80
    \first
    PIE_JUMP \next
.size \name, .-\name
.endm

ENTRY_GATE fx_z63_shutter_request_gate, fx_z63_shutter_request, Z63_SHUTTER_REQ_RESUME, str x30, [sp, #-0x40]!
ENTRY_GATE fx_z63_shutter_submit_gate, fx_z63_shutter_submit, Z63_SHUTTER_SUB_RESUME, sub sp, sp, #0x90

.p2align 2
.global fx_z63_shutter_split_gate
.type fx_z63_shutter_split_gate,%function
fx_z63_shutter_split_gate:
    stp x0, x1, [sp, #-16]!
    adrp x0, fx_shutter_split_single
    add x0, x0, :lo12:fx_shutter_split_single
    ldar w1, [x0]
    cbnz w1, 1f
    ldp x0, x1, [sp], #16
    cmp w20, #5
    PIE_JUMP Z63_SHUTTER_SPL_RESUME
1:  ldp x0, x1, [sp], #16
    PIE_JUMP Z63_SHUTTER_SPL_SINGLE
.size fx_z63_shutter_split_gate, .-fx_z63_shutter_split_gate

.p2align 2
.global fx_z63_orientation_sample_gate
.type fx_z63_orientation_sample_gate,%function
fx_z63_orientation_sample_gate:
    ldr w8, [x20, #0x55c]
    cbnz w8, 1f
    sub sp, sp, #160
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    stp x16, x17, [sp, #128]
    mrs x9, nzcv
    stp x9, x30, [sp, #144]
    mov x0, x20
    bl fx_z63_orientation_sample
    ldp x9, x30, [sp, #144]
    msr nzcv, x9
    ldp x16, x17, [sp, #128]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp, #0]
    add sp, sp, #160
1:  PIE_JUMP Z63_ORIENT_SAMPLE_RESUME
.size fx_z63_orientation_sample_gate, .-fx_z63_orientation_sample_gate

.p2align 2
.global fx_z63_orientation_copy_gate
.type fx_z63_orientation_copy_gate,%function
fx_z63_orientation_copy_gate:
    mov x3, x19
    b fx_z63_orientation_copy
.size fx_z63_orientation_copy_gate, .-fx_z63_orientation_copy_gate

.p2align 2
.global fx_z63_lang_menu_gate
.type fx_z63_lang_menu_gate,%function
fx_z63_lang_menu_gate:
    stp x0, x1, [sp, #-16]!
    adrp x1, fx_lang_unlock_active
    add x1, x1, :lo12:fx_lang_unlock_active
    ldar w1, [x1]
    cbnz w1, 1f
    ldp x0, x1, [sp], #16
    cbz w0, 2f
    PIE_JUMP Z63_LANG_MENU_RESUME
1:  ldp x0, x1, [sp], #16
    PIE_JUMP Z63_LANG_MENU_RESUME
2:  PIE_JUMP Z63_LANG_MENU_SKIP
.size fx_z63_lang_menu_gate, .-fx_z63_lang_menu_gate

.p2align 2
.global fx_z63_lang_allow_gate
.type fx_z63_lang_allow_gate,%function
fx_z63_lang_allow_gate:
    stp x0, x1, [sp, #-16]!
    adrp x0, fx_lang_unlock_active
    add x0, x0, :lo12:fx_lang_unlock_active
    ldar w1, [x0]
    cbnz w1, 1f
    ldp x0, x1, [sp], #16
    b.eq 2f
    PIE_JUMP Z63_LANG_ALLOW_SKIP
1:  ldp x0, x1, [sp], #16
    mov w0, #1
2:  PIE_JUMP Z63_LANG_ALLOW_RESUME
.size fx_z63_lang_allow_gate, .-fx_z63_lang_allow_gate

.p2align 2
.global fx_z63_lang_init_gate
.type fx_z63_lang_init_gate,%function
fx_z63_lang_init_gate:
    stp x0, x1, [sp, #-16]!
    adrp x0, fx_lang_unlock_active
    add x0, x0, :lo12:fx_lang_unlock_active
    ldar w1, [x0]
    cbnz w1, 1f
    ldp x0, x1, [sp], #16
    b.eq 2f
    PIE_JUMP Z63_LANG_INIT_SKIP
1:  ldp x0, x1, [sp], #16
2:  PIE_JUMP Z63_LANG_INIT_RESUME
.size fx_z63_lang_init_gate, .-fx_z63_lang_init_gate

.p2align 2
.global fx_z63_highlight_program_gate
.type fx_z63_highlight_program_gate,%function
fx_z63_highlight_program_gate:
    ldr x2, [x24]
    ldr w2, [x2, #0x1c10]
    b fx_z63_highlight_program
.size fx_z63_highlight_program_gate, .-fx_z63_highlight_program_gate

/* === Milestone 3A PIE-safe gates === */

.p2align 2
.global fx_z63_record_sound_gate
.type fx_z63_record_sound_gate,%function
fx_z63_record_sound_gate:
    stp x29, x30, [sp, #-48]!
    mov x29, sp
    stp x19, x20, [sp, #16]
    stp x21, x22, [sp, #32]
    mov x19, x0
    mov w20, w2
    mov x21, x8
    blr x8
    mov x22, x0
    mov x0, x19
    mov w1, w20
    mov x2, x21
    ldr x3, [x29, #8]
    bl fx_z63_record_sound
    mov x0, x22
    ldp x21, x22, [sp, #32]
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #48
    ret
.size fx_z63_record_sound_gate, .-fx_z63_record_sound_gate

.p2align 2
.global fx_z63_photo_finish_gate
.type fx_z63_photo_finish_gate,%function
fx_z63_photo_finish_gate:
    stp x29, x30, [sp, #-48]!
    mov x29, sp
    stp x19, x20, [sp, #16]
    str x21, [sp, #32]
    mov x19, x1
    mov x21, x0
    bl 1f
    mov x20, x0
    mov x0, x19
    mov x1, x21
    ldr x2, [x29, #8]
    bl fx_z63_photo_finished
    mov x0, x20
    ldr x21, [sp, #32]
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #48
    ret
1:  mov x3, x1
    PIE_JUMP Z63_PHOTO_DESCRIBE_RESUME
.size fx_z63_photo_finish_gate, .-fx_z63_photo_finish_gate

.p2align 2
.global fx_z63_photo_tone_gate
.type fx_z63_photo_tone_gate,%function
fx_z63_photo_tone_gate:
    stp x1, x30, [sp, #-16]!
    mov x0, x1
    ldr w1, [x0, #0x1998]
    bl fx_z63_photo_tone
    mov w8, w0
    ldp x1, x30, [sp], #16
    ret
.size fx_z63_photo_tone_gate, .-fx_z63_photo_tone_gate

ENTRY_GATE fx_z63_theme_box_gate, fx_z63_theme_box, Z63_THEME_BOX_RESUME, sub sp, sp, #0x40
ENTRY_GATE fx_z63_theme_draw_gate, fx_z63_theme_draw, Z63_THEME_DRAW_RESUME, sub sp, sp, #0x1b0
ENTRY_GATE fx_z63_theme_tile_gate, fx_z63_theme_tile, Z63_THEME_COLOUR_FN, nop

.p2align 2
.global fx_z63_theme_erase_gate
.type fx_z63_theme_erase_gate,%function
fx_z63_theme_erase_gate:
    stp x0, x1, [sp, #-16]!
    mov x0, x20
    mov x1, x19
    ldr w2, [sp, #0x3c]
    bl fx_z63_theme_erased
    ldp x0, x1, [sp], #16
    ldp x20, x19, [sp, #0x30]
    PIE_JUMP Z63_THEME_ERASE_RESUME
.size fx_z63_theme_erase_gate, .-fx_z63_theme_erase_gate

.p2align 2
.global fx_z63_theme_colour_gate
.type fx_z63_theme_colour_gate,%function
fx_z63_theme_colour_gate:
    ldr x8, 9f
    ldr x8, [x8]
    ldr w0, [x8, w0, uxtw #2]
    ret
    .balign 8
9:  .quad Z63_THEME_COLOUR_VAR
.size fx_z63_theme_colour_gate, .-fx_z63_theme_colour_gate

.p2align 2
.global fx_z63_theme_faded_gate
.type fx_z63_theme_faded_gate,%function
fx_z63_theme_faded_gate:
    ldr x8, 9f
    ldr x8, [x8]
    ldr w0, [x8, w0, uxtw #2]
    cmp w1, #0xff
    b.hi 1f
    PIE_JUMP Z63_THEME_FADED_RESUME
1:  ret
    .balign 8
9:  .quad Z63_THEME_COLOUR_VAR
.size fx_z63_theme_faded_gate, .-fx_z63_theme_faded_gate

/* Private non-link routes. Scalar C only. Execute displaced instruction once. */
.macro BLUE_GATE name, which, original, after
.p2align 2
.global \name
.type \name,%function
\name:
    sub sp, sp, #176
    stp x0,x1,[sp,#0]
    stp x8,x9,[sp,#64]
    stp x2,x3,[sp,#16]
    stp x10,x11,[sp,#80]
    stp x4,x5,[sp,#32]
    stp x12,x13,[sp,#96]
    stp x6,x7,[sp,#48]
    stp x14,x15,[sp,#112]
    stp x16,x17,[sp,#128]
    stp x18,x30,[sp,#144]
    mrs x10,nzcv
    str x10,[sp,#160]
.if \which == 2
    ldr x10,[x19,#40]
    mov w1,wzr
    ldr w2,[x10]
    ldr w3,[x10,#16]
.else
    uxth w1,w0
    orr w1,w1,w9,lsl #16
    mov w2,w8
    mov w3,w11
.endif
    mov w0,#\which
    bl blue_event
    ldr x10,[sp,#160]
    msr nzcv,x10
    ldp x18,x30,[sp,#144]
    ldp x16,x17,[sp,#128]
    ldp x14,x15,[sp,#112]
    ldp x6,x7,[sp,#48]
    ldp x12,x13,[sp,#96]
    ldp x4,x5,[sp,#32]
    ldp x10,x11,[sp,#80]
    ldp x2,x3,[sp,#16]
    ldp x8,x9,[sp,#64]
    ldp x0,x1,[sp,#0]
    add sp,sp,#176
    .inst \original
    PIE_JUMP \after
.size \name,.-\name
.endm


BLUE_GATE blue_meter_gate, 3, 0x1ac92500, 0x40c82214
