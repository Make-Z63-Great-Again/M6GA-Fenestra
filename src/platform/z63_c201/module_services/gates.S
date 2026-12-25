/* Entry code of the services whose place in the firmware is not a plain call with C arguments. */
.text

/* Instead of `blr x8` (x0 to, x1 from, w2 bytes, x8 the copy function): the copy, then the service. */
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

/* At a function's entry: the service may change x0..x8, then the function's first instruction and the rest of it. */
.macro ENTRY_GATE name, service, next, first:vararg
    GATE \name, \service, \next, 0, \first
.endm
/* may_skip: with an answer other than 0 the function is left out; its answer is then the frame's x0 */
.macro GATE name, service, next, may_skip, first:vararg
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
    .if \may_skip
    cbnz w0, 2f
    .endif
    ldp x0, x1, [sp, #0]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x30, [sp, #64]
    add sp, sp, #80
    \first
    b \next
    .if \may_skip
2:  ldr x0, [sp, #0]
    ldr x30, [sp, #72]
    add sp, sp, #80
    ret
    .endif
.size \name, .-\name
.endm

ENTRY_GATE fx_z63_shutter_request_gate, fx_z63_shutter_request, fx_z63_shutter_request_resume, str x30, [sp, #-0x40]!
ENTRY_GATE fx_z63_shutter_submit_gate, fx_z63_shutter_submit, fx_z63_shutter_submit_resume, sub sp, sp, #0x90

/* Slow-shutter / Bulb single-shot split-curtain branch (0x40f88fb4): skip cmp w20, #5 when WAVS_AT_ONCE is active. */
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
    b fx_z63_shutter_split_resume
1:  ldp x0, x1, [sp], #16
    b fx_z63_shutter_split_single_target
.size fx_z63_shutter_split_gate, .-fx_z63_shutter_split_gate

/* Video orientation recording-start lock (0x40ce5f54): fast-path skip after frame 0. */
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
1:  b fx_z63_orientation_sample_resume
.size fx_z63_orientation_sample_gate, .-fx_z63_orientation_sample_gate

/* Video orientation matrix copy (0x40cf15fc): pass writer object (x19) as 4th argument. */
.p2align 2
.global fx_z63_orientation_copy_gate
.type fx_z63_orientation_copy_gate,%function
fx_z63_orientation_copy_gate:
    mov x3, x19
    b fx_z63_orientation_copy
.size fx_z63_orientation_copy_gate, .-fx_z63_orientation_copy_gate

/* RAM-only 36-language unlock gates (zero SNOR/Flash writes).
 * 0x405c6248: displaced cbz w0, 0x405c625c (Setup -> Language populate) */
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
    b fx_z63_lang_menu_resume
1:  ldp x0, x1, [sp], #16
    b fx_z63_lang_menu_resume
2:  b fx_z63_lang_menu_skip
.size fx_z63_lang_menu_gate, .-fx_z63_lang_menu_gate

/* 0x410e9abc: displaced b.ne 0x410e9ac8 (is_language_allowed). Preserve nzcv when inactive. */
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
    b fx_z63_lang_allow_skip
1:  ldp x0, x1, [sp], #16
    mov w0, #1
2:  b fx_z63_lang_allow_resume
.size fx_z63_lang_allow_gate, .-fx_z63_lang_allow_gate

/* 0x410ea3b4: displaced b.ne 0x410ea3d0 (property 0x2001b00 init). Preserve nzcv when inactive. */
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
    b fx_z63_lang_init_skip
1:  ldp x0, x1, [sp], #16
2:  b fx_z63_lang_init_resume
.size fx_z63_lang_init_gate, .-fx_z63_lang_init_gate

/* The function that describes a finished picture (x0 the shot's settings, x1 the descriptor to fill in), then the
 * photo service, which sees the caller's address. */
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
    b fx_z63_photo_describe_resume
.size fx_z63_photo_finish_gate, .-fx_z63_photo_finish_gate

/* A call with (w0 unit, x1 value); x24 points to the pointer to the shot's settings, whose metering goes along as w2. */
.p2align 2
.global fx_z63_highlight_program_gate
.type fx_z63_highlight_program_gate,%function
fx_z63_highlight_program_gate:
    ldr x2, [x24]
    ldr w2, [x2, #0x1c10]
    b fx_z63_highlight_program
.size fx_z63_highlight_program_gate, .-fx_z63_highlight_program_gate

/* Instead of `ldr w8, [x1, #0x1998]`, the tone mode in a shot's settings: only x1 is live there, x30 is saved. */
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

/* The interface theme. Its drawing: a filled box, an icon, a tab tile's colour lookup. */
ENTRY_GATE fx_z63_theme_box_gate, fx_z63_theme_box, fx_z63_theme_box_resume, sub sp, sp, #0x40
ENTRY_GATE fx_z63_theme_draw_gate, fx_z63_theme_draw, fx_z63_theme_draw_resume, sub sp, sp, #0x1b0
ENTRY_GATE fx_z63_theme_tile_gate, fx_z63_theme_tile, fx_z63_theme_colour, nop

/* The end of the erase function: x20 the rectangle, x19 the surface's size, [sp, #0x2c] what was erased. */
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
    b fx_z63_theme_erase_resume
.size fx_z63_theme_erase_gate, .-fx_z63_theme_erase_gate

/* Two small functions that read a colour (w0) from the camera's own palette: through the palette variable instead. */
.p2align 2
.global fx_z63_theme_colour_gate
.type fx_z63_theme_colour_gate,%function
fx_z63_theme_colour_gate:
    ldr x8, 9f
    ldr x8, [x8]
    ldr w0, [x8, w0, uxtw #2]
    ret
.size fx_z63_theme_colour_gate, .-fx_z63_theme_colour_gate
.global fx_z63_theme_faded_gate
.type fx_z63_theme_faded_gate,%function
fx_z63_theme_faded_gate:                /* w1: opacity, above 255: the colour as it is */
    ldr x8, 9f
    ldr x8, [x8]
    ldr w0, [x8, w0, uxtw #2]
    cmp w1, #0xff
    b.hi 1f
    b fx_z63_theme_faded_resume
1:  ret
.size fx_z63_theme_faded_gate, .-fx_z63_theme_faded_gate
.p2align 3
9:  .quad 0xa0305f8d8
