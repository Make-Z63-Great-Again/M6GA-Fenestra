/* AUCTRL msg 0x111 PCM hook gate.
 *
 * Site 0x40C814C8 (mov x8,#0xfa58) is replaced by `b z63_route_wrap_N`,
 * the generic wrapper that pops the veneer's x16/x17 frame and tail-calls
 * this gate.  x19 = AUCTRL message object.  The site is a movz, not a BL,
 * so LR is irrelevant here; the gate executes the displaced movz/movk
 * chain and branches to the resume address 0x40C814DC.  The stock handler
 * saved x30 in its prologue and restores it at 0x40C816C4, so clobbering
 * LR with the bl below is safe.  x19-x28 are never touched. */
.text
.p2align 2
.global z63_audio_nf_gate
.type z63_audio_nf_gate,%function
z63_audio_nf_gate:
    mov x0, x19
    bl fx_z63_audio_nf_gate
    mov x8, #0xfa58
    movk x8, #0x2e7, lsl #16
    movk x8, #0xa, lsl #32
    movk x8, #0, lsl #48
    ldr x9, [x19, #0x28]
    ldr x16, 1f
    br x16
.p2align 3
1:  .quad 0x40C814DC
.size z63_audio_nf_gate, .-z63_audio_nf_gate
