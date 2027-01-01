/* PIE-safe AArch64 gates for camera.photo.tools v2 on Z6III C2.01.
 * Every exit back to NOR stock firmware uses a 64-bit literal indirect jump
 * (PIE_JUMP) so DDR Port placement >24 GiB from NOR never overflows b/bl.
 *
 * NOTE: Does NOT define fx_z63_photo_tools_service (that symbol is the
 * FxZ63ModuleService descriptor in photo_tools_svc.c). */
#include "photo_tools_addrs.h"
#include "photo_sdr_frame_addrs.h"

.text

.macro PIE_JUMP target
    ldr x16, 99f
    br x16
    .balign 8
99: .quad \target
.endm

/* Replaces BL at Z63_PT_SDR_CTX_SITE.
 * x19 is the new context. The verified outer frame saved LR at +16 and
 * the original x20 at +80. A settings-only snapshot has no numbered job.
 * Offsets below include this handler's own 32-byte frame. */
.p2align 2
.global fx_z63_photo_sdr_ctx_gate
.type fx_z63_photo_sdr_ctx_gate,%function
fx_z63_photo_sdr_ctx_gate:
    stp x29, x30, [sp, #-32]!
    stp x0, x1, [sp, #16]
    mov x0, x19
    ldr x1, [sp, #112]
    ldr x2, [sp, #48]
    bl pt_sdr_snapshot
    ldp x0, x1, [sp, #16]
    ldp x29, x30, [sp], #32
    PIE_JUMP Z63_PT_SDR_STOCK_CTX
.size fx_z63_photo_sdr_ctx_gate, .-fx_z63_photo_sdr_ctx_gate

/* This builder writes the mode after computing dimensions. Wait for success. */
.p2align 2
.global fx_z63_photo_sdr_shot_gate
.type fx_z63_photo_sdr_shot_gate,%function
fx_z63_photo_sdr_shot_gate:
    stp x1, x30, [sp, #-16]!
    ldr x16, 2f
    blr x16
    cmp w0, #1
    b.ne 1f
    ldr x0, [sp]
    mov x1, x19
    bl fx_z63_photo_tools_sdr_apply_shot
    mov w0, #1
1:  ldp x1, x30, [sp], #16
    ret
    .balign 8
2:  .quad Z63_PT_SDR_STOCK_SHOT
.size fx_z63_photo_sdr_shot_gate, .-fx_z63_photo_sdr_shot_gate

/* The stock synchronous calls return a boolean. On failure only, pass the
 * sequence from the caller's job to the Port. Never touch the request. */
.macro SDR_RESULT name, target
.p2align 2
.global \name
.type \name,%function
\name:
    ldr w16, [x19]
    stp x16, x30, [sp, #-16]!
    ldr x16, 2f
    blr x16
    cbnz w0, 1f
    ldr w0, [sp]
    bl fx_z63_photo_tools_sdr_failed
    mov w0, wzr
1:  ldp x16, x30, [sp], #16
    ret
    .balign 8
2:  .quad \target
.size \name, .-\name
.endm

SDR_RESULT fx_z63_photo_sdr_sync_gate, Z63_PT_SDR_STOCK_SYNC
SDR_RESULT fx_z63_photo_sdr_copy_gate, Z63_PT_SDR_STOCK_COPY

/* Route B production gates (pass-through PIE_JUMP when Route B is compiled out). */
.p2align 2
.global fx_z63_photo_routeb_lv_gate
.type fx_z63_photo_routeb_lv_gate,%function
fx_z63_photo_routeb_lv_gate:
#if FX_Z63_ROUTE_B_PRODUCTION
    str x30, [sp, #-16]!
    bl fx_z63_photo_tools_routeb_lv_route
    ldr x30, [sp], #16
    ret
#else
    PIE_JUMP Z63_PT_RB_STOCK_LV
#endif
.size fx_z63_photo_routeb_lv_gate, .-fx_z63_photo_routeb_lv_gate

.p2align 2
.global fx_z63_photo_routeb_af_gate
.type fx_z63_photo_routeb_af_gate,%function
fx_z63_photo_routeb_af_gate:
#if FX_Z63_ROUTE_B_PRODUCTION
    str x30, [sp, #-16]!
    bl fx_z63_photo_tools_routeb_af_route
    ldr x30, [sp], #16
    ret
#else
    PIE_JUMP Z63_PT_RB_STOCK_AF
#endif
.size fx_z63_photo_routeb_af_gate, .-fx_z63_photo_routeb_af_gate

/* JPEG call site keeps K/P/F in callee-saved x19/x24/x25 (Z63_PT_RB_JPEG_SITE). */
.p2align 2
.global fx_z63_photo_routeb_jpeg_gate
.type fx_z63_photo_routeb_jpeg_gate,%function
fx_z63_photo_routeb_jpeg_gate:
#if FX_Z63_ROUTE_B_PRODUCTION
    str x30, [sp, #-16]!
    mov x2, x19
    mov x3, x24
    mov x4, x25
    bl fx_z63_photo_tools_routeb_jpeg
    ldr x30, [sp], #16
    ret
#else
    PIE_JUMP Z63_PT_RB_STOCK_JPEG
#endif
.size fx_z63_photo_routeb_jpeg_gate, .-fx_z63_photo_routeb_jpeg_gate

/* HEIF call site keeps K in x19 (Z63_PT_RB_HEIF_SITE). */
.p2align 2
.global fx_z63_photo_routeb_heif_gate
.type fx_z63_photo_routeb_heif_gate,%function
fx_z63_photo_routeb_heif_gate:
#if FX_Z63_ROUTE_B_PRODUCTION
    str x30, [sp, #-16]!
    mov x2, x19
    bl fx_z63_photo_tools_routeb_heif
    ldr x30, [sp], #16
    ret
#else
    PIE_JUMP Z63_PT_RB_STOCK_HEIF
#endif
.size fx_z63_photo_routeb_heif_gate, .-fx_z63_photo_routeb_heif_gate

/* NEF writer displaced-first-instruction stubs using PIE_JUMP back to NOR. */
.p2align 2
.global fx_z63_photo_nef45_original
.type fx_z63_photo_nef45_original,%function
fx_z63_photo_nef45_original:
    .inst Z63_PT_NEF45_STOCK
    PIE_JUMP Z63_PT_NEF45_RESUME
.size fx_z63_photo_nef45_original, .-fx_z63_photo_nef45_original

.p2align 2
.global fx_z63_photo_nef0b_original
.type fx_z63_photo_nef0b_original,%function
fx_z63_photo_nef0b_original:
    .inst Z63_PT_NEF0B_STOCK
    PIE_JUMP Z63_PT_NEF0B_RESUME
.size fx_z63_photo_nef0b_original, .-fx_z63_photo_nef0b_original

.p2align 2
.global fx_z63_photo_nefxmp_original
.type fx_z63_photo_nefxmp_original,%function
fx_z63_photo_nefxmp_original:
    .inst Z63_PT_NEFXMP_STOCK
    PIE_JUMP Z63_PT_NEFXMP_RESUME
.size fx_z63_photo_nefxmp_original, .-fx_z63_photo_nefxmp_original

#if defined(FX_CARD_PORT_INPUTS)
#include "photo_playback_probe.S.inc"
#endif
