#include "r3d_ne.h"
#include "item51.h"
#include "../../../core/extension_gate/z63_extension_gate.h"
#include "../../../include/z63_a64_emit.h"
#include <stddef.h>
#include <stdint.h>

extern int fx_z63_port_admits_modules(void);
typedef struct FxZ63PortState FxZ63PortState;
extern FxZ63PortState *fx_z63_port_state(void);
extern int fx_z63_fenestra_gate_r3d_clear(FxZ63PortState *port);
extern int fx_z63_fenestra_gate_r3d_restore(FxZ63PortState *port);

static void r3d_copy(void *dst, const void *src, size_t bytes)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < bytes; ++i) d[i] = s[i];
}

#if defined(__aarch64__)
#include "../../card_boot_native.h"
#endif

#define R3D_CAVE_BASE    Z63_R3D_CAVE_BASE
#define R3D_STUB_TENC    (R3D_CAVE_BASE + 0x000ULL)
#define R3D_STUB_APP1    (R3D_CAVE_BASE + 0x080ULL)
#define R3D_STUB_APP2    (R3D_CAVE_BASE + 0x0C0ULL)
#define R3D_STUB_APPD    (R3D_CAVE_BASE + 0x100ULL)
#define R3D_STUB_SVC     (R3D_CAVE_BASE + 0x140ULL)
#define R3D_STUB_TPL     (R3D_CAVE_BASE + 0x180ULL)
#define R3D_STUB_DCF     (R3D_CAVE_BASE + 0x1C0ULL)
#define R3D_STUB_CONT    (R3D_CAVE_BASE + 0x200ULL)
#define R3D_STUB_FOURCC  (R3D_CAVE_BASE + 0x240ULL)
#define R3D_NR3D_TPL     (R3D_CAVE_BASE + 0x280ULL)
#define R3D_NAME_TBL     (R3D_CAVE_BASE + 0x300ULL)
#define R3D_STR_R3D_NE   (R3D_CAVE_BASE + 0x380ULL)
#define R3D_STR_R3D      (R3D_CAVE_BASE + 0x388ULL)
#define R3D_NR3D_DESC    (R3D_CAVE_BASE + 0x390ULL)

#define VA_NAME_TABLE    UINT64_C(0x4408a060)
#define VA_NRAW_TEMPLATE UINT64_C(0x42b71590)
#define VA_NRAW_MAGIC    0x5541524eu /* "NRAW" */

static void wr32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void wr64_le(uint8_t *dst, uint64_t v) {
    wr32_le(dst, (uint32_t)(v & 0xffffffffu));
    wr32_le(dst + 4u, (uint32_t)((v >> 32) & 0xffffffffu));
}

static int read_bytes(const z63_mem_io_t *io, uint64_t va, uint8_t *dst, uint32_t len) {
    if (!io || !io->read32 || !dst) return -1;
    for (uint32_t off = 0u; off < len; ++off) {
        uint64_t cur = va + off;
        uint32_t w = io->read32(io->ctx, cur & ~UINT64_C(3));
        dst[off] = (uint8_t)(w >> ((uint32_t)(cur & UINT64_C(3)) * 8u));
    }
    return 0;
}

/* Z63-Ultra 73f9c74 core/r3d_ne/r3d_ne.c fill_r3d_slots(). */
static void fill_slots(z63_a64_word_slot_t s[Z63_R3D_SLOTS]) {
    uint32_t ptr_words[4];
    a64_buf_t pb;
    a64_init_buf(&pb, ptr_words, 0ULL);
    a64_buf_mov64(&pb, 21u, R3D_NAME_TBL);

    s[0]  = (z63_a64_word_slot_t){UINT64_C(0x40519a20), 0xd2940c15u, ptr_words[0]};
    s[1]  = (z63_a64_word_slot_t){UINT64_C(0x40519a28), 0xf2a88115u, ptr_words[1]};
    s[2]  = (z63_a64_word_slot_t){UINT64_C(0x40519a30), 0xf2c00015u, ptr_words[2]};
    s[3]  = (z63_a64_word_slot_t){UINT64_C(0x40519a38), 0xf2e00015u, ptr_words[3]};
    s[4]  = (z63_a64_word_slot_t){UINT64_C(0x40519a44), 0x528000e1u, a64_movz(1u, 8u, 0u, 0u)};
    s[5]  = (z63_a64_word_slot_t){UINT64_C(0x403b3d0c), 0x7100091fu, a64_cmp_imm(8u, 3u)};
    s[6]  = (z63_a64_word_slot_t){UINT64_C(0x406ddc14), 0x7100181fu, a64_cmp_imm(0u, 7u)};
    s[7]  = (z63_a64_word_slot_t){UINT64_C(0x406ddc38), 0x71001c1fu, a64_cmp_imm(0u, 8u)};
    s[8]  = (z63_a64_word_slot_t){UINT64_C(0x40e99364), 0xf9452c08u,
                                  a64_b(UINT64_C(0x40e99364), R3D_STUB_TENC)};
    s[9]  = (z63_a64_word_slot_t){UINT64_C(0x40761cd0), 0x71001adfu, a64_cmp_imm(22u, 7u)};
    s[10] = (z63_a64_word_slot_t){UINT64_C(0x40761d14), 0xb876d908u,
                                  a64_b(UINT64_C(0x40761d14), R3D_STUB_APP1)};
    s[11] = (z63_a64_word_slot_t){UINT64_C(0x407618ec), 0x71001d1fu, a64_cmp_imm(8u, 8u)};
    s[12] = (z63_a64_word_slot_t){UINT64_C(0x40761944), 0xb8687939u,
                                  a64_b(UINT64_C(0x40761944), R3D_STUB_APP2)};
    s[13] = (z63_a64_word_slot_t){UINT64_C(0x40762658), 0x7100191fu, a64_cmp_imm(8u, 7u)};
    s[14] = (z63_a64_word_slot_t){UINT64_C(0x40762674), 0x3868692bu,
                                  a64_b(UINT64_C(0x40762674), R3D_STUB_APPD)};
    s[15] = (z63_a64_word_slot_t){UINT64_C(0x40d1b764), 0x350015c8u,
                                  a64_b(UINT64_C(0x40d1b764), R3D_STUB_SVC)};
    s[16] = (z63_a64_word_slot_t){UINT64_C(0x40cf003c), 0x7100093fu, a64_cmp_imm(9u, 3u)};
    s[17] = (z63_a64_word_slot_t){UINT64_C(0x40cf007c), 0xd282b201u,
                                  a64_b(UINT64_C(0x40cf007c), R3D_STUB_TPL)};
    s[18] = (z63_a64_word_slot_t){UINT64_C(0x40cf0080), 0xf2a856e1u, Z63_A64_NOP};
    s[19] = (z63_a64_word_slot_t){UINT64_C(0x40cf0084), 0xf2c00001u, Z63_A64_NOP};
    s[20] = (z63_a64_word_slot_t){UINT64_C(0x40cf0088), 0xf2e00001u, Z63_A64_NOP};
    s[21] = (z63_a64_word_slot_t){UINT64_C(0x4035268c), 0x7100111fu, a64_cmp_imm(8u, 5u)};
    s[22] = (z63_a64_word_slot_t){UINT64_C(0x403526a8), 0x3868692bu,
                                  a64_b(UINT64_C(0x403526a8), R3D_STUB_CONT)};
    s[23] = (z63_a64_word_slot_t){UINT64_C(0x408bc518), 0x7100301fu,
                                  a64_b(UINT64_C(0x408bc518), R3D_STUB_DCF)};
    s[24] = (z63_a64_word_slot_t){UINT64_C(0x40ceb32c), 0x54000220u,
                                  a64_b(UINT64_C(0x40ceb32c), R3D_STUB_FOURCC)};
    s[25] = (z63_a64_word_slot_t){UINT64_C(0x408bc4b0), 0x7100329fu, a64_cmp_imm(20u, 13u)};
}

int fx_z63_r3d_ne_build_cave(const z63_mem_io_t *io,
                             uint8_t cave[Z63_R3D_CAVE_BYTES]) {
    uint32_t w[32];
    a64_buf_t b;
    uint8_t nraw_tpl[0x56];
    uint8_t name_tbl[7u * 16u];
    uint32_t br, br2;

    if (!io || !cave) return -1;
    for (uint32_t i = 0u; i < Z63_R3D_CAVE_BYTES; ++i) cave[i] = 0u;

    if (read_bytes(io, VA_NRAW_TEMPLATE, nraw_tpl, (uint32_t)sizeof(nraw_tpl)) != 0)
        return -1;
    if (nraw_tpl[4] != 'N' || nraw_tpl[5] != 'R' || nraw_tpl[6] != 'A' || nraw_tpl[7] != 'W')
        return -1;
    nraw_tpl[6] = '3';
    nraw_tpl[7] = 'D';
    for (uint32_t i = 0u; i < (uint32_t)sizeof(nraw_tpl); ++i)
        cave[0x280u + i] = nraw_tpl[i];

    if (read_bytes(io, VA_NAME_TABLE, name_tbl, (uint32_t)sizeof(name_tbl)) != 0)
        return -1;
    for (uint32_t i = 0u; i < (uint32_t)sizeof(name_tbl); ++i)
        cave[0x300u + i] = name_tbl[i];
    wr32_le(cave + 0x370u, 7u);
    wr32_le(cave + 0x374u, 0u);
    wr64_le(cave + 0x378u, R3D_STR_R3D_NE);

    cave[0x380] = 'R'; cave[0x381] = '3'; cave[0x382] = 'D';
    cave[0x383] = ' '; cave[0x384] = 'N'; cave[0x385] = 'E'; cave[0x386] = '\0';
    cave[0x388] = 'R'; cave[0x389] = '3'; cave[0x38a] = 'D'; cave[0x38b] = '\0';
    wr32_le(cave + 0x390u, 5u);
    wr32_le(cave + 0x394u, 2u);

    /* TENC: fmt 7 -> 2; fmt 6 -> 0x40E99374; else 0x40E9938C. */
    a64_init_buf(&b, w, R3D_STUB_TENC);
    a64_emit(&b, a64_ldr_x(8u, 0u, 0xA58u));
    a64_emit(&b, a64_ldr_w(9u, 8u, 0x3A4u));
    a64_emit(&b, a64_cmp_imm(9u, 7u));
    br = a64_emit(&b, 0u);
    a64_emit(&b, a64_movz(0u, 2u, 0u, 0u));
    a64_emit(&b, Z63_A64_RET);
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, a64_cmp_imm(9u, 6u));
    br = a64_emit(&b, 0u);
    a64_emit_b(&b, UINT64_C(0x40e9938c));
    a64_patch_bcond_here(&b, br, Z63_CC_EQ);
    a64_emit_b(&b, UINT64_C(0x40e99374));
    a64_flush_buf(&b, cave, 0x000u);

    /* APP1: w22 == 7 -> w8 = 13, back; else stock ldr, back. */
    a64_init_buf(&b, w, R3D_STUB_APP1);
    a64_emit(&b, a64_cmp_imm(22u, 7u));
    br = a64_emit(&b, 0u);
    a64_emit(&b, a64_movz(8u, 13u, 0u, 0u));
    a64_emit_b(&b, UINT64_C(0x40761d18));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, 0xb876d908u);
    a64_emit_b(&b, UINT64_C(0x40761d18));
    a64_flush_buf(&b, cave, 0x080u);

    /* APP2: w8 == 7 -> w25 = 13, back; else stock ldr, back. */
    a64_init_buf(&b, w, R3D_STUB_APP2);
    a64_emit(&b, a64_cmp_imm(8u, 7u));
    br = a64_emit(&b, 0u);
    a64_emit(&b, a64_movz(25u, 13u, 0u, 0u));
    a64_emit_b(&b, UINT64_C(0x40761948));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, 0xb8687939u);
    a64_emit_b(&b, UINT64_C(0x40761948));
    a64_flush_buf(&b, cave, 0x0C0u);

    /* APPD: w8 == 7 -> w11 = 1, back; else stock ldrb, back. */
    a64_init_buf(&b, w, R3D_STUB_APPD);
    a64_emit(&b, a64_cmp_imm(8u, 7u));
    br = a64_emit(&b, 0u);
    a64_emit(&b, a64_movz(11u, 1u, 0u, 0u));
    a64_emit_b(&b, UINT64_C(0x40762678));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, 0x3868692bu);
    a64_emit_b(&b, UINT64_C(0x40762678));
    a64_flush_buf(&b, cave, 0x100u);

    /* SVC: w8 == 3 -> 0x40D1B814; w8 == 0 -> 0x40D1BA1C; else 0x40D1B768. */
    a64_init_buf(&b, w, R3D_STUB_SVC);
    a64_emit(&b, a64_cmp_imm(8u, 3u));
    br = a64_emit(&b, 0u);
    a64_emit_b(&b, UINT64_C(0x40d1b814));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    br2 = a64_emit(&b, 0u);
    a64_emit_b(&b, UINT64_C(0x40d1ba1c));
    a64_patch_cbzw_here(&b, br2, 8u);
    a64_emit_b(&b, UINT64_C(0x40d1b768));
    a64_flush_buf(&b, cave, 0x140u);

    /* TPL: w8 ([x19]) == 3 -> NR3D cave template; else stock NRAW template. */
    a64_init_buf(&b, w, R3D_STUB_TPL);
    a64_emit(&b, a64_ldr_w(8u, 19u, 0u));
    a64_emit(&b, a64_cmp_imm(8u, 3u));
    br = a64_emit(&b, 0u);
    a64_buf_mov64(&b, 1u, R3D_NR3D_TPL);
    a64_emit_b(&b, UINT64_C(0x40cf00f8));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_buf_mov64(&b, 1u, VA_NRAW_TEMPLATE);
    a64_emit_b(&b, UINT64_C(0x40cf00f8));
    a64_flush_buf(&b, cave, 0x180u);

    /* DCF: w0 == 13 -> "R3D"; w0 > 12 -> stock join; else NULL. */
    a64_init_buf(&b, w, R3D_STUB_DCF);
    a64_emit(&b, a64_cmp_imm(0u, 13u));
    br = a64_emit(&b, 0u);
    a64_buf_mov64(&b, 0u, R3D_STR_R3D);
    a64_emit(&b, Z63_A64_RET);
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, a64_cmp_imm(0u, 12u));
    br = a64_emit(&b, 0u);
    a64_emit_b(&b, UINT64_C(0x408bc520));
    a64_patch_bcond_here(&b, br, Z63_CC_HI);
    a64_emit(&b, a64_movz(0u, 0u, 0u, 1u));
    a64_emit(&b, Z63_A64_RET);
    a64_flush_buf(&b, cave, 0x1C0u);

    /* CONT: w8 == 5 -> w11 = 0x17; else stock ldrb; then back. */
    a64_init_buf(&b, w, R3D_STUB_CONT);
    a64_emit(&b, a64_cmp_imm(8u, 5u));
    br = a64_emit(&b, 0u);
    a64_emit(&b, a64_movz(11u, 0x17u, 0u, 0u));
    a64_emit_b(&b, UINT64_C(0x403526ac));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, 0x3868692bu);
    a64_emit_b(&b, UINT64_C(0x403526ac));
    a64_flush_buf(&b, cave, 0x200u);

    /* FOURCC: NRAW -> 0x40CEB370; NR3D -> x8 = desc, join; else next. */
    a64_init_buf(&b, w, R3D_STUB_FOURCC);
    a64_emit(&b, a64_movz(8u, 0x4157u, 0u, 0u));
    a64_emit(&b, a64_movk(8u, 0x4e52u, 16u, 0u));
    a64_emit(&b, a64_cmp_reg(0u, 8u));
    br = a64_emit(&b, 0u);
    a64_emit_b(&b, UINT64_C(0x40ceb370));
    a64_patch_bcond_here(&b, br, Z63_CC_NE);
    a64_emit(&b, a64_movz(8u, 0x524eu, 0u, 0u));
    a64_emit(&b, a64_movk(8u, 0x4433u, 16u, 0u));
    a64_emit(&b, a64_cmp_reg(0u, 8u));
    br = a64_emit(&b, 0u);
    a64_emit_b(&b, UINT64_C(0x40ceb330));
    a64_patch_bcond_here(&b, br, Z63_CC_EQ);
    a64_buf_mov64(&b, 8u, R3D_NR3D_DESC);
    a64_emit_b(&b, UINT64_C(0x40ceb380));
    a64_flush_buf(&b, cave, 0x240u);

    return 0;
}

static int cave_all_zero(const z63_mem_io_t *io) {
    for (uint64_t off = 0u; off < Z63_R3D_CAVE_BYTES; off += 4u)
        if (io->read32(io->ctx, R3D_CAVE_BASE + off) != 0u) return 0;
    return 1;
}

int fx_z63_r3d_ne_detect(const z63_mem_io_t *io) {
    if (!io || !io->read32) return FX_Z63_R3D_FOREIGN;
    z63_a64_word_slot_t slots[Z63_R3D_SLOTS];
    fill_slots(slots);
    int st = z63_a64_inspect_slots(io, slots, Z63_R3D_SLOTS);
    if (st < 0 || st == 2) return FX_Z63_R3D_FOREIGN;
    uint8_t cave[Z63_R3D_CAVE_BYTES];
    if (fx_z63_r3d_ne_build_cave(io, cave) != 0) return FX_Z63_R3D_FOREIGN;
    int all_zero = 0, all_expected = 0;
    if (z63_a64_range_matches_zero_or_bytes(io, R3D_CAVE_BASE, cave,
                                            Z63_R3D_CAVE_BYTES, &all_zero,
                                            &all_expected) != 0)
        return FX_Z63_R3D_FOREIGN;
    if (st == 0) return all_zero ? FX_Z63_R3D_STOCK : FX_Z63_R3D_CAVE;
    return all_expected ? FX_Z63_R3D_ARMED : FX_Z63_R3D_FOREIGN;
}

int fx_z63_r3d_ne_state(void) {
    z63_mem_io_t io;
    (void)fx_z63_r3d_ne_io(&io);
    if (!io.read32) return FX_Z63_R3D_FOREIGN;
    z63_a64_word_slot_t slots[Z63_R3D_SLOTS];
    fill_slots(slots);
    int st = z63_a64_inspect_slots(&io, slots, Z63_R3D_SLOTS);
    if (st < 0 || st == 2) return FX_Z63_R3D_FOREIGN;
    if (st == 0) return cave_all_zero(&io) ? FX_Z63_R3D_STOCK : FX_Z63_R3D_CAVE;
    return fx_z63_r3d_ne_detect(&io);
}

static int cave_writable(const z63_mem_io_t *io) {
    if (!io->writable) return 1;
    return io->writable(io->ctx, R3D_CAVE_BASE, Z63_R3D_CAVE_BYTES);
}

static int zero_cave(const z63_mem_io_t *io) {
    uint32_t zeros[16];
    for (uint32_t i = 0u; i < 16u; ++i) zeros[i] = 0u;
    for (uint32_t off = 0u; off < Z63_R3D_CAVE_BYTES; off += 64u) {
        if (io->patch_block(io->ctx, R3D_CAVE_BASE + off, zeros, 64u) != 0)
            return -1;
    }
    return 0;
}

static int write_stock_words(const z63_mem_io_t *io,
                             const z63_a64_word_slot_t *slots) {
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
        if (io->read32(io->ctx, slots[i].va) == slots[i].stock) continue;
        if (io->patch32(io->ctx, slots[i].va, slots[i].stock) != 0) return -1;
    }
    return 0;
}

static int rollback_enable(const z63_mem_io_t *io,
                           const z63_a64_word_slot_t *slots) {
    int words_rc = write_stock_words(io, slots);
    int cave_rc = zero_cave(io);
    return words_rc == 0 && cave_rc == 0 ? 0 : -1;
}

int fx_z63_r3d_ne_apply(const z63_mem_io_t *io, int enable) {
    if (!io || !io->read32 || !io->patch32 || !io->patch_block)
        return -1;
    z63_a64_word_slot_t slots[Z63_R3D_SLOTS];
    fill_slots(slots);
    int st = z63_a64_inspect_slots(io, slots, Z63_R3D_SLOTS);
    if (st < 0 || st == 2) return -1;
    uint8_t cave[Z63_R3D_CAVE_BYTES];
    if (fx_z63_r3d_ne_build_cave(io, cave) != 0) return -1;
    int all_zero = 0, all_expected = 0;
    if (z63_a64_range_matches_zero_or_bytes(io, R3D_CAVE_BASE, cave,
                                            Z63_R3D_CAVE_BYTES, &all_zero,
                                            &all_expected) != 0)
        return -1;

    if (enable) {
        /* Fail closed before the first write: all 26 sites stock, cave zero. */
        if (st != 0 || !all_zero) return -1;
        if (!cave_writable(io)) return -1;
        for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i)
            if (io->writable && !io->writable(io->ctx, slots[i].va, 4u))
                return -1;
        if (io->patch_block(io->ctx, R3D_CAVE_BASE, cave, Z63_R3D_CAVE_BYTES) != 0) {
            /* A backend may have committed a prefix before reporting failure. */
            (void)zero_cave(io);
            return -1;
        }
        for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i) {
            if (io->patch32(io->ctx, slots[i].va, slots[i].target) != 0) {
                (void)rollback_enable(io, slots);
                return -1;
            }
        }
        if (z63_a64_inspect_slots(io, slots, Z63_R3D_SLOTS) != 1 ||
            z63_a64_range_matches_zero_or_bytes(io, R3D_CAVE_BASE, cave,
                                                Z63_R3D_CAVE_BYTES, &all_zero,
                                                &all_expected) != 0 ||
            !all_expected) {
            (void)rollback_enable(io, slots);
            return -1;
        }
        return 0;
    }

    /* Disable: restore bytes exactly. Refuse to wipe an unknown cave image. */
    if (st == 0 && all_zero) return 0;
    if (!all_zero && !all_expected) return -1;
    if (!cave_writable(io)) return -1;
    for (uint32_t i = 0u; i < Z63_R3D_SLOTS; ++i)
        if (io->writable && !io->writable(io->ctx, slots[i].va, 4u))
            return -1;
    if (write_stock_words(io, slots) != 0) return -1;
    if (zero_cave(io) != 0) return -1;
    if (z63_a64_inspect_slots(io, slots, Z63_R3D_SLOTS) != 0) return -1;
    if (!cave_all_zero(io)) return -1;
    return 0;
}

#if defined(__aarch64__)
static uint32_t live_read32(void *ctx, uint64_t va) {
    (void)ctx;
    return *(const volatile uint32_t *)(uintptr_t)va;
}
static int32_t live_patch32(void *ctx, uint64_t va, uint32_t v) {
    (void)ctx;
    return fx_card_boot_code_write((uintptr_t)va, &v, 4u) == FX_OK ? 0 : -1;
}
static int32_t live_patch_block(void *ctx, uint64_t va, const void *bytes, uint32_t len) {
    (void)ctx;
    return fx_card_boot_code_write((uintptr_t)va, bytes, len) == FX_OK ? 0 : -1;
}
static int live_writable(void *ctx, uint64_t va, uint32_t len) {
    (void)ctx;
    return fx_card_boot_code_writable((uintptr_t)va, len);
}
#else
extern uint32_t fx_test_z63_r3d_word(uintptr_t address) __attribute__((weak));
extern int32_t fx_test_z63_r3d_patch32(uintptr_t address, uint32_t value) __attribute__((weak));
extern int32_t fx_test_z63_r3d_patch_block(uintptr_t address, const void *bytes, uint32_t len) __attribute__((weak));
extern int fx_test_z63_r3d_writable(uintptr_t address, uint32_t bytes) __attribute__((weak));
static uint32_t live_read32(void *ctx, uint64_t va) {
    (void)ctx;
    return fx_test_z63_r3d_word ? fx_test_z63_r3d_word((uintptr_t)va) : 0u;
}
static int32_t live_patch32(void *ctx, uint64_t va, uint32_t v) {
    (void)ctx;
    return fx_test_z63_r3d_patch32 ? fx_test_z63_r3d_patch32((uintptr_t)va, v) : -1;
}
static int32_t live_patch_block(void *ctx, uint64_t va, const void *bytes, uint32_t len) {
    (void)ctx;
    return fx_test_z63_r3d_patch_block ? fx_test_z63_r3d_patch_block((uintptr_t)va, bytes, len) : -1;
}
static int live_writable(void *ctx, uint64_t va, uint32_t len) {
    (void)ctx;
    return fx_test_z63_r3d_writable ? fx_test_z63_r3d_writable((uintptr_t)va, len) : 1;
}
#endif

int fx_z63_r3d_ne_io(z63_mem_io_t *io) {
    if (!io) return 0;
    io->read16 = 0;
    io->write16 = 0;
    io->read32 = live_read32;
    io->write32 = 0;
    io->patch32 = live_patch32;
    io->patch_block = live_patch_block;
    io->read64 = 0;
    io->write64 = 0;
    io->ctx = 0;
    io->writable = live_writable;
    return io->read32 != 0 && io->patch32 != 0 && io->patch_block != 0 ? 1 : 0;
}

#define R3D_FILE_TYPE_KEY UINT32_C(0x06000f06)
#define R3D_FILE_TYPE_NRAW UINT32_C(6)
#define R3D_FILE_TYPE_NEV UINT32_C(7)
#define R3D_STATUS 0u
#define R3D_SET 1u
#define R3D_CLEAR 2u

typedef struct { uint32_t revision, state, enabled, mode_id, last_result, flags; } R3DStatus;
typedef struct { uint32_t expected_revision, enabled, mode_id, reserved; } R3DSet;
extern uint32_t fx_z63_video_native_get(uint32_t, uint32_t *);
extern uint32_t fx_z63_video_native_set(uint32_t, uint32_t);

static uint32_t r3d_revision, r3d_last_result_fallback;

extern void fx_z63_r3d_ne_record_result(uint32_t result) __attribute__((weak));

static void r3d_result_set(uint32_t result)
{
    r3d_last_result_fallback = result;
    if (fx_z63_r3d_ne_record_result) fx_z63_r3d_ne_record_result(result);
}

static FxResult r3d_reply(uint32_t enabled, uint32_t mode, FxServiceReply *a)
{
    if (!a) return FX_ARGUMENT;
    int state = fx_z63_r3d_ne_state();
    R3DStatus s = {r3d_revision, state == FX_Z63_R3D_FOREIGN ? 0u : 1u,
                   enabled, mode, r3d_last_result_fallback, state == FX_Z63_R3D_STOCK ? 1u : 0u};
    r3d_copy(a->data, &s, sizeof(s)); a->bytes = sizeof(s); return FX_OK;
}

FxResult fx_z63_r3d_ne_resource(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                uint64_t *cookie, const FxServiceRequest *q,
                                FxServiceReply *a)
{
    (void)owner; (void)token; (void)cookie;
    if (op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC) return FX_OK;
    if (op == FX_RESOURCE_ATTACH) return fx_z63_port_admits_modules() ? FX_OK : FX_INTERRUPTED;
    if (op != FX_RESOURCE_CALL || !q || !a || q->bytes > sizeof(R3DSet)) return FX_ARGUMENT;
    uint32_t type = 0u;
    if (fx_z63_video_native_get(R3D_FILE_TYPE_KEY, &type) != 1u) return FX_IO;
    int armed = fx_z63_r3d_ne_state() == FX_Z63_R3D_ARMED;
    if (q->arg[2] == R3D_STATUS)
        return r3d_reply(type == R3D_FILE_TYPE_NEV,
                         armed ? R3D_FILE_TYPE_NEV : type, a);
    if (q->arg[2] == R3D_CLEAR) {
        FxZ63PortState *port = fx_z63_port_state();
        int clear_rc = fx_z63_fenestra_gate_r3d_restore(port);
        if (clear_rc == Z63_GATE_ERR_STATE) return FX_BUSY;
        if (clear_rc != Z63_GATE_OK) return FX_IO;
        ++r3d_revision; r3d_result_set(FX_OK);
        uint32_t restored = R3D_FILE_TYPE_NRAW;
        (void)fx_z63_video_native_get(R3D_FILE_TYPE_KEY, &restored);
        return r3d_reply(0u, armed ? R3D_FILE_TYPE_NEV : restored, a);
    }
    if (q->arg[2] != R3D_SET || q->bytes != sizeof(R3DSet)) return FX_ARGUMENT;
    R3DSet set; r3d_copy(&set, q->data, sizeof(set));
    if (set.expected_revision != r3d_revision || !set.enabled || set.mode_id != R3D_FILE_TYPE_NEV)
        return FX_STALE;
    if (fx_z63_item51_record_busy()) return FX_BUSY;
    /* The package must install the R3D writer route set before this endpoint
     * can claim a usable NEV stream.  Keep the native selector unchanged when
     * that route set is absent, so the menu reports the exact failure. */
    if (fx_z63_r3d_ne_state() != FX_Z63_R3D_ARMED) {
        r3d_result_set(FX_CAPABILITY);
        return FX_CAPABILITY;
    }
    uint32_t observed = 0u;
    if (fx_z63_video_native_set(R3D_FILE_TYPE_KEY, R3D_FILE_TYPE_NEV) != 1u ||
        fx_z63_video_native_get(R3D_FILE_TYPE_KEY, &observed) != 1u ||
        observed != R3D_FILE_TYPE_NEV) {
        (void)fx_z63_video_native_set(R3D_FILE_TYPE_KEY, type);
        r3d_result_set(FX_IO);
        return FX_IO;
    }
    ++r3d_revision; r3d_result_set(FX_OK);
    return r3d_reply(1u, R3D_FILE_TYPE_NEV, a);
}
