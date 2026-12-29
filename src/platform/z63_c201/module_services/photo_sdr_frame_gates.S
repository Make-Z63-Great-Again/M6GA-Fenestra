/* C2.01. Preserve the stock layout reads. Only the named tone/space loads
 * receive a per-frame projection. x16 is the verified branch scratch at
 * these sites. The scalar helper is compiled with -mgeneral-regs-only. */
#include "photo_sdr_frame.h"
#include "photo_sdr_frame_addrs.h"
.text

.p2align 2
.global fx_z63_sdr_frame_prepare_gate
.type fx_z63_sdr_frame_prepare_gate,%function
fx_z63_sdr_frame_prepare_gate:
    stp x0, x30, [sp, #-16]!
    bl pt_sdr_prepare
    ldp x0, x30, [sp], #16
    ldr x16, 1f
    br x16
    .balign 8
1:  .quad Z63_PTF_PREPARE_STOCK
.size fx_z63_sdr_frame_prepare_gate, .-fx_z63_sdr_frame_prepare_gate

/* The two stock allocators have cleared all context bytes here. Clear
 * any old association even for callers which bypass both still builders. */
.p2align 2
.global fx_z63_sdr_frame_recycle_gate
.type fx_z63_sdr_frame_recycle_gate,%function
fx_z63_sdr_frame_recycle_gate:
    stp x0, x1, [sp, #-80]!
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x18, x30, [sp, #64]
    bl pt_sdr_forget
    ldp x18, x30, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #80
    mov w8, #0x44b0
    ldr x16, 1f
    br x16
    .balign 8
1:  .quad Z63_PTF_RECYCLE_SITE + 4
.size fx_z63_sdr_frame_recycle_gate, .-fx_z63_sdr_frame_recycle_gate

.macro PT_LOAD name, site, src, dst, offset, owner, field
.p2align 2
.global fx_z63_sdr_frame_\name\()_gate
.type fx_z63_sdr_frame_\name\()_gate,%function
fx_z63_sdr_frame_\name\()_gate:
    stp x0, x1, [sp, #-160]!
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    stp x8, x9, [sp, #64]
    stp x10, x11, [sp, #80]
    stp x12, x13, [sp, #96]
    stp x14, x15, [sp, #112]
    mrs x16, nzcv
    stp x16, x17, [sp, #128]
    stp x18, x30, [sp, #144]
    mov x0, \src
    mov x1, \owner
    mov w2, #\field
    bl pt_sdr_project
    ldp x16, x17, [sp, #128]
    msr nzcv, x16
    mov w16, w0
    ldp x18, x30, [sp, #144]
    ldp x14, x15, [sp, #112]
    ldp x12, x13, [sp, #96]
    ldp x10, x11, [sp, #80]
    ldp x8, x9, [sp, #64]
    ldp x6, x7, [sp, #48]
    ldp x4, x5, [sp, #32]
    ldp x2, x3, [sp, #16]
    ldp x0, x1, [sp], #160
    cbz w16, 1f
    mov \dst, wzr
.if \field == PT_SDR_FILE_TONE
    tbz w16, #1, 2f
    mov w10, wzr
.elseif \field == PT_SDR_EMBEDDED
    /* Stock csel uses w9 for the SDR colour, 1 = sRGB, 2 = Adobe RGB. */
    tbz w16, #1, 2f
    mov w9, #1
.elseif \field == PT_SDR_CACHE_COLOR
    mov w8, wzr
.endif
    b 2f
1:  ldr \dst, [\src, #\offset]
2:  ldr x16, 3f
    br x16
    .balign 8
3:  .quad \site + 4
.size fx_z63_sdr_frame_\name\()_gate, .-fx_z63_sdr_frame_\name\()_gate
.endm

PT_LOAD isp_color,   Z63_PTF_ISP_COLOR_SITE,   x1,  w13, 0x4d0, x24, PT_SDR_ISP_COLOR
PT_LOAD isp_tone,    Z63_PTF_ISP_TONE_SITE,    x1,  w8,  0x2fc, x24, PT_SDR_ISP_TONE
PT_LOAD exif_space,  Z63_PTF_EXIF_SPACE_SITE,  x9,  w9,  0x2fc, x1,  PT_SDR_FILE_TONE
PT_LOAD maker_space, Z63_PTF_MAKER_SPACE_SITE, x9,  w9,  0x2fc, x1,  PT_SDR_FILE_TONE
PT_LOAD maker_tone,  Z63_PTF_MAKER_TONE_SITE,  x8,  w8,  0x2fc, xzr, PT_SDR_TONE
PT_LOAD interop,     Z63_PTF_INTEROP_SITE,     x8,  w8,  0x4d0, x1,  PT_SDR_FILE_COLOR
PT_LOAD gamma,       Z63_PTF_GAMMA_SITE,       x8,  w8,  0x4d0, x1,  PT_SDR_FILE_COLOR
PT_LOAD embedded,    Z63_PTF_EMBEDDED_SITE,    x8,  w8,  0x2fc, x21, PT_SDR_EMBEDDED
PT_LOAD cache_space, Z63_PTF_CACHE_SPACE_SITE, x20, w9,  0x2fc, xzr, PT_SDR_CACHE_COLOR
PT_LOAD cache_tone,  Z63_PTF_CACHE_TONE_SITE,  x20, w8,  0x2fc, xzr, PT_SDR_CACHE_TONE
