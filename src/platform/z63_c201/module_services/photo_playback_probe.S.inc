/* H22 playback observations and local preview size selection. Each entry is one release-published word.
 * No service calls, waits, or retries in the playback task. */
.pushsection .bss,"aw",%nobits
.balign 8
.global fx_z63_hif_events
.hidden fx_z63_hif_events
fx_z63_hif_events:
    .zero 544
.popsection

.macro HIF_RECORD kind
    stp x9, x10, [sp, #-32]!
    stp x11, x12, [sp, #16]
    adrp x9, fx_z63_hif_events
    add x9, x9, :lo12:fx_z63_hif_events
    ldaxr w10, [x9]
    cbnz w10, 8f
    mov w10, #1
    stxr w11, w10, [x9]
    cbnz w11, 9f
    ldr w10, [x9, #4]
    and w11, w10, #63
    add x11, x9, x11, lsl #3
    add x11, x11, #8
    add w10, w10, #1
.if \kind == 1
    and w12, w8, #0xffff
.elseif \kind == 2
    and w12, w25, #0xffff
.elseif \kind == 3
    mov w12, #1
.elseif \kind == 4
    mov w12, w2
.elseif \kind == 14
    ldrh w12, [x26]
.elseif \kind == 15
    ldrh w12, [x22]
.elseif \kind == 10
    ldrh w12, [x20, #2]
.elseif \kind == 11
    ldrb w12, [x20, #0xc]
.elseif \kind == 12
    and w12, w0, #0xffff
.elseif \kind == 7 || \kind == 8 || \kind == 9
    ldrh w12, [x20]
.else
    ldrh w12, [x19]             /* Low DCF key bits for correlation only. */
.endif
.if \kind == 7 || \kind == 8 || \kind == 9
    str x13, [sp, #-16]!
    ldrb w13, [x20, #0x14]       /* view */
    orr w12, w12, w13, lsl #16
    mov w13, #\kind
    orr w12, w12, w13, lsl #24
    ldr x13, [sp], #16
.else
    movk w12, #(\kind << 8), lsl #16
.endif
    orr x12, x12, x10, lsl #32
    stlr x12, [x11]
    add x11, x9, #4
    stlr w10, [x11]
    stlr wzr, [x9]
    b 9f
8:  clrex
9:  ldp x11, x12, [sp, #16]
    ldp x9, x10, [sp], #32
.endm

.macro HIF_PROBE name, kind, resume
.p2align 2
.global \name
.type \name,%function
\name:
    /* Reproduce the displaced instruction once. Only sample registers:
     * there is no extra pointer or descriptor access, even on an error. */
.if \kind == 1
    ldr w8, [x1, #8]
.elseif \kind == 2
    mov w0, w25
.elseif \kind == 3
    sub sp, sp, #0x1f0
.else
    ldrb w2, [x20, #24]
.endif
    HIF_RECORD \kind
    PIE_JUMP \resume
.size \name, .-\name
.endm

HIF_PROBE fx_z63_hif_select, 1, PT_HIF_SELECT_NEXT
HIF_PROBE fx_z63_hif_decode, 2, PT_HIF_DECODE_NEXT
HIF_PROBE fx_z63_hif_display, 3, PT_HIF_DISPLAY_NEXT
HIF_PROBE fx_z63_hif_finish, 4, PT_HIF_FINISH_NEXT

/* Keep the original getter result in w8[13:12]. Only the local choice
 * of preview size, surface packing or NEF reader can differ. The cached
 * tone, image metadata, display colour and validation remain stock.
 * List/single: x19=request. Surface: x20=job. NEF reader: x19=output.
 * Each caller supplies the current cache in x0. No flag-setting ops. */
.macro HIF_LOCAL name, kind
.p2align 2
.global \name
.type \name,%function
\name:
    ldrh w8, [x0, #0x18]
    stp x9, x10, [sp, #-16]!
    ubfx w9, w8, #12, #2
    cbnz w9, 1f
    ldrb w9, [x0, #3]
    tbz w9, #6, 1f              /* HEIF image or embedded HEVC preview */
    ldrh w9, [x0, #0x16]
    tbz w9, #0, 1f              /* recognized make and model */
    ubfx w10, w9, #2, #3
.if \kind == 13
    ldrb w9, [x19]
    and w9, w9, #15
    eor w9, w9, #2              /* NEF output key */
    cbnz w9, 1f
    b 3f
.elseif \kind == 7 || \kind == 8
    ldr w9, [x20, #0x14]
    lsr w9, w9, #2
    cbnz w9, 1f                 /* keep the original JPEG thumbnail */
    ldr w9, [x20, #0xc]
    eor w9, w9, #3
    cbnz w9, 1f
    ldrb w9, [x20]
.else
    ldr w9, [x19, #4]
    eor w9, w9, #1
    cbnz w9, 4f
    ldrb w9, [x19]
    and w9, w9, #15
    eor w9, w9, #2
    cbnz w9, 1f
    b 3f
4:  eor w9, w9, #2              /* request type 3 */
    cbnz w9, 1f
    ldrb w9, [x19]
.endif
.if \kind != 13
    and w9, w9, #15
    eor w9, w9, #1              /* HIF key */
    cbnz w9, 1f
    bic w10, w10, #2            /* sRGB or legacy SDR with mixed tags */
    eor w10, w10, #1
    cbnz w10, 1f
    b 5f
.endif
.if \kind != 7 && \kind != 8
3:  sub w10, w10, #1            /* NEF: sRGB or Adobe RGB */
    lsr w10, w10, #1
    cbnz w10, 1f
.endif
5:  HIF_RECORD \kind
    mov w0, #1
    b 2f
1:  ubfx w0, w8, #12, #2
2:  ldp x9, x10, [sp], #16
    ret
.size \name, .-\name
.endm

HIF_LOCAL fx_z63_hif_size_list, 5
HIF_LOCAL fx_z63_hif_size_one, 6
HIF_LOCAL fx_z63_hif_buffer_live, 7
HIF_LOCAL fx_z63_hif_buffer_still, 8
HIF_LOCAL fx_z63_nef_preview, 13

/* Common read/size rejection, before the path probe. x20 is the live job.
 * Keep the stock error even if another producer owns the log ring. */
.p2align 2
.global fx_z63_hif_reject
.type fx_z63_hif_reject,%function
fx_z63_hif_reject:
    mov w8, #1
    HIF_RECORD 9
    HIF_RECORD 10
    HIF_RECORD 11
    HIF_RECORD 12
    PIE_JUMP PT_HIF_REJECT_NEXT
.size fx_z63_hif_reject, .-fx_z63_hif_reject

/* C2.01 preselection excludes all six candidates for type 3 unless the
 * classifier reports an HEVC-capable image. The classifier saves its LR
 * at incoming SP and reuses x19 for a DCF handle. Consult a request only
 * at these two verified call sites, where the key is live across the call.
 * Preserve the getter's w8, flags, and the cache (including prior errors). */
.p2align 2
.global fx_z63_hif_ui
.type fx_z63_hif_ui,%function
fx_z63_hif_ui:
    ldrh w8, [x0, #0x18]
    stp x9, x10, [sp, #-16]!
    ubfx w9, w8, #12, #2
    cbnz w9, 1f
    ldrb w9, [x0, #3]
    tbz w9, #6, 1f
    ldrh w9, [x0, #0x16]
    tbz w9, #0, 1f
    ubfx w9, w9, #2, #3
    bic w9, w9, #2
    eor w9, w9, #1
    cbnz w9, 1f
    ldr x9, [sp, #16]
    movz x10, #(PT_HIF_UI_FIRST_RETURN & 0xffff)
    movk x10, #(PT_HIF_UI_FIRST_RETURN >> 16), lsl #16
    eor x10, x9, x10
    cbnz x10, 3f
    ldrb w9, [x26]
    and w9, w9, #15
    eor w9, w9, #1
    cbnz w9, 1f
    HIF_RECORD 14
    b 4f
3:  movz x10, #(PT_HIF_UI_SECOND_RETURN & 0xffff)
    movk x10, #(PT_HIF_UI_SECOND_RETURN >> 16), lsl #16
    eor x10, x9, x10
    cbnz x10, 1f
    ldrb w9, [x22]
    and w9, w9, #15
    eor w9, w9, #1
    cbnz w9, 1f
    HIF_RECORD 15
4:  mov w0, #1
    b 2f
1:  ubfx w0, w8, #12, #2
2:  ldp x9, x10, [sp], #16
    ret
.size fx_z63_hif_ui, .-fx_z63_hif_ui
