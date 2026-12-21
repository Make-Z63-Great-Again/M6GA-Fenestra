#ifndef Z63_A64_EMIT_H
#define Z63_A64_EMIT_H

#include <stdint.h>
#include "z63_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* AArch64 condition codes (4-bit). */
#define Z63_CC_EQ 0u
#define Z63_CC_NE 1u
#define Z63_CC_CS 2u /* HS */
#define Z63_CC_CC 3u /* LO */
#define Z63_CC_HI 8u
#define Z63_CC_LS 9u
#define Z63_CC_GE 10u
#define Z63_CC_LT 11u
#define Z63_CC_GT 12u
#define Z63_CC_LE 13u

#define Z63_A64_RET 0xD65F03C0U
#define Z63_A64_NOP 0xD503201FU

static inline uint32_t a64_movz(uint32_t rd, uint32_t imm16, uint32_t shift, uint32_t sf)
{
    uint32_t hw = (shift >> 4) & 3u;
    uint32_t base = sf ? 0xD2800000U : 0x52800000U;
    return base | (hw << 21) | ((imm16 & 0xFFFFU) << 5) | (rd & 31u);
}

static inline uint32_t a64_movk(uint32_t rd, uint32_t imm16, uint32_t shift, uint32_t sf)
{
    uint32_t hw = (shift >> 4) & 3u;
    uint32_t base = sf ? 0xF2800000U : 0x72800000U;
    return base | (hw << 21) | ((imm16 & 0xFFFFU) << 5) | (rd & 31u);
}

static inline void a64_emit_mov64(uint32_t *out, uint32_t *idx, uint32_t rd, uint64_t val)
{
    out[(*idx)++] = a64_movz(rd, (uint32_t)(val & 0xFFFFULL), 0u, 1u);
    out[(*idx)++] = a64_movk(rd, (uint32_t)((val >> 16) & 0xFFFFULL), 16u, 1u);
    out[(*idx)++] = a64_movk(rd, (uint32_t)((val >> 32) & 0xFFFFULL), 32u, 1u);
    out[(*idx)++] = a64_movk(rd, (uint32_t)((val >> 48) & 0xFFFFULL), 48u, 1u);
}

static inline int32_t a64_branch_imm26(uint64_t from_va, uint64_t to_va, uint32_t op, uint32_t *out_word)
{
    int64_t delta = (int64_t)to_va - (int64_t)from_va;
    int64_t imm = delta >> 2;
    if ((delta & 3LL) != 0LL || imm < -0x2000000LL || imm >= 0x2000000LL)
        return -1;
    *out_word = op | ((uint32_t)imm & 0x03FFFFFFU);
    return 0;
}

static inline uint32_t a64_b(uint64_t from_va, uint64_t to_va)
{
    uint32_t w = Z63_A64_NOP;
    (void)a64_branch_imm26(from_va, to_va, 0x14000000U, &w);
    return w;
}

static inline uint32_t a64_bl(uint64_t from_va, uint64_t to_va)
{
    uint32_t w = Z63_A64_NOP;
    (void)a64_branch_imm26(from_va, to_va, 0x94000000U, &w);
    return w;
}

static inline uint32_t a64_bcond(uint32_t cond, uint64_t from_va, uint64_t to_va)
{
    int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return 0x54000000U | (((uint32_t)imm & 0x7FFFFU) << 5) | (cond & 0xFU);
}

static inline uint32_t a64_cbzw(uint32_t rt, uint64_t from_va, uint64_t to_va)
{
    int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return 0x34000000U | (((uint32_t)imm & 0x7FFFFU) << 5) | (rt & 31u);
}

static inline uint32_t a64_cbnzw(uint32_t rt, uint64_t from_va, uint64_t to_va)
{
    int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return 0x35000000U | (((uint32_t)imm & 0x7FFFFU) << 5) | (rt & 31u);
}

static inline uint32_t a64_cbzx(uint32_t rt, uint64_t from_va, uint64_t to_va)
{
    int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return 0xB4000000U | (((uint32_t)imm & 0x7FFFFU) << 5) | (rt & 31u);
}

/* LDR Xt, label (PC-relative literal, +/-1 MiB). */
static inline uint32_t a64_ldr_lit(uint32_t rt, uint64_t from_va, uint64_t to_va)
{
    int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return 0x58000000U | (((uint32_t)imm & 0x7FFFFU) << 5) | (rt & 31u);
}

static inline uint32_t a64_cbnzx(uint32_t rt, uint64_t from_va, uint64_t to_va)
{
    int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return 0xB5000000U | (((uint32_t)imm & 0x7FFFFU) << 5) | (rt & 31u);
}

static inline uint32_t a64_cmp_imm(uint32_t rn, uint32_t imm12)
{
    return 0x7100001FU | ((imm12 & 0xFFFU) << 10) | ((rn & 31u) << 5);
}

static inline uint32_t a64_cmp_x_imm(uint32_t rn, uint32_t imm12)
{
    return 0xF100001FU | ((imm12 & 0xFFFU) << 10) | ((rn & 31u) << 5);
}

static inline uint32_t a64_cmp_reg(uint32_t rn, uint32_t rm)
{
    return 0x6B00001FU | ((rm & 31u) << 16) | ((rn & 31u) << 5);
}

static inline uint32_t a64_cmp_x_reg(uint32_t rn, uint32_t rm)
{
    return 0xEB00001FU | ((rm & 31u) << 16) | ((rn & 31u) << 5);
}

static inline uint32_t a64_csel(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t cond)
{
    return 0x1A800000U | ((rm & 31u) << 16) | ((cond & 0xFU) << 12) | ((rn & 31u) << 5) | (rd & 31u);
}

/* CSEL Xd, Xn, Xm, cond. The Log template pointers are 64-bit addresses. */
static inline uint32_t a64_csel_x(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t cond)
{
    return 0x9A800000U | ((rm & 31u) << 16) | ((cond & 0xFU) << 12) |
           ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_mov_reg(uint32_t rd, uint32_t rm, uint32_t sf)
{
    uint32_t base = sf ? 0xAA0003E0U : 0x2A0003E0U;
    return base | ((rm & 31u) << 16) | (rd & 31u);
}

static inline uint32_t a64_orr_reg(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t sf)
{
    uint32_t base = sf ? 0xAA000000U : 0x2A000000U;
    return base | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_lsr_imm(uint32_t rd, uint32_t rn, uint32_t shift, uint32_t sf)
{
    if (sf)
        return 0xD340FC00U | ((shift & 63u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
    return 0x53007C00U | ((shift & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_lsl_imm(uint32_t rd, uint32_t rn, uint32_t shift, uint32_t sf)
{
    if (sf) {
        uint32_t s = shift & 63u;
        uint32_t immr = (64u - s) & 63u;
        uint32_t imms = 63u - s;
        return 0xD3400000U | (immr << 16) | (imms << 10) | ((rn & 31u) << 5) | (rd & 31u);
    } else {
        uint32_t s = shift & 31u;
        uint32_t immr = (32u - s) & 31u;
        uint32_t imms = 31u - s;
        return 0x53000000U | (immr << 16) | (imms << 10) | ((rn & 31u) << 5) | (rd & 31u);
    }
}

static inline uint32_t a64_and_w_u16(uint32_t rd, uint32_t rn)
{
    /* AND Wd, Wn, #0xffff (immr=0, imms=15, N=0 -> 0x12003C00) */
    return 0x12003C00U | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_and_w_mask1(uint32_t rd, uint32_t rn)
{
    return 0x12000000U | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_and_w_align16(uint32_t rd, uint32_t rn)
{
    return 0x121C6C00U | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_add_imm(uint32_t rd, uint32_t rn, uint32_t imm12, uint32_t sf)
{
    uint32_t base = sf ? 0x91000000U : 0x11000000U;
    return base | ((imm12 & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_sub_imm(uint32_t rd, uint32_t rn, uint32_t imm12, uint32_t sf)
{
    uint32_t base = sf ? 0xD1000000U : 0x51000000U;
    return base | ((imm12 & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_add_reg(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t sf)
{
    uint32_t base = sf ? 0x8B000000U : 0x0B000000U;
    return base | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_sub_reg(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t sf)
{
    uint32_t base = sf ? 0xCB000000U : 0x4B000000U;
    return base | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_mul(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t sf)
{
    uint32_t base = sf ? 0x9B007C00U : 0x1B007C00U;
    return base | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_udiv(uint32_t rd, uint32_t rn, uint32_t rm, uint32_t sf)
{
    uint32_t base = sf ? 0x9AC00800U : 0x1AC00800U;
    return base | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rd & 31u);
}

static inline uint32_t a64_ldrb(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0x39400000U | ((off & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_strb(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0x39000000U | ((off & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_ldrb_reg(uint32_t rt, uint32_t rn, uint32_t rm)
{
    return 0x38606800U | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_strb_reg(uint32_t rt, uint32_t rn, uint32_t rm)
{
    return 0x38206800U | ((rm & 31u) << 16) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_ldrh(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0x79400000U | (((off >> 1) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_ldrsh_w(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0x79C00000U | (((off >> 1) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_strh(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0x79000000U | (((off >> 1) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_ldr_w(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0xB9400000U | (((off >> 2) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_ldr_x(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0xF9400000U | (((off >> 3) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_str_w(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0xB9000000U | (((off >> 2) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_str_x(uint32_t rt, uint32_t rn, uint32_t off)
{
    return 0xF9000000U | (((off >> 3) & 0xFFFU) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_stp_off(uint32_t rt, uint32_t rt2, uint32_t rn, int32_t off)
{
    uint32_t imm7 = (uint32_t)((off >> 3) & 0x7F);
    return 0xA9000000U | (imm7 << 15) | ((rt2 & 31u) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static inline uint32_t a64_ldp_off(uint32_t rt, uint32_t rt2, uint32_t rn, int32_t off)
{
    uint32_t imm7 = (uint32_t)((off >> 3) & 0x7F);
    return 0xA9400000U | (imm7 << 15) | ((rt2 & 31u) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

typedef struct a64_buf {
    uint32_t *words;
    uint32_t  n;
    uint64_t  base;
} a64_buf_t;

static inline void a64_init_buf(a64_buf_t *b, uint32_t *words, uint64_t base)
{
    b->words = words;
    b->n = 0u;
    b->base = base;
}

static inline uint64_t a64_pc(const a64_buf_t *b)
{
    return b->base + (uint64_t)b->n * 4ULL;
}

static inline uint32_t a64_emit(a64_buf_t *b, uint32_t insn)
{
    uint32_t idx = b->n++;
    b->words[idx] = insn;
    return idx;
}

static inline void a64_buf_mov64(a64_buf_t *b, uint32_t rd, uint64_t val)
{
    a64_emit(b, a64_movz(rd, (uint32_t)(val & 0xFFFFULL), 0u, 1u));
    a64_emit(b, a64_movk(rd, (uint32_t)((val >> 16) & 0xFFFFULL), 16u, 1u));
    a64_emit(b, a64_movk(b->words ? rd : rd, (uint32_t)((val >> 32) & 0xFFFFULL), 32u, 1u));
    a64_emit(b, a64_movk(rd, (uint32_t)((val >> 48) & 0xFFFFULL), 48u, 1u));
}

static inline void a64_emit_b(a64_buf_t *b, uint64_t target)
{
    uint64_t pc = a64_pc(b);
    a64_emit(b, a64_b(pc, target));
}

static inline void a64_emit_bl(a64_buf_t *b, uint64_t target)
{
    uint64_t pc = a64_pc(b);
    a64_emit(b, a64_bl(pc, target));
}

static inline void a64_emit_bcond(a64_buf_t *b, uint32_t cond, uint64_t target)
{
    uint64_t pc = a64_pc(b);
    a64_emit(b, a64_bcond(cond, pc, target));
}

static inline void a64_emit_cbnzw(a64_buf_t *b, uint32_t rt, uint64_t target)
{
    uint64_t pc = a64_pc(b);
    a64_emit(b, a64_cbnzw(rt, pc, target));
}

static inline void a64_patch_b_here(a64_buf_t *b, uint32_t slot)
{
    uint64_t from = b->base + (uint64_t)slot * 4ULL;
    b->words[slot] = a64_b(from, a64_pc(b));
}

static inline void a64_patch_bcond_here(a64_buf_t *b, uint32_t slot, uint32_t cond)
{
    uint64_t from = b->base + (uint64_t)slot * 4ULL;
    b->words[slot] = a64_bcond(cond, from, a64_pc(b));
}

static inline void a64_patch_cbzx_here(a64_buf_t *b, uint32_t slot, uint32_t rt)
{
    uint64_t from = b->base + (uint64_t)slot * 4ULL;
    b->words[slot] = a64_cbzx(rt, from, a64_pc(b));
}

static inline void a64_patch_cbzw_here(a64_buf_t *b, uint32_t slot, uint32_t rt)
{
    uint64_t from = b->base + (uint64_t)slot * 4ULL;
    b->words[slot] = a64_cbzw(rt, from, a64_pc(b));
}

static inline void a64_patch_cbnzw_here(a64_buf_t *b, uint32_t slot, uint32_t rt)
{
    uint64_t from = b->base + (uint64_t)slot * 4ULL;
    b->words[slot] = a64_cbnzw(rt, from, a64_pc(b));
}

static inline void a64_patch_cbnzx_here(a64_buf_t *b, uint32_t slot, uint32_t rt)
{
    uint64_t from = b->base + (uint64_t)slot * 4ULL;
    b->words[slot] = a64_cbnzx(rt, from, a64_pc(b));
}

static inline void a64_flush_buf(const a64_buf_t *b, uint8_t *dst, uint32_t offset)
{
    uint32_t i;
    for (i = 0u; i < b->n; i++) {
        uint32_t insn = b->words[i];
        dst[offset + i * 4u + 0u] = (uint8_t)(insn & 0xFFu);
        dst[offset + i * 4u + 1u] = (uint8_t)((insn >> 8) & 0xFFu);
        dst[offset + i * 4u + 2u] = (uint8_t)((insn >> 16) & 0xFFu);
        dst[offset + i * 4u + 3u] = (uint8_t)((insn >> 24) & 0xFFu);
    }
}

typedef struct z63_a64_word_slot {
    uint64_t va;
    uint32_t stock;
    uint32_t target;
} z63_a64_word_slot_t;

/*
 * Check a table of 32-bit firmware instruction/word slots:
 * Returns:
 *   0 if every slot matches `stock`
 *   1 if every slot matches `target`
 *   2 if mixed (`stock` or `target` on every slot, neither all-stock nor all-target)
 *  -1 if any slot contains an unexpected foreign word
 */
static inline int z63_a64_inspect_slots(const z63_mem_io_t *io,
                                        const z63_a64_word_slot_t *slots,
                                        uint32_t count)
{
    uint32_t all_stock = 1u;
    uint32_t all_target = 1u;
    uint32_t i;

    if (!io || !io->read32 || !slots || count == 0u)
        return -1;

    for (i = 0u; i < count; i++) {
        uint32_t cur = io->read32(io->ctx, slots[i].va);
        if (cur != slots[i].stock && cur != slots[i].target)
            return -1;
        if (cur != slots[i].stock)
            all_stock = 0u;
        if (cur != slots[i].target)
            all_target = 0u;
    }

    if (all_target)
        return 1;
    if (all_stock)
        return 0;
    return 2;
}

static inline int z63_a64_write_slots(const z63_mem_io_t *io,
                                      const z63_a64_word_slot_t *slots,
                                      uint32_t count,
                                      int to_target)
{
    uint32_t i;
    if (!io || !io->read32 || !io->patch32 || !slots)
        return -1;
    for (i = 0u; i < count; i++) {
        uint32_t want = to_target ? slots[i].target : slots[i].stock;
        if (io->read32(io->ctx, slots[i].va) != want) {
            int32_t rc = io->patch32(io->ctx, slots[i].va, want);
            if (rc != 0)
                return (int)rc;
            if (io->read32(io->ctx, slots[i].va) != want)
                return -1;
        }
    }
    return 0;
}

static inline int z63_a64_read_bytes(const z63_mem_io_t *io,
                                     uint64_t va,
                                     uint8_t *dst,
                                     uint32_t len)
{
    uint32_t off = 0u;
    if (!io || !io->read32 || !dst)
        return -1;
    while (off < len) {
        uint64_t aligned = (va + off) & ~3ULL;
        uint32_t w = io->read32(io->ctx, aligned);
        uint32_t shift = (uint32_t)((va + off) & 3ULL) * 8u;
        dst[off] = (uint8_t)((w >> shift) & 0xFFu);
        off++;
    }
    return 0;
}

static inline int z63_a64_range_matches_zero_or_bytes(const z63_mem_io_t *io,
                                                      uint64_t cave_va,
                                                      const uint8_t *expected,
                                                      uint32_t total_len,
                                                      int *out_all_zero,
                                                      int *out_all_expected)
{
    uint32_t all_z = 1u;
    uint32_t all_e = 1u;
    uint32_t off;

    if (!io || !io->read32 || !expected || (total_len & 3u) != 0u)
        return -1;

    for (off = 0u; off < total_len; off += 4u) {
        uint32_t cur = io->read32(io->ctx, cave_va + off);
        uint32_t exp = (uint32_t)expected[off + 0u] |
                       ((uint32_t)expected[off + 1u] << 8) |
                       ((uint32_t)expected[off + 2u] << 16) |
                       ((uint32_t)expected[off + 3u] << 24);
        if (cur != 0u)
            all_z = 0u;
        if (cur != exp)
            all_e = 0u;
        if (!all_z && !all_e)
            break;
    }

    if (out_all_zero)
        *out_all_zero = (int)all_z;
    if (out_all_expected)
        *out_all_expected = (int)all_e;
    return 0;
}

static inline int z63_a64_zero_range(const z63_mem_io_t *io,
                                     uint64_t cave_va,
                                     uint32_t total_len)
{
    uint32_t zeros[16];
    uint32_t off = 0u;
    if (!io || !io->patch_block || (total_len & 3u) != 0u)
        return -1;
    for (off = 0u; off < 16u; off++)
        zeros[off] = 0u;
    off = 0u;
    while (off < total_len) {
        uint32_t chunk = total_len - off;
        if (chunk > (uint32_t)sizeof(zeros))
            chunk = (uint32_t)sizeof(zeros);
        int32_t rc = io->patch_block(io->ctx, cave_va + off, zeros, chunk);
        if (rc != 0)
            return (int)rc;
        off += chunk;
    }
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* Z63_A64_EMIT_H */
