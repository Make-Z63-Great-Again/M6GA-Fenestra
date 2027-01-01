/* Observation-only gates: pass stock arguments and return values through unchanged.
 * With zero event subscribers every gate jumps straight to the stock target. */
#include "addrs.h"
.text

.macro GATE_ENTRY name
.p2align 2
.global \name
.type \name, %function
\name:
.endm

/* Save x0..x7 and x30 in a 96-byte frame so the C observer cannot disturb any caller argument. */
.macro OBSERVE_PROLOGUE
    sub sp, sp, #0x70
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    str x30, [sp, #0x40]
.endm

.macro OBSERVE_EPILOGUE
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldr x30, [sp, #0x40]
    add sp, sp, #0x70
.endm

/* Common file-open/create wrapper: args x0=path, w1=flags/mode; stock returns handle or error. */
.macro FILE_OPEN_GATE name, target, is_create
GATE_ENTRY \name
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    OBSERVE_PROLOGUE
    ldr x16, 8f
    blr x16
    str w0, [sp, #0x50]
    ldr x0, [sp]
    ldr w1, [sp, #0x50]
    ldr w2, [sp, #8]
    mov w3, #\is_create
    bl fx_z63_obs_file_open
    ldr w0, [sp, #0x50]
    OBSERVE_EPILOGUE
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad \target
.size \name, .-\name
.endm

FILE_OPEN_GATE fx_z63_ev_file_open_gate, EV_OPEN_TARGET, 0
FILE_OPEN_GATE fx_z63_ev_file_create_gate, EV_CREATE_TARGET, 1

/* close wrapper: w0=handle, stock w0=rc (0 = success). */
GATE_ENTRY fx_z63_ev_file_close_gate
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    OBSERVE_PROLOGUE
    ldr x16, 8f
    blr x16
    str w0, [sp, #0x50]
    ldr w0, [sp]
    ldr w1, [sp, #0x50]
    bl fx_z63_obs_file_close
    ldr w0, [sp, #0x50]
    OBSERVE_EPILOGUE
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_CLOSE_TARGET
.size fx_z63_ev_file_close_gate, .-fx_z63_ev_file_close_gate

/* write_local wrapper: w0=handle, w2=req_len, x3=&written; stock rc bit31 = error. */
GATE_ENTRY fx_z63_ev_file_write_gate
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    OBSERVE_PROLOGUE
    ldr x16, 8f
    blr x16
    str w0, [sp, #0x50]
    ldr w0, [sp]
    ldr w1, [sp, #0x50]
    ldr w2, [sp, #0x10]
    ldr x3, [sp, #0x18]
    bl fx_z63_obs_file_write
    ldr w0, [sp, #0x50]
    OBSERVE_EPILOGUE
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_WRITE_TARGET
.size fx_z63_ev_file_write_gate, .-fx_z63_ev_file_write_gate

/* Shutter key level (link=False at str w8, [x9]): store the level, notify on change, resume. */
GATE_ENTRY fx_z63_ev_shutter_gate
    str w8, [x9]
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    sub sp, sp, #0x110
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    str x18, [sp, #0x90]
    str x30, [sp, #0x98]
    mrs x16, nzcv
    str x16, [sp, #0xa0]
    mov w0, w8
    bl fx_z63_obs_shutter
    ldr x16, [sp, #0xa0]
    msr nzcv, x16
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldr x18, [sp, #0x90]
    ldr x30, [sp, #0x98]
    ldp x16, x17, [sp, #0x80]
    add sp, sp, #0x110
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_SHUTTER_RESUME
.size fx_z63_ev_shutter_gate, .-fx_z63_ev_shutter_gate

/* Remote/service photo request (link=True on BL 0x40f8e66c): x0=req, stock w0=rc. */
GATE_ENTRY fx_z63_ev_photo_req_gate
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    OBSERVE_PROLOGUE
    ldr x16, 8f
    blr x16
    str w0, [sp, #0x50]
    ldr x0, [sp]
    ldr w1, [sp, #0x50]
    bl fx_z63_obs_photo_req
    ldr w0, [sp, #0x50]
    OBSERVE_EPILOGUE
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_REQ_TARGET
.size fx_z63_ev_photo_req_gate, .-fx_z63_ev_photo_req_gate

/* Precapture request (link=True on BL 0x40f65f34): x0=params, stock w0=rc (0=accepted). */
GATE_ENTRY fx_z63_ev_precap_gate
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    OBSERVE_PROLOGUE
    ldr x16, 8f
    blr x16
    str w0, [sp, #0x50]
    ldr x0, [sp]
    ldr w1, [sp, #0x50]
    bl fx_z63_obs_precap
    ldr w0, [sp, #0x50]
    OBSERVE_EPILOGUE
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_PRECAP_TARGET
.size fx_z63_ev_precap_gate, .-fx_z63_ev_precap_gate

/* DSID commit wrapper (link=True on BL 0x410df484): x0=keys, x1=values, w2=count.
 * Observe only when stock commit returns w0 != 0 (success). */
.macro DSID_COMMIT_GATE name
GATE_ENTRY \name
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    OBSERVE_PROLOGUE
    ldr x16, 8f
    blr x16
    str w0, [sp, #0x50]
    cbz w0, 1f
    ldr x0, [sp, #0x00]
    ldr x1, [sp, #0x08]
    ldr w2, [sp, #0x10]
    bl fx_z63_obs_dsid_commit
1:  ldr w0, [sp, #0x50]
    OBSERVE_EPILOGUE
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_DS_COMMIT_TARGET
.size \name, .-\name
.endm

DSID_COMMIT_GATE fx_z63_ev_dsid_commit0_gate
DSID_COMMIT_GATE fx_z63_ev_dsid_commit1_gate
DSID_COMMIT_GATE fx_z63_ev_dsid_commit2_gate
DSID_COMMIT_GATE fx_z63_ev_dsid_commit3_gate

/* OSD enable / disable calls: observe the stock OSD ready flag after stock returns. */
.macro OSD_GATE name, target
GATE_ENTRY \name
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    sub sp, sp, #0x20
    stp x30, xzr, [sp, #0x10]
    ldr x16, 8f
    blr x16
    bl fx_z63_obs_osd
    ldp x30, xzr, [sp, #0x10]
    add sp, sp, #0x20
    ret
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad \target
.size \name, .-\name
.endm

OSD_GATE fx_z63_ev_osd_on_gate, EV_OSD_ON_TARGET
OSD_GATE fx_z63_ev_osd_off_gate, EV_OSD_OFF_TARGET

/* Touch gesture forwarder entry at 0x40d2c71c (link=False, cbnz w0, 0x40d2c7b4).
 * w0=mode (0 = dispatch), x1=64-byte gesture event. For w0!=0 stock returns 0 immediately. */
.macro ENTRY_SAVE_ALL
    sub sp, sp, #0xc0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    stp x8, x9, [sp, #0x40]
    stp x10, x11, [sp, #0x50]
    stp x12, x13, [sp, #0x60]
    stp x14, x15, [sp, #0x70]
    stp x16, x17, [sp, #0x80]
    str x30, [sp, #0x90]
    mrs x16, nzcv
    str x16, [sp, #0x98]
.endm

.macro ENTRY_RESTORE_ALL
    ldr x16, [sp, #0x98]
    msr nzcv, x16
    ldp x0, x1, [sp, #0x00]
    ldp x2, x3, [sp, #0x10]
    ldp x4, x5, [sp, #0x20]
    ldp x6, x7, [sp, #0x30]
    ldp x8, x9, [sp, #0x40]
    ldp x10, x11, [sp, #0x50]
    ldp x12, x13, [sp, #0x60]
    ldp x14, x15, [sp, #0x70]
    ldr x30, [sp, #0x90]
    ldp x16, x17, [sp, #0x80]
    add sp, sp, #0xc0
.endm

GATE_ENTRY fx_z63_ev_touch_gate
    cbz w0, 1f
    mov w0, wzr
    ret
1:  adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    ENTRY_SAVE_ALL
    bl fx_z63_obs_gesture
    ENTRY_RESTORE_ALL
    mov w0, wzr
9:  ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_TOUCH_RESUME
.size fx_z63_ev_touch_gate, .-fx_z63_ev_touch_gate

/* Lens command dispatcher entry at 0x40f8d514 (link=False, str x30, [sp, #-0x20]!).
 * w0=op (0..0x16), x1=payload. */
GATE_ENTRY fx_z63_ev_lens_op_gate
    adrp x16, fx_z63_event_users
    add x16, x16, :lo12:fx_z63_event_users
    ldr w16, [x16]
    cbz w16, 9f
    ENTRY_SAVE_ALL
    bl fx_z63_obs_lens_op
    ENTRY_RESTORE_ALL
9:  str x30, [sp, #-0x20]!
    ldr x16, 8f
    br x16
    .balign 8
8:  .quad EV_LENS_RESUME
.size fx_z63_ev_lens_op_gate, .-fx_z63_ev_lens_op_gate
