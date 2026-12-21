/* Adapted from local/astra-log-hud 8eb13a3 (J-X-C-Z, 2026-12-19). */
.text
.global fx_log_lv
fx_log_lv:
    /* Mid-function branch target (link=0): all caller-saved registers and
     * NZCV are live at the stock rejoin, so preserve them across the C call.
     * x19..x29 stay callee-saved; x18 is not assumed preserved by the C ABI. */
    stp x0,x1,[sp,#-176]!
    stp x2,x3,[sp,#16]
    stp x4,x5,[sp,#32]
    stp x6,x7,[sp,#48]
    stp x8,x9,[sp,#64]
    stp x10,x11,[sp,#80]
    stp x12,x13,[sp,#96]
    stp x14,x15,[sp,#112]
    stp x16,x17,[sp,#128]
    stp x18,x30,[sp,#144]
    mrs x16,nzcv
    str x16,[sp,#160]
    bl fx_log_fill
    cbz w0,1f
    mov w3,w0
    add w4,w0,#1
    str x3,[sp,#24]
    str x4,[sp,#32]
1:  ldr x16,[sp,#160]
    msr nzcv,x16
    ldp x18,x30,[sp,#144]
    ldp x16,x17,[sp,#128]
    ldp x14,x15,[sp,#112]
    ldp x12,x13,[sp,#96]
    ldp x10,x11,[sp,#80]
    ldp x8,x9,[sp,#64]
    ldp x6,x7,[sp,#48]
    ldp x4,x5,[sp,#32]
    ldp x2,x3,[sp,#16]
    ldp x0,x1,[sp],#176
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
