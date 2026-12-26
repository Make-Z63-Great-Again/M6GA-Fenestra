/* camera.video.r3d_ne v1 AArch64 cave encoder and low-level slot helpers. */
#include "r3d_ne_internal.h"

#define R3D_CC_EQ 0u
#define R3D_CC_NE 1u
#define R3D_CC_HI 8u
#define R3D_A64_RET UINT32_C(0xD65F03C0)
#define R3D_A64_NOP UINT32_C(0xD503201F)

typedef struct {
    uint32_t *words;
    uint32_t n;
    uint64_t base;
} R3dBuf;

static uint32_t a64_movz(uint32_t rd, uint32_t imm16, uint32_t shift, uint32_t sf)
{
    const uint32_t hw = (shift >> 4) & 3u;
    const uint32_t base = sf ? UINT32_C(0xD2800000) : UINT32_C(0x52800000);
    return base | (hw << 21) | ((imm16 & 0xFFFFu) << 5) | (rd & 31u);
}

static uint32_t a64_movk(uint32_t rd, uint32_t imm16, uint32_t shift, uint32_t sf)
{
    const uint32_t hw = (shift >> 4) & 3u;
    const uint32_t base = sf ? UINT32_C(0xF2800000) : UINT32_C(0x72800000);
    return base | (hw << 21) | ((imm16 & 0xFFFFu) << 5) | (rd & 31u);
}

static uint32_t a64_b(uint64_t from_va, uint64_t to_va)
{
    const int64_t delta = (int64_t)to_va - (int64_t)from_va;
    const int64_t imm = delta >> 2;
    if ((delta & 3) != 0 || imm < -0x2000000 || imm >= 0x2000000)
        return R3D_A64_NOP;
    return UINT32_C(0x14000000) | ((uint32_t)imm & UINT32_C(0x03FFFFFF));
}

static uint32_t a64_bcond(uint32_t cond, uint64_t from_va, uint64_t to_va)
{
    const int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return UINT32_C(0x54000000) | (((uint32_t)imm & UINT32_C(0x7FFFF)) << 5) | (cond & 0xFu);
}

static uint32_t a64_cbzw(uint32_t rt, uint64_t from_va, uint64_t to_va)
{
    const int64_t imm = ((int64_t)to_va - (int64_t)from_va) >> 2;
    return UINT32_C(0x34000000) | (((uint32_t)imm & UINT32_C(0x7FFFF)) << 5) | (rt & 31u);
}

static uint32_t a64_cmp_imm(uint32_t rn, uint32_t imm12)
{
    return UINT32_C(0x7100001F) | ((imm12 & 0xFFFu) << 10) | ((rn & 31u) << 5);
}

static uint32_t a64_cmp_reg(uint32_t rn, uint32_t rm)
{
    return UINT32_C(0x6B00001F) | ((rm & 31u) << 16) | ((rn & 31u) << 5);
}

static uint32_t a64_ldr_w(uint32_t rt, uint32_t rn, uint32_t off)
{
    return UINT32_C(0xB9400000) | (((off >> 2) & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static uint32_t a64_ldr_x(uint32_t rt, uint32_t rn, uint32_t off)
{
    return UINT32_C(0xF9400000) | (((off >> 3) & 0xFFFu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}

static void r3d_buf_init(R3dBuf *b, uint32_t *words, uint64_t base)
{
    b->words = words;
    b->n = 0u;
    b->base = base;
}

static uint64_t r3d_buf_pc(const R3dBuf *b)
{
    return b->base + (uint64_t)b->n * 4u;
}

static uint32_t r3d_emit(R3dBuf *b, uint32_t insn)
{
    const uint32_t idx = b->n++;
    b->words[idx] = insn;
    return idx;
}

static void r3d_emit_b(R3dBuf *b, uint64_t to_va)
{
    (void)r3d_emit(b, a64_b(r3d_buf_pc(b), to_va));
}

static void r3d_emit_mov64(R3dBuf *b, uint32_t rd, uint64_t val)
{
    (void)r3d_emit(b, a64_movz(rd, (uint32_t)(val & 0xFFFFu), 0u, 1u));
    (void)r3d_emit(b, a64_movk(rd, (uint32_t)((val >> 16) & 0xFFFFu), 16u, 1u));
    (void)r3d_emit(b, a64_movk(rd, (uint32_t)((val >> 32) & 0xFFFFu), 32u, 1u));
    (void)r3d_emit(b, a64_movk(rd, (uint32_t)((val >> 48) & 0xFFFFu), 48u, 1u));
}

static void r3d_patch_bcond_here(R3dBuf *b, uint32_t idx, uint32_t cond)
{
    const uint64_t from_va = b->base + (uint64_t)idx * 4u;
    b->words[idx] = a64_bcond(cond, from_va, r3d_buf_pc(b));
}

static void r3d_patch_cbzw_here(R3dBuf *b, uint32_t idx, uint32_t rt)
{
    const uint64_t from_va = b->base + (uint64_t)idx * 4u;
    b->words[idx] = a64_cbzw(rt, from_va, r3d_buf_pc(b));
}

static void wr32_le(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void wr64_le(uint8_t *dst, uint64_t v)
{
    wr32_le(dst, (uint32_t)(v & 0xffffffffu));
    wr32_le(dst + 4u, (uint32_t)((v >> 32) & 0xffffffffu));
}

static void r3d_flush_buf(const R3dBuf *b, uint8_t *dst, uint32_t offset)
{
    for (uint32_t i = 0u; i < b->n; ++i)
        wr32_le(dst + offset + i * 4u, b->words[i]);
}

static int read_bytes(const FxZ63R3dMemIo *io, uint64_t va, uint8_t *dst, uint32_t len)
{
    if (!io || !io->read32 || !dst)
        return -1;
    for (uint32_t off = 0u; off < len; ++off) {
        const uint64_t cur = va + off;
        const uint32_t w = io->read32(io->ctx, cur & ~UINT64_C(3));
        dst[off] = (uint8_t)(w >> ((uint32_t)(cur & UINT64_C(3)) * 8u));
    }
    return 0;
}

int fxi_r3d_inspect_slots(const FxZ63R3dMemIo *io, const R3dWordSlot *slots, uint32_t count)
{
    uint32_t all_stock = 1u;
    uint32_t all_target = 1u;
    if (!io || !io->read32 || !slots || !count)
        return -1;
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t cur = io->read32(io->ctx, slots[i].va);
        if (cur != slots[i].stock && cur != slots[i].target)
            return -1;
        if (cur != slots[i].stock)
            all_stock = 0u;
        if (cur != slots[i].target)
            all_target = 0u;
    }
    if (all_target)
        return 1;
    return all_stock ? 0 : 2;
}

int fxi_r3d_range_matches(const FxZ63R3dMemIo *io, uint64_t cave_va,
                          const uint8_t *expected, uint32_t total_len,
                          int *out_all_zero, int *out_all_expected)
{
    uint32_t all_z = 1u;
    uint32_t all_e = 1u;
    if (!io || !io->read32 || !expected || (total_len & 3u) != 0u)
        return -1;
    for (uint32_t off = 0u; off < total_len; off += 4u) {
        const uint32_t cur = io->read32(io->ctx, cave_va + off);
        const uint32_t exp = (uint32_t)expected[off + 0u] |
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

void fxi_r3d_fill_slots(R3dWordSlot s[Z63_R3D_SLOTS])
{
    uint32_t ptr_words[4];
    R3dBuf pb;
    r3d_buf_init(&pb, ptr_words, 0u);
    r3d_emit_mov64(&pb, 21u, Z63_R3D_NAME_TBL);

    s[0]  = (R3dWordSlot){Z63_R3D_SLOT0_VA,  Z63_R3D_SLOT0_STOCK,  ptr_words[0]};
    s[1]  = (R3dWordSlot){Z63_R3D_SLOT1_VA,  Z63_R3D_SLOT1_STOCK,  ptr_words[1]};
    s[2]  = (R3dWordSlot){Z63_R3D_SLOT2_VA,  Z63_R3D_SLOT2_STOCK,  ptr_words[2]};
    s[3]  = (R3dWordSlot){Z63_R3D_SLOT3_VA,  Z63_R3D_SLOT3_STOCK,  ptr_words[3]};
    s[4]  = (R3dWordSlot){Z63_R3D_SLOT4_VA,  Z63_R3D_SLOT4_STOCK,  a64_movz(1u, 8u, 0u, 0u)};
    s[5]  = (R3dWordSlot){Z63_R3D_SLOT5_VA,  Z63_R3D_SLOT5_STOCK,  a64_cmp_imm(8u, 3u)};
    s[6]  = (R3dWordSlot){Z63_R3D_SLOT6_VA,  Z63_R3D_SLOT6_STOCK,  a64_cmp_imm(0u, 7u)};
    s[7]  = (R3dWordSlot){Z63_R3D_SLOT7_VA,  Z63_R3D_SLOT7_STOCK,  a64_cmp_imm(0u, 8u)};
    s[8]  = (R3dWordSlot){Z63_R3D_SLOT8_VA,  Z63_R3D_SLOT8_STOCK,
                          a64_b(Z63_R3D_SLOT8_VA, Z63_R3D_STUB_TENC)};
    s[9]  = (R3dWordSlot){Z63_R3D_SLOT9_VA,  Z63_R3D_SLOT9_STOCK,  a64_cmp_imm(22u, 7u)};
    s[10] = (R3dWordSlot){Z63_R3D_SLOT10_VA, Z63_R3D_SLOT10_STOCK,
                          a64_b(Z63_R3D_SLOT10_VA, Z63_R3D_STUB_APP1)};
    s[11] = (R3dWordSlot){Z63_R3D_SLOT11_VA, Z63_R3D_SLOT11_STOCK, a64_cmp_imm(8u, 8u)};
    s[12] = (R3dWordSlot){Z63_R3D_SLOT12_VA, Z63_R3D_SLOT12_STOCK,
                          a64_b(Z63_R3D_SLOT12_VA, Z63_R3D_STUB_APP2)};
    s[13] = (R3dWordSlot){Z63_R3D_SLOT13_VA, Z63_R3D_SLOT13_STOCK, a64_cmp_imm(8u, 7u)};
    s[14] = (R3dWordSlot){Z63_R3D_SLOT14_VA, Z63_R3D_SLOT14_STOCK,
                          a64_b(Z63_R3D_SLOT14_VA, Z63_R3D_STUB_APPD)};
    s[15] = (R3dWordSlot){Z63_R3D_SLOT15_VA, Z63_R3D_SLOT15_STOCK,
                          a64_b(Z63_R3D_SLOT15_VA, Z63_R3D_STUB_SVC)};
    s[16] = (R3dWordSlot){Z63_R3D_SLOT16_VA, Z63_R3D_SLOT16_STOCK, a64_cmp_imm(9u, 3u)};
    s[17] = (R3dWordSlot){Z63_R3D_SLOT17_VA, Z63_R3D_SLOT17_STOCK,
                          a64_b(Z63_R3D_SLOT17_VA, Z63_R3D_STUB_TPL)};
    s[18] = (R3dWordSlot){Z63_R3D_SLOT18_VA, Z63_R3D_SLOT18_STOCK, R3D_A64_NOP};
    s[19] = (R3dWordSlot){Z63_R3D_SLOT19_VA, Z63_R3D_SLOT19_STOCK, R3D_A64_NOP};
    s[20] = (R3dWordSlot){Z63_R3D_SLOT20_VA, Z63_R3D_SLOT20_STOCK, R3D_A64_NOP};
    s[21] = (R3dWordSlot){Z63_R3D_SLOT21_VA, Z63_R3D_SLOT21_STOCK, a64_cmp_imm(8u, 5u)};
    s[22] = (R3dWordSlot){Z63_R3D_SLOT22_VA, Z63_R3D_SLOT22_STOCK,
                          a64_b(Z63_R3D_SLOT22_VA, Z63_R3D_STUB_CONT)};
    s[23] = (R3dWordSlot){Z63_R3D_SLOT23_VA, Z63_R3D_SLOT23_STOCK,
                          a64_b(Z63_R3D_SLOT23_VA, Z63_R3D_STUB_DCF)};
    s[24] = (R3dWordSlot){Z63_R3D_SLOT24_VA, Z63_R3D_SLOT24_STOCK,
                          a64_b(Z63_R3D_SLOT24_VA, Z63_R3D_STUB_FOURCC)};
    s[25] = (R3dWordSlot){Z63_R3D_SLOT25_VA, Z63_R3D_SLOT25_STOCK, a64_cmp_imm(20u, 13u)};
}

static int copy_cave_tables(const FxZ63R3dMemIo *io, uint8_t cave[Z63_R3D_CAVE_BYTES])
{
    uint8_t nraw_tpl[0x56];
    uint8_t name_tbl[7u * 16u];
    if (read_bytes(io, Z63_R3D_VA_NRAW_TEMPLATE, nraw_tpl, (uint32_t)sizeof(nraw_tpl)) != 0)
        return -1;
    if (nraw_tpl[4] != 'N' || nraw_tpl[5] != 'R' || nraw_tpl[6] != 'A' || nraw_tpl[7] != 'W')
        return -1;
    nraw_tpl[6] = '3';
    nraw_tpl[7] = 'D';
    memcpy(cave + 0x280u, nraw_tpl, sizeof(nraw_tpl));

    if (read_bytes(io, Z63_R3D_VA_NAME_TABLE, name_tbl, (uint32_t)sizeof(name_tbl)) != 0)
        return -1;
    memcpy(cave + 0x300u, name_tbl, sizeof(name_tbl));
    wr32_le(cave + 0x370u, 7u);
    wr32_le(cave + 0x374u, 0u);
    wr64_le(cave + 0x378u, Z63_R3D_STR_R3D_NE);

    cave[0x380] = 'R'; cave[0x381] = '3'; cave[0x382] = 'D';
    cave[0x383] = ' '; cave[0x384] = 'N'; cave[0x385] = 'E'; cave[0x386] = '\0';
    cave[0x388] = 'R'; cave[0x389] = '3'; cave[0x38a] = 'D'; cave[0x38b] = '\0';
    wr32_le(cave + 0x390u, 5u);
    wr32_le(cave + 0x394u, 2u);
    return 0;
}

static void emit_stub_replace(uint8_t cave[Z63_R3D_CAVE_BYTES], uint64_t stub_va,
                              uint32_t offset, uint32_t cmp_reg, uint32_t cmp_val,
                              uint32_t dst_reg, uint32_t dst_val,
                              uint32_t stock_insn, uint64_t resume_va)
{
    uint32_t w[16];
    R3dBuf b;
    r3d_buf_init(&b, w, stub_va);
    (void)r3d_emit(&b, a64_cmp_imm(cmp_reg, cmp_val));
    uint32_t br = r3d_emit(&b, 0u);
    (void)r3d_emit(&b, a64_movz(dst_reg, dst_val, 0u, 0u));
    r3d_emit_b(&b, resume_va);
    r3d_patch_bcond_here(&b, br, R3D_CC_NE);
    (void)r3d_emit(&b, stock_insn);
    r3d_emit_b(&b, resume_va);
    r3d_flush_buf(&b, cave, offset);
}

static void emit_cave_stubs_a(uint8_t cave[Z63_R3D_CAVE_BYTES])
{
    uint32_t w[32];
    R3dBuf b;
    uint32_t br, br2;

    /* TENC: fmt 7 -> 2; fmt 6 -> NRAW continuation; else default branch. */
    r3d_buf_init(&b, w, Z63_R3D_STUB_TENC);
    (void)r3d_emit(&b, a64_ldr_x(8u, 0u, 0xA58u));
    (void)r3d_emit(&b, a64_ldr_w(9u, 8u, 0x3A4u));
    (void)r3d_emit(&b, a64_cmp_imm(9u, 7u));
    br = r3d_emit(&b, 0u);
    (void)r3d_emit(&b, a64_movz(0u, 2u, 0u, 0u));
    (void)r3d_emit(&b, R3D_A64_RET);
    r3d_patch_bcond_here(&b, br, R3D_CC_NE);
    (void)r3d_emit(&b, a64_cmp_imm(9u, 6u));
    br = r3d_emit(&b, 0u);
    r3d_emit_b(&b, Z63_R3D_TENC_DEFAULT);
    r3d_patch_bcond_here(&b, br, R3D_CC_EQ);
    r3d_emit_b(&b, Z63_R3D_TENC_NRAW_CONT);
    r3d_flush_buf(&b, cave, 0x000u);

    /* APP1 / APP2 / APPD: remap format 7 to R3D NE descriptor values. */
    emit_stub_replace(cave, Z63_R3D_STUB_APP1, 0x080u, 22u, 7u, 8u, 13u,
                      Z63_R3D_SLOT10_STOCK, Z63_R3D_APP1_RESUME);
    emit_stub_replace(cave, Z63_R3D_STUB_APP2, 0x0C0u, 8u, 7u, 25u, 13u,
                      Z63_R3D_SLOT12_STOCK, Z63_R3D_APP2_RESUME);
    emit_stub_replace(cave, Z63_R3D_STUB_APPD, 0x100u, 8u, 7u, 11u, 1u,
                      Z63_R3D_SLOT14_STOCK, Z63_R3D_APPD_RESUME);

    /* SVC: w8 == 3 -> NRAW/NR3D writer; w8 != 0 -> default; w8 == 0 -> ProRes fallthrough. */
    r3d_buf_init(&b, w, Z63_R3D_STUB_SVC);
    (void)r3d_emit(&b, a64_cmp_imm(8u, 3u));
    br = r3d_emit(&b, 0u);
    r3d_emit_b(&b, Z63_R3D_SVC_NRAW);
    r3d_patch_bcond_here(&b, br, R3D_CC_NE);
    br2 = r3d_emit(&b, 0u);
    r3d_emit_b(&b, Z63_R3D_SVC_DEFAULT);
    r3d_patch_cbzw_here(&b, br2, 8u);
    r3d_emit_b(&b, Z63_R3D_SVC_PRORES_FALL);
    r3d_flush_buf(&b, cave, 0x140u);
}

static void emit_cave_stubs_b(uint8_t cave[Z63_R3D_CAVE_BYTES])
{
    uint32_t w[32];
    R3dBuf b;
    uint32_t br;

    /* TPL: w8 ([x19]) == 3 -> NR3D cave template; else stock NRAW template. */
    r3d_buf_init(&b, w, Z63_R3D_STUB_TPL);
    (void)r3d_emit(&b, a64_ldr_w(8u, 19u, 0u));
    (void)r3d_emit(&b, a64_cmp_imm(8u, 3u));
    br = r3d_emit(&b, 0u);
    r3d_emit_mov64(&b, 1u, Z63_R3D_NR3D_TPL);
    r3d_emit_b(&b, Z63_R3D_TPL_RESUME);
    r3d_patch_bcond_here(&b, br, R3D_CC_NE);
    r3d_emit_mov64(&b, 1u, Z63_R3D_VA_NRAW_TEMPLATE);
    r3d_emit_b(&b, Z63_R3D_TPL_RESUME);
    r3d_flush_buf(&b, cave, 0x180u);

    /* DCF: w0 == 13 -> "R3D"; w0 > 12 -> NULL; else stock join. */
    r3d_buf_init(&b, w, Z63_R3D_STUB_DCF);
    (void)r3d_emit(&b, a64_cmp_imm(0u, 13u));
    br = r3d_emit(&b, 0u);
    r3d_emit_mov64(&b, 0u, Z63_R3D_STR_R3D);
    (void)r3d_emit(&b, R3D_A64_RET);
    r3d_patch_bcond_here(&b, br, R3D_CC_NE);
    (void)r3d_emit(&b, a64_cmp_imm(0u, 12u));
    br = r3d_emit(&b, 0u);
    r3d_emit_b(&b, Z63_R3D_DCF_JOIN);
    r3d_patch_bcond_here(&b, br, R3D_CC_HI);
    (void)r3d_emit(&b, a64_movz(0u, 0u, 0u, 1u));
    (void)r3d_emit(&b, R3D_A64_RET);
    r3d_flush_buf(&b, cave, 0x1C0u);

    /* CONT: w8 == 5 -> w11 = 0x17; else stock ldrb; then back. */
    emit_stub_replace(cave, Z63_R3D_STUB_CONT, 0x200u, 8u, 5u, 11u, 0x17u,
                      Z63_R3D_SLOT22_STOCK, Z63_R3D_CONT_RESUME);

    /* FOURCC: NRAW -> stock; NR3D -> x8 = desc, join; else next. */
    r3d_buf_init(&b, w, Z63_R3D_STUB_FOURCC);
    (void)r3d_emit(&b, a64_movz(8u, 0x4157u, 0u, 0u));
    (void)r3d_emit(&b, a64_movk(8u, 0x4e52u, 16u, 0u));
    (void)r3d_emit(&b, a64_cmp_reg(0u, 8u));
    br = r3d_emit(&b, 0u);
    r3d_emit_b(&b, Z63_R3D_FOURCC_NRAW);
    r3d_patch_bcond_here(&b, br, R3D_CC_NE);
    (void)r3d_emit(&b, a64_movz(8u, 0x3344u, 0u, 0u));
    (void)r3d_emit(&b, a64_movk(8u, 0x4e52u, 16u, 0u));
    (void)r3d_emit(&b, a64_cmp_reg(0u, 8u));
    br = r3d_emit(&b, 0u);
    r3d_emit_b(&b, Z63_R3D_FOURCC_NEXT);
    r3d_patch_bcond_here(&b, br, R3D_CC_EQ);
    r3d_emit_mov64(&b, 8u, Z63_R3D_NR3D_DESC);
    r3d_emit_b(&b, Z63_R3D_FOURCC_JOIN);
    r3d_flush_buf(&b, cave, 0x240u);
}

int fxi_r3d_build_cave(const FxZ63R3dMemIo *io, uint8_t cave[Z63_R3D_CAVE_BYTES])
{
    if (!io || !cave)
        return -1;
    memset(cave, 0, Z63_R3D_CAVE_BYTES);
    if (copy_cave_tables(io, cave) != 0)
        return -1;
    emit_cave_stubs_a(cave);
    emit_cave_stubs_b(cave);
    return 0;
}

int fxi_r3d_cave_all_zero(const FxZ63R3dMemIo *io)
{
    for (uint64_t off = 0u; off < Z63_R3D_CAVE_BYTES; off += 4u) {
        if (io->read32(io->ctx, Z63_R3D_CAVE_BASE + off) != 0u)
            return 0;
    }
    return 1;
}

int fxi_r3d_cave_writable(const FxZ63R3dMemIo *io)
{
    if (!io->writable)
        return 1;
    return io->writable(io->ctx, Z63_R3D_CAVE_BASE, Z63_R3D_CAVE_BYTES);
}

int fxi_r3d_zero_cave(const FxZ63R3dMemIo *io)
{
    /* The cave fits in one alias page. Never leave a partly cleared image between maps. */
    static const uint8_t zeros[Z63_R3D_CAVE_BYTES] = {0};
    return io->patch_block(io->ctx, Z63_R3D_CAVE_BASE, zeros, sizeof(zeros));
}

int fxi_r3d_write_stock_words(const FxZ63R3dMemIo *io, const R3dWordSlot *slots)
{
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
        const uint32_t word = io->read32(io->ctx, slots[i].va);
        if (word == slots[i].stock) continue;
        if (word != slots[i].target || io->patch32(io->ctx, slots[i].va, slots[i].stock) != 0)
            return -1;
    }
    /* A live branch must never point at a cleared cave. */
    return fxi_r3d_inspect_slots(io, slots, Z63_R3D_SLOTS) == 0 ? 0 : -1;
}

int fxi_r3d_rollback_enable(const FxZ63R3dMemIo *io, const R3dWordSlot *slots)
{
    if (fxi_r3d_write_stock_words(io, slots) != 0) return -1;
    return fxi_r3d_zero_cave(io);
}
