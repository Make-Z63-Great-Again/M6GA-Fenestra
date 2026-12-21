/* C2.01 Route B production route gates.
 *
 * Each installed route replaces one stock BL. The generated route veneer
 * restores x16/x17, then this gate saves LR, calls the C adapter with the
 * original arguments, and returns to the stock continuation. The adapters
 * are reached through the hook-service table published by the thin Port
 * service, so the assembly carries no direct C symbol reference. */

.section .data.rel.ro.fx_z63_photo_tools_service,"aw",%progbits
.p2align 3
.global fx_z63_photo_tools_service
.type fx_z63_photo_tools_service,%object
fx_z63_photo_tools_service:
    .quad fx_z63_photo_tools_routeb_lv_route      /* 0x00 */
    .quad fx_z63_photo_tools_routeb_af_route      /* 0x08 */
    .quad fx_z63_photo_tools_routeb_jpeg          /* 0x10 */
    .quad fx_z63_photo_tools_routeb_heif          /* 0x18 */
.size fx_z63_photo_tools_service, .-fx_z63_photo_tools_service

/* x16 = adapter address for table slot \slot */
.macro FX_PT_SERVICE slot
    adrp x16, fx_z63_photo_tools_service
    add x16, x16, :lo12:fx_z63_photo_tools_service
    ldr x16, [x16, \slot]
.endm

.text

.macro FX_ROUTE_B_GATE name, slot
.global \name
.type \name,%function
\name:
    str x30, [sp, #-16]!
    FX_PT_SERVICE \slot
    blr x16
    ldr x30, [sp], #16
    ret
.size \name, .-\name
.endm

FX_ROUTE_B_GATE fx_z63_photo_routeb_lv_gate, 0x00
FX_ROUTE_B_GATE fx_z63_photo_routeb_af_gate, 0x08

/* JPEG call site keeps K/P/F in callee-saved x19/x24/x25 (0x40E8F278). */
.global fx_z63_photo_routeb_jpeg_gate
.type fx_z63_photo_routeb_jpeg_gate,%function
fx_z63_photo_routeb_jpeg_gate:
    str x30, [sp, #-16]!
    mov x2, x19
    mov x3, x24
    mov x4, x25
    FX_PT_SERVICE 0x10
    blr x16
    ldr x30, [sp], #16
    ret
.size fx_z63_photo_routeb_jpeg_gate, .-fx_z63_photo_routeb_jpeg_gate

/* HEIF call site keeps K in x19 (0x40E8F764). */
.global fx_z63_photo_routeb_heif_gate
.type fx_z63_photo_routeb_heif_gate,%function
fx_z63_photo_routeb_heif_gate:
    str x30, [sp, #-16]!
    mov x2, x19
    FX_PT_SERVICE 0x18
    blr x16
    ldr x30, [sp], #16
    ret
.size fx_z63_photo_routeb_heif_gate, .-fx_z63_photo_routeb_heif_gate
