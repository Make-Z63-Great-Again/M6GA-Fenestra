/*
 * Tiny AArch64 interpreter for the slot-10 (M1 colour probe) trampoline
 * equivalence check. It decodes only the instruction classes on the two
 * compared paths (stock 0x4111D12C..0x4111D200 and the cave +0x540..+0x568).
 * Anything else aborts, so a silent misdecode is impossible. The compared
 * window is straight-line integer code with one forward cbz.
 */
#ifndef Z63_TESTS_SLOT10_INTERP_H
#define Z63_TESTS_SLOT10_INTERP_H

#include <assert.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint64_t x[31];   /* x0..x30; register number 31 reads as SP or zero */
    uint64_t sp;
    uint64_t pc;
    uint32_t nzcv;
    uint32_t flags_writes; /* instructions executed that update NZCV */
} z63_slot10_cpu_t;

typedef struct {
    uint64_t base;
    uint32_t size;
    uint8_t *bytes;
} z63_slot10_map_t;

typedef struct {
    z63_slot10_map_t map[5];
    z63_slot10_cpu_t cpu;
} z63_slot10_vm_t;

static uint8_t *z63_slot10_ptr(z63_slot10_vm_t *vm, uint64_t va, uint32_t len)
{
    for (uint32_t i = 0u; i < 5u; i++) {
        const z63_slot10_map_t *m = &vm->map[i];
        if (m->bytes && va >= m->base && va + len <= m->base + m->size)
            return m->bytes + (va - m->base);
    }
    assert(0 && "slot10: unmapped access");
    return NULL;
}

static uint64_t z63_slot10_load(z63_slot10_vm_t *vm, uint64_t va, uint32_t len)
{
    const uint8_t *p = z63_slot10_ptr(vm, va, len);
    uint64_t v = 0u;
    for (uint32_t i = 0u; i < len; i++) v |= (uint64_t)p[i] << (8u * i);
    return v;
}

static void z63_slot10_store(z63_slot10_vm_t *vm, uint64_t va, uint64_t v,
                             uint32_t len)
{
    uint8_t *p = z63_slot10_ptr(vm, va, len);
    for (uint32_t i = 0u; i < len; i++) p[i] = (uint8_t)(v >> (8u * i));
}

static int64_t z63_slot10_simm(uint32_t bits, uint32_t width)
{
    const uint32_t shift = 64u - width;
    return (int64_t)((uint64_t)bits << shift) >> shift;
}

/* Register read; number 31 is SP for loads/stores and zero otherwise. */
static uint64_t z63_slot10_reg(const z63_slot10_cpu_t *c, uint32_t n, int sp31)
{
    if (n == 31u) return sp31 ? c->sp : 0u;
    return c->x[n];
}

/* Runs until pc == stop. Returns the number of executed instructions. */
static uint32_t z63_slot10_run(z63_slot10_vm_t *vm, uint64_t stop,
                               uint32_t max_steps)
{
    z63_slot10_cpu_t *c = &vm->cpu;
    uint32_t steps = 0u;
    while (c->pc != stop) {
        assert(steps < max_steps && "slot10: step budget exhausted");
        steps++;
        const uint32_t w = (uint32_t)z63_slot10_load(vm, c->pc, 4u);
        uint64_t next = c->pc + 4u;
        const uint32_t rd = w & 31u;
        const uint32_t rn = (w >> 5) & 31u;
        const uint32_t rm = (w >> 16) & 31u;
        const uint32_t ra = (w >> 10) & 31u;
        const uint32_t imm12 = (w >> 10) & 0xFFFu;
        const uint32_t hw = (w >> 21) & 3u;
        const uint64_t imm16 = (uint64_t)((w >> 5) & 0xFFFFu);

        if ((w & 0xFF800000u) == 0xF2800000u) {                    /* movk 64 */
            c->x[rd] = (c->x[rd] & ~(0xFFFFull << (16u * hw))) | (imm16 << (16u * hw));
        } else if ((w & 0xFF800000u) == 0xD2800000u) {             /* movz 64 */
            c->x[rd] = imm16 << (16u * hw);
        } else if ((w & 0x7F800000u) == 0x52800000u) {             /* movz 32 */
            c->x[rd] = imm16 << (16u * hw);
        } else if ((w & 0xFF000000u) == 0x58000000u) {             /* ldr x literal */
            c->x[rd] = z63_slot10_load(vm, (uint64_t)((int64_t)c->pc +
                               z63_slot10_simm((w >> 5) & 0x7FFFFu, 19u) * 4), 8u);
        } else if ((w & 0xFFC00000u) == 0xB9400000u) {             /* ldr w */
            c->x[rd] = z63_slot10_load(vm, z63_slot10_reg(c, rn, 1) + imm12 * 4u, 4u);
        } else if ((w & 0xFFC00000u) == 0xB9000000u) {             /* str w */
            z63_slot10_store(vm, z63_slot10_reg(c, rn, 1) + imm12 * 4u, c->x[rd], 4u);
        } else if ((w & 0xFFC00000u) == 0xF9000000u) {             /* str x */
            z63_slot10_store(vm, z63_slot10_reg(c, rn, 1) + imm12 * 8u, c->x[rd], 8u);
        } else if ((w & 0xFFC00000u) == 0x79C00000u) {             /* ldrsh w */
            c->x[rd] = (uint64_t)(uint32_t)(int32_t)(int16_t)(uint16_t)
                       z63_slot10_load(vm, z63_slot10_reg(c, rn, 1) + imm12 * 2u, 2u);
        } else if ((w & 0xFF800000u) == 0x11000000u) {             /* add w, #imm */
            c->x[rd] = (uint64_t)((uint32_t)z63_slot10_reg(c, rn, 0) + imm12);
        } else if ((w & 0xFF800000u) == 0x71000000u) {             /* cmp w, #imm (subs) */
            const uint32_t lhs = (uint32_t)z63_slot10_reg(c, rn, 0);
            const uint32_t res = lhs - imm12;
            c->x[rd] = (uint64_t)res;
            const uint32_t n = res >> 31;
            const uint32_t z = (uint32_t)(res == 0u);
            const uint32_t cc = (uint32_t)((uint64_t)lhs >= (uint64_t)imm12);
            const uint32_t v = (((lhs ^ imm12) & (lhs ^ res)) >> 31) & 1u;
            c->nzcv = (n << 31) | (z << 30) | (cc << 29) | (v << 28);
            c->flags_writes++;
        } else if ((w & 0xFC000000u) == 0x14000000u) {             /* b */
            next = (uint64_t)((int64_t)c->pc + z63_slot10_simm(w & 0x03FFFFFFu, 26u) * 4);
        } else if ((w & 0x7E000000u) == 0x34000000u) {             /* cbz/cbnz 32 */
            const int branch_when_nonzero = (int)((w >> 24) & 1u);
            const int is_zero = (uint32_t)z63_slot10_reg(c, rd, 0) == 0u;
            if (is_zero != branch_when_nonzero)
                next = (uint64_t)((int64_t)c->pc +
                                  z63_slot10_simm((w >> 5) & 0x7FFFFu, 19u) * 4);
        } else if ((w & 0xFFE08000u) == 0x9BA00000u) {             /* umaddl */
            c->x[rd] = (uint64_t)(uint32_t)c->x[rn] * (uint64_t)(uint32_t)c->x[rm] + c->x[ra];
        } else if ((w & 0xFFE0FC00u) == 0x9B007C00u) {             /* mul 64 */
            c->x[rd] = c->x[rn] * c->x[rm];
        } else if ((w & 0xFFE08000u) == 0x9B000000u) {             /* madd 64 */
            c->x[rd] = c->x[rn] * c->x[rm] + z63_slot10_reg(c, ra, 0);
        } else if ((w & 0x7FE0FC00u) == 0x1B007C00u) {             /* mul 32 */
            c->x[rd] = (uint32_t)(c->x[rn] * c->x[rm]);
        } else if ((w & 0x7FE08000u) == 0x1B000000u) {             /* madd 32 */
            c->x[rd] = (uint32_t)(c->x[rn] * c->x[rm] + z63_slot10_reg(c, ra, 0));
        } else if ((w & 0xFFE0FC00u) == 0x13003C00u) {             /* sxth w */
            c->x[rd] = (uint64_t)(uint32_t)(int32_t)(int16_t)(uint16_t)c->x[rn];
        } else if ((w & 0xFFE0FC00u) == 0x93407C00u) {             /* sxtw */
            c->x[rd] = (uint64_t)(uint32_t)(int32_t)(uint32_t)c->x[rn];
        } else if ((w & 0x7FA0FC00u) == 0x0AA07C00u) {             /* bic w, wm, asr #31 */
            c->x[rd] = (uint32_t)c->x[rn] & (((uint32_t)c->x[rm] >> 31) ? 0x7FFFFFFFu : 0xFFFFFFFFu);
        } else {
            assert(0 && "slot10: unsupported instruction");
        }
        c->pc = next;
    }
    return steps;
}

#endif