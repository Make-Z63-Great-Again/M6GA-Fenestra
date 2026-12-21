/* C2.01 card-slot write trace gate.
 *
 * The site is the BL 0x402E6474 inside the file-service task's op-8 arm, so
 * LR = site + 4. The generic gate saves LR, calls the C adapter with the
 * original x0..x7, restores LR and returns to that continuation. */
.text

/* Once the Port stops, avoid media locks and plugin state entirely. */
.macro stock_if_stopped stock
#ifdef FX_Z63_EMBEDDED
    adrp x16, fx_card_port_phase
    add x16, x16, :lo12:fx_card_port_phase
    ldar w16, [x16]
    cbnz w16, .Lactive\@
    b \stock
.Lactive\@:
#endif
.endm

.p2align 2
.global fx_z63_movie_write_trace_gate
.type fx_z63_movie_write_trace_gate,%function
fx_z63_movie_write_trace_gate:
    stock_if_stopped fx_z63_movie_stock_write
    str x30, [sp, #-16]!
    bl fx_z63_movie_write_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_movie_write_trace_gate, .-fx_z63_movie_write_trace_gate

/* exFAT open/create thunks 0x40905B48 and 0x40905DE0 both branch into
 * 0x40905B50 with w3 = 0 (open) or 1 (create). Capture the path and returned
 * packed handle without changing stock semantics. */
.p2align 2
.global fx_z63_movie_open_trace_gate
.type fx_z63_movie_open_trace_gate,%function
fx_z63_movie_open_trace_gate:
    mov w3, wzr
    stock_if_stopped fx_z63_movie_stock_open
    str x30, [sp, #-16]!
    bl fx_z63_movie_open_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_movie_open_trace_gate, .-fx_z63_movie_open_trace_gate

.p2align 2
.global fx_z63_movie_create_trace_gate
.type fx_z63_movie_create_trace_gate,%function
fx_z63_movie_create_trace_gate:
    mov w3, #1
    stock_if_stopped fx_z63_movie_stock_open
    str x30, [sp, #-16]!
    bl fx_z63_movie_open_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_movie_create_trace_gate, .-fx_z63_movie_create_trace_gate

/* Call the stock open core through the second instruction of the thunk
 * (0x40905B4C: b 0x40905B50) with C supplying w3 = create_flag. */
.p2align 2
.global fx_z63_movie_stock_open
.type fx_z63_movie_stock_open,%function
fx_z63_movie_stock_open:
    ldr x16, 1f
    br x16
1:  .quad 0x40905b4c
.size fx_z63_movie_stock_open, .-fx_z63_movie_stock_open

/* Close wrapper 0x402E6240 acquires the card-slot lock itself; intercept at
 * its entry so a Safe Stop flush happens before stock close can invalidate
 * the handle. Replay the replaced stack-store prologue in the stock call. */
.p2align 2
.global fx_z63_movie_close_trace_gate
.type fx_z63_movie_close_trace_gate,%function
fx_z63_movie_close_trace_gate:
    stock_if_stopped fx_z63_movie_stock_close
    str x30, [sp, #-16]!
    bl fx_z63_movie_close_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_movie_close_trace_gate, .-fx_z63_movie_close_trace_gate

.p2align 2
.global fx_z63_movie_stock_close
.type fx_z63_movie_stock_close,%function
fx_z63_movie_stock_close:
    str x30, [sp, #-32]!
    ldr x16, 1f
    br x16
1:  .quad 0x402e6244
.size fx_z63_movie_stock_close, .-fx_z63_movie_stock_close

/* Media suspend observe gate: site 0x402E4168 (BL 0x402E4B84) inside the
 * card guard 0x402E4000. Same shape: run the stock translation, return its
 * result unchanged. */
.p2align 2
.global fx_z63_media_suspend_trace_gate
.type fx_z63_media_suspend_trace_gate,%function
fx_z63_media_suspend_trace_gate:
    stock_if_stopped fx_z63_media_stock_xlate
    str x30, [sp, #-16]!
    bl fx_z63_media_suspend_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_media_suspend_trace_gate, .-fx_z63_media_suspend_trace_gate

/* CardService remount check. The C adapter observes a successful remount and
 * releases the Fenestra media latch only after stock storage accepts it. */
.p2align 2
.global fx_z63_media_remount_trace_gate
.type fx_z63_media_remount_trace_gate,%function
fx_z63_media_remount_trace_gate:
    stock_if_stopped fx_z63_media_stock_remount
    str x30, [sp, #-16]!
    bl fx_z63_media_remount_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_media_remount_trace_gate, .-fx_z63_media_remount_trace_gate

/* Thermal sampler observe gate: site 0x4042892C (BL 0x4041237C) in the
 * periodic temperature display/log function 0x40428738. Run the stock
 * sampler, then read the SZ/MAIN/WiFi/CFX out array only while armed. */
.p2align 2
.global fx_z63_thermal_sample_trace_gate
.type fx_z63_thermal_sample_trace_gate,%function
fx_z63_thermal_sample_trace_gate:
    stock_if_stopped fx_z63_thermal_stock_sample
    str x30, [sp, #-16]!
    bl fx_z63_thermal_sample_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_thermal_sample_trace_gate, .-fx_z63_thermal_sample_trace_gate

/* Over-temperature event call gate: site 0x40F5C764 (BL 0x40F638C4) in the
 * stock thermal monitor 0x40F5C6B4. Return the stock flags unchanged and
 * latch the safe-stop handoff only while the guarded recording is hot. */
.p2align 2
.global fx_z63_thermal_event_trace_gate
.type fx_z63_thermal_event_trace_gate,%function
fx_z63_thermal_event_trace_gate:
    stock_if_stopped fx_z63_thermal_stock_event
    str x30, [sp, #-16]!
    bl fx_z63_thermal_event_gate
    ldr x30, [sp], #16
    ret
.size fx_z63_thermal_event_trace_gate, .-fx_z63_thermal_event_trace_gate
