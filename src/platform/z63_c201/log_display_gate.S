/* Adapted from local/astra-log-hud 8eb13a3 (J-X-C-Z, 2026-12-19). */
.text
.global fx_log_lv
fx_log_lv:
    stp x0,x30,[sp,#-64]!
    stp x3,x4,[sp,#16]
    stp x5,x6,[sp,#32]
    str x7,[sp,#48]
    bl fx_log_fill
    ldp x3,x4,[sp,#16]
    cbz w0,1f
    mov w3,w0
    add w4,w0,#1
1:  ldr x7,[sp,#48]
    ldp x5,x6,[sp,#32]
    ldp x0,x30,[sp],#64
    b fx_log_stock_lv

/* F1 passes the PNG descriptor in x0, F2 in x2. Both keep the object in x19. */
.macro value_gate n
.global fx_log_value\n
fx_log_value\n:
    stp x0,x30,[sp,#-80]!
    stp x1,x2,[sp,#16]
    stp x3,x4,[sp,#32]
    stp x5,x6,[sp,#48]
    stp x7,x8,[sp,#64]
.if \n == 1
    mov w1,w21
    mov x2,x0
.else
    ldr w1,[x21,#4]
.endif
    mov x0,x19
    bl fx_log_value
    ldp x7,x8,[sp,#64]
    ldp x5,x6,[sp,#48]
    ldp x3,x4,[sp,#32]
    ldp x1,x2,[sp,#16]
    ldp x0,x30,[sp],#80
    b fx_log_stock_value\n
.endm
value_gate 1
value_gate 2
