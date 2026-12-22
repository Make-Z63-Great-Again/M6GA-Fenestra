/* Stock audio-control message 0x111, 0x40C814C8: the first instruction of the
 * capture-block arm (mov x8,#0xfa58). x19 = message; no other caller-saved
 * register is live here. LR is saved in the stock frame and is not live. The
 * gate runs the displaced instructions 0x40C814C8..0x40C814D8 and resumes at
 * 0x40C814DC. */
.text
.p2align 2
.global z63_audio_capture_gate
.type z63_audio_capture_gate,%function
z63_audio_capture_gate:
#ifdef FX_Z63_EMBEDDED
    adrp x16, fx_card_port_phase
    add x16, x16, :lo12:fx_card_port_phase
    ldar w16, [x16]
    cbz w16, 1f
#endif
    mov x0, x19
    bl fx_z63_audio_filter_block
1:  mov x8, #0xfa58
    ldr x9, [x19, #0x28]
    movk x8, #0x2e7, lsl #16
    movk x8, #0xa, lsl #32
    movk x8, #0, lsl #48
    movz x16, #0x14dc
    movk x16, #0x40c8, lsl #16
    br x16
.size z63_audio_capture_gate, .-z63_audio_capture_gate
