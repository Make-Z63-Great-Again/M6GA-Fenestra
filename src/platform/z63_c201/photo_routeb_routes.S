/* C2.01 Route B production route gates.
 *
 * Each installed route replaces one stock BL. The generated route veneer
 * restores x16/x17, then this gate saves LR, calls the C adapter with the
 * original arguments, and returns to the stock continuation. The C adapter
 * always calls the stock continuation first (or unchanged) under the
 * default-off compile, evidence and preimage gates. */

.text

.macro FX_ROUTE_B_GATE name, adapter
.global \name
.type \name,%function
\name:
    str x30, [sp, #-16]!
    bl \adapter
    ldr x30, [sp], #16
    ret
.size \name, .-\name
.endm

FX_ROUTE_B_GATE fx_z63_photo_routeb_lv_gate, fx_z63_photo_tools_routeb_lv_route
FX_ROUTE_B_GATE fx_z63_photo_routeb_af_gate, fx_z63_photo_tools_routeb_af_route

/* JPEG call site keeps K/P/F in callee-saved x19/x24/x25 (0x40E8F278). */
.global fx_z63_photo_routeb_jpeg_gate
.type fx_z63_photo_routeb_jpeg_gate,%function
fx_z63_photo_routeb_jpeg_gate:
    str x30, [sp, #-16]!
    mov x2, x19
    mov x3, x24
    mov x4, x25
    bl fx_z63_photo_tools_routeb_jpeg
    ldr x30, [sp], #16
    ret
.size fx_z63_photo_routeb_jpeg_gate, .-fx_z63_photo_routeb_jpeg_gate

/* HEIF call site keeps K in x19 (0x40E8F764). */
.global fx_z63_photo_routeb_heif_gate
.type fx_z63_photo_routeb_heif_gate,%function
fx_z63_photo_routeb_heif_gate:
    str x30, [sp, #-16]!
    mov x2, x19
    bl fx_z63_photo_tools_routeb_heif
    ldr x30, [sp], #16
    ret
.size fx_z63_photo_routeb_heif_gate, .-fx_z63_photo_routeb_heif_gate
