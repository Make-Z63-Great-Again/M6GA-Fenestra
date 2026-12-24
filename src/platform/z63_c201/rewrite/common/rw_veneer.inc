// Entry stubs for a patched instruction that is NOT a call (GNU as, AArch64).
// The route replaces the instruction with a plain B to the stub ("link": false).
// All general registers, sp and NZCV are preserved unless the C code edits RwRegs.
// SIMD registers are not saved: C reached from here must be built with
// -mgeneral-regs-only and must not call stock functions, which may use SIMD.
// If the C code does call a stock function, use RW_PROBE_CALLS instead: it also
// saves q0..q31, FPSR and FPCR (another 528 bytes of stack). Uses 272 bytes of the interrupted task's stack.
// x16/x17 are not used by the stub itself; the branch back must be in B range
// (+-128 MiB), otherwise the linker inserts a veneer that destroys x16/x17.

    .arch   armv8-a

.macro RW_ENTER
    sub     sp, sp, #272
    stp     x0, x1, [sp, #0]
    stp     x2, x3, [sp, #16]
    stp     x4, x5, [sp, #32]
    stp     x6, x7, [sp, #48]
    stp     x8, x9, [sp, #64]
    stp     x10, x11, [sp, #80]
    stp     x12, x13, [sp, #96]
    stp     x14, x15, [sp, #112]
    stp     x16, x17, [sp, #128]
    stp     x18, x19, [sp, #144]
    stp     x20, x21, [sp, #160]
    stp     x22, x23, [sp, #176]
    stp     x24, x25, [sp, #192]
    stp     x26, x27, [sp, #208]
    stp     x28, x29, [sp, #224]
    add     x1, sp, #272
    mrs     x2, nzcv
    stp     x30, x1, [sp, #240]
    stp     x2, xzr, [sp, #256]
.endm

.macro RW_LEAVE
    ldr     x2, [sp, #256]
    msr     nzcv, x2
    ldr     x30, [sp, #240]
    ldp     x28, x29, [sp, #224]
    ldp     x26, x27, [sp, #208]
    ldp     x24, x25, [sp, #192]
    ldp     x22, x23, [sp, #176]
    ldp     x20, x21, [sp, #160]
    ldp     x18, x19, [sp, #144]
    ldp     x16, x17, [sp, #128]
    ldp     x14, x15, [sp, #112]
    ldp     x12, x13, [sp, #96]
    ldp     x10, x11, [sp, #80]
    ldp     x8, x9, [sp, #64]
    ldp     x6, x7, [sp, #48]
    ldp     x4, x5, [sp, #32]
    ldp     x2, x3, [sp, #16]
    ldp     x0, x1, [sp, #0]
    add     sp, sp, #272
.endm

.macro RW_QALL op
    \op     q0, q1, [sp, #0]
    \op     q2, q3, [sp, #32]
    \op     q4, q5, [sp, #64]
    \op     q6, q7, [sp, #96]
    \op     q8, q9, [sp, #128]
    \op     q10, q11, [sp, #160]
    \op     q12, q13, [sp, #192]
    \op     q14, q15, [sp, #224]
    \op     q16, q17, [sp, #256]
    \op     q18, q19, [sp, #288]
    \op     q20, q21, [sp, #320]
    \op     q22, q23, [sp, #352]
    \op     q24, q25, [sp, #384]
    \op     q26, q27, [sp, #416]
    \op     q28, q29, [sp, #448]
    \op     q30, q31, [sp, #480]
.endm

// RW_PROBE stub, c_function, resume_symbol, "displaced instruction"
// void c_function(RwRegs *). The displaced instruction runs after it, with the
// (possibly edited) registers. It must not be PC-relative.
.macro RW_PROBE stub, handler, resume, displaced:vararg
    .text
    .balign 4
    .globl  \stub
    .type   \stub, %function
\stub:
    RW_ENTER
    mov     x0, sp
    bl      \handler
    RW_LEAVE
    \displaced
    b       \resume
    .size   \stub, . - \stub
.endm

// Same as RW_PROBE, for handlers that call stock functions.
.macro RW_PROBE_CALLS stub, handler, resume, displaced:vararg
    .text
    .balign 4
    .globl  \stub
    .type   \stub, %function
\stub:
    RW_ENTER
    sub     sp, sp, #528
    RW_QALL stp
    mrs     x2, fpsr
    mrs     x3, fpcr
    str     x2, [sp, #512]
    str     x3, [sp, #520]
    add     x0, sp, #528
    bl      \handler
    ldr     x2, [sp, #512]
    ldr     x3, [sp, #520]
    msr     fpsr, x2
    msr     fpcr, x3
    RW_QALL ldp
    add     sp, sp, #528
    RW_LEAVE
    \displaced
    b       \resume
    .size   \stub, . - \stub
.endm
