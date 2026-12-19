#include "h265_log3g10.h"
#include "z63_fw_addrs.h"
#include "z63_a64_emit.h"

#define LOG3G10_CAVE_BASE  Z63_VA_LOG3G10_CAVE
#define SLOG3_CAVE_BASE    (Z63_VA_LOG3G10_CAVE + 0x800ULL)
#define LOG3G10_TONE       (LOG3G10_CAVE_BASE + 0x000ULL)
#define LOG3G10_MAP        (LOG3G10_CAVE_BASE + 0x080ULL)
#define LOG3G10_TPL        (LOG3G10_CAVE_BASE + 0x0C0ULL)
#define LOG3G10_E4084      (LOG3G10_CAVE_BASE + 0x100ULL)
#define LOG3G10_E2BE8      (LOG3G10_CAVE_BASE + 0x140ULL)
#define LOG3G10_CURVE      (LOG3G10_CAVE_BASE + 0x180ULL)
#define LOG3G10_COLR_LEN   (LOG3G10_CAVE_BASE + 0x300ULL)
#define LOG3G10_COLR_PAY   (LOG3G10_CAVE_BASE + 0x380ULL)
#define LOG3G10_RWG_TPL    (LOG3G10_CAVE_BASE + 0x400ULL)
#define LOG3G10_CURVE_TBL  (LOG3G10_CAVE_BASE + 0x600ULL)

#define LOG3G10_SLOT_COUNT 10u

/* Exact 229-point RED Log3G10 positive Q15 LUT (SHA-256 eead1a55...) */
const uint16_t fx_z63_log3g10_curve[229] = {
    0x0BB8u, 0x0EACu, 0x110Fu, 0x130Fu, 0x14C9u, 0x164Cu, 0x17A6u, 0x18DEu, 0x19FAu, 0x1AFFu, 0x1BF0u, 0x1CD0u,
    0x1DA2u, 0x1E66u, 0x1F1Fu, 0x1FCEu, 0x2074u, 0x2112u, 0x21A8u, 0x2238u, 0x22C1u, 0x2345u, 0x23C3u, 0x243Du,
    0x24B2u, 0x2523u, 0x2590u, 0x25FAu, 0x2660u, 0x26C3u, 0x2723u, 0x2780u, 0x27DBu, 0x2833u, 0x2889u, 0x28DCu,
    0x292Eu, 0x297Du, 0x29CAu, 0x2A16u, 0x2A60u, 0x2AA8u, 0x2AEEu, 0x2B33u, 0x2B77u, 0x2BB9u, 0x2BFAu, 0x2C39u,
    0x2C78u, 0x2CB5u, 0x2CF1u, 0x2D2Cu, 0x2D65u, 0x2D9Eu, 0x2DD6u, 0x2E0Du, 0x2E43u, 0x2E78u, 0x2EACu, 0x2EDFu,
    0x2F11u, 0x2F43u, 0x2F74u, 0x2FA4u, 0x2FD4u, 0x3002u, 0x3031u, 0x305Eu, 0x308Bu, 0x30B7u, 0x30E3u, 0x310Eu,
    0x3138u, 0x3162u, 0x318Bu, 0x31B4u, 0x31DCu, 0x3204u, 0x322Bu, 0x3252u, 0x3278u, 0x329Eu, 0x32C4u, 0x32E9u,
    0x330Du, 0x3332u, 0x3355u, 0x3379u, 0x339Cu, 0x33BEu, 0x33E1u, 0x3402u, 0x3424u, 0x3445u, 0x3466u, 0x3486u,
    0x34A7u, 0x34C6u, 0x34E6u, 0x3505u, 0x3524u, 0x3543u, 0x3561u, 0x357Fu, 0x359Du, 0x35BAu, 0x35D8u, 0x35F4u,
    0x3611u, 0x362Eu, 0x364Au, 0x3666u, 0x3681u, 0x369Du, 0x36B8u, 0x36D3u, 0x36EEu, 0x3708u, 0x3723u, 0x373Du,
    0x3757u, 0x3770u, 0x378Au, 0x37A3u, 0x37BCu, 0x37D5u, 0x37EEu, 0x3806u, 0x381Fu, 0x3837u, 0x384Fu, 0x3867u,
    0x387Eu, 0x3896u, 0x38ADu, 0x38C4u, 0x38DBu, 0x38F2u, 0x3908u, 0x391Fu, 0x3935u, 0x394Bu, 0x3961u, 0x3977u,
    0x398Du, 0x39A2u, 0x39B7u, 0x39CDu, 0x39E2u, 0x39F7u, 0x3A0Cu, 0x3A20u, 0x3A35u, 0x3A49u, 0x3A5Eu, 0x3A72u,
    0x3A86u, 0x3A9Au, 0x3AADu, 0x3AC1u, 0x3AD5u, 0x3AE8u, 0x3AFBu, 0x3B0Fu, 0x3B22u, 0x3B35u, 0x3B48u, 0x3B5Au,
    0x3B6Du, 0x3B80u, 0x3B92u, 0x3BA4u, 0x3BB6u, 0x3BC9u, 0x3BDBu, 0x3BECu, 0x3BFEu, 0x3C10u, 0x3C22u, 0x3C33u,
    0x3C45u, 0x3C56u, 0x3C67u, 0x3C78u, 0x3C89u, 0x3C9Au, 0x3CABu, 0x3CBCu, 0x3CCDu, 0x3CDDu, 0x3CEEu, 0x3CFEu,
    0x3D0Eu, 0x3D1Fu, 0x3D2Fu, 0x3D3Fu, 0x3D4Fu, 0x3D5Fu, 0x3D6Fu, 0x3D7Fu, 0x3D8Eu, 0x3D9Eu, 0x3DADu, 0x3DBDu,
    0x3DCCu, 0x3DDCu, 0x3DEBu, 0x3DFAu, 0x3E09u, 0x3E18u, 0x3E27u, 0x3E36u, 0x3E45u, 0x3E54u, 0x3E62u, 0x3E71u,
    0x3E80u, 0x3E8Eu, 0x3E9Du, 0x3EABu, 0x3EB9u, 0x3EC7u, 0x3ED6u, 0x3EE4u, 0x3EF2u, 0x3F00u, 0x3F0Eu, 0x3F1Cu,
    0x3F29u
};

/* Z6III M1-base S-Log3 curve row (229 u16, monotonic). */
const uint16_t fx_z63_slog3_curve[229] = {
    0x017Cu, 0x0188u, 0x0194u, 0x01A1u, 0x01ADu, 0x01B9u, 0x01C5u, 0x01D1u, 0x01DEu, 0x01F6u,
    0x020Eu, 0x0227u, 0x023Fu, 0x0270u, 0x02A1u, 0x02C9u, 0x02ECu, 0x032Au, 0x0361u, 0x0392u,
    0x03BEu, 0x03E7u, 0x040Cu, 0x042Eu, 0x044Eu, 0x046Cu, 0x0487u, 0x04A2u, 0x04BBu, 0x04E9u,
    0x0512u, 0x0539u, 0x055Cu, 0x057Du, 0x059Bu, 0x05B8u, 0x05D3u, 0x0604u, 0x0631u, 0x0659u,
    0x067Fu, 0x06A1u, 0x06C1u, 0x06DFu, 0x06FBu, 0x0715u, 0x072Eu, 0x0746u, 0x075Du, 0x0772u,
    0x0786u, 0x079Au, 0x07ADu, 0x07BFu, 0x07D0u, 0x07E1u, 0x07F1u, 0x0801u, 0x0810u, 0x081Eu,
    0x082Cu, 0x0847u, 0x0861u, 0x0879u, 0x0890u, 0x08A6u, 0x08BAu, 0x08CEu, 0x08E1u, 0x08F4u,
    0x0905u, 0x0916u, 0x0926u, 0x0936u, 0x0945u, 0x0954u, 0x0962u, 0x097Eu, 0x0997u, 0x09B0u,
    0x09C7u, 0x09DDu, 0x09F2u, 0x0A06u, 0x0A19u, 0x0A2Bu, 0x0A3Du, 0x0A4Eu, 0x0A5Eu, 0x0A6Eu,
    0x0A7Eu, 0x0A8Cu, 0x0A9Bu, 0x0AB6u, 0x0AD0u, 0x0AE8u, 0x0B00u, 0x0B16u, 0x0B2Bu, 0x0B3Fu,
    0x0B52u, 0x0B65u, 0x0B76u, 0x0B87u, 0x0B98u, 0x0BA8u, 0x0BB7u, 0x0BC6u, 0x0BD4u, 0x0BE2u,
    0x0BF0u, 0x0BFDu, 0x0C0Au, 0x0C16u, 0x0C22u, 0x0C2Eu, 0x0C3Au, 0x0C45u, 0x0C50u, 0x0C5Au,
    0x0C65u, 0x0C6Fu, 0x0C79u, 0x0C83u, 0x0C8Cu, 0x0C96u, 0x0C9Fu, 0x0CA8u, 0x0CB0u, 0x0CB9u,
    0x0CC2u, 0x0CCAu, 0x0CD2u, 0x0CDAu, 0x0CE2u, 0x0CEAu, 0x0CF1u, 0x0CF9u, 0x0D00u, 0x0D08u,
    0x0D0Fu, 0x0D16u, 0x0D1Du, 0x0D23u, 0x0D2Au, 0x0D31u, 0x0D37u, 0x0D3Eu, 0x0D44u, 0x0D4Au,
    0x0D51u, 0x0D57u, 0x0D5Du, 0x0D63u, 0x0D68u, 0x0D6Eu, 0x0D74u, 0x0D7Au, 0x0D7Fu, 0x0D85u,
    0x0D8Au, 0x0D8Fu, 0x0D95u, 0x0D9Au, 0x0D9Fu, 0x0DA4u, 0x0DA9u, 0x0DAEu, 0x0DB3u, 0x0DB8u,
    0x0DBDu, 0x0DC2u, 0x0DC7u, 0x0DCBu, 0x0DD0u, 0x0DD5u, 0x0DD9u, 0x0DDEu, 0x0DE2u, 0x0DE7u,
    0x0DEBu, 0x0DEFu, 0x0DF4u, 0x0DF8u, 0x0DFCu, 0x0E00u, 0x0E04u, 0x0E09u, 0x0E0Du, 0x0E11u,
    0x0E15u, 0x0E19u, 0x0E1Du, 0x0E20u, 0x0E24u, 0x0E28u, 0x0E2Cu, 0x0E30u, 0x0E33u, 0x0E37u,
    0x0E3Bu, 0x0E3Eu, 0x0E42u, 0x0E46u, 0x0E49u, 0x0E57u, 0x0E65u, 0x0E72u, 0x0E7Fu, 0x0E8Bu,
    0x0E97u, 0x0EA3u, 0x0EAFu, 0x0EBAu, 0x0EC5u, 0x0ECFu, 0x0EDAu, 0x0EE4u, 0x0EEEu, 0x0EF8u,
    0x0F01u, 0x0F14u, 0x0F26u, 0x0F37u, 0x0F47u, 0x0F57u, 0x0F67u, 0x0F76u, 0x0F84u,
};

static void fill_log_type_slots(z63_a64_word_slot_t s[LOG3G10_SLOT_COUNT],
                                uint64_t cave_base)
{
    s[0] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_TONE_SITE + 0u,  0x7100091FU, a64_b(Z63_VA_LOG3G10_TONE_SITE, cave_base + 0x000ULL)};
    s[1] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_TONE_SITE + 4u,  0x9A890179U, Z63_A64_NOP};
    s[2] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_MAP_ENTRY,       0x12003C08U, a64_b(Z63_VA_LOG3G10_MAP_ENTRY, cave_base + 0x080ULL)};
    s[3] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_TPL_SITE + 0u,   0x7107D41FU, a64_b(Z63_VA_LOG3G10_TPL_SITE, cave_base + 0x0C0ULL)};
    s[4] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_TPL_SITE + 4u,   0x540000A1U, Z63_A64_NOP};
    s[5] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_E4084_ENTRY,     0x12003C08U, a64_b(Z63_VA_LOG3G10_E4084_ENTRY, cave_base + 0x100ULL)};
    s[6] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_E2BE8_ENTRY,     0x12003C08U, a64_b(Z63_VA_LOG3G10_E2BE8_ENTRY, cave_base + 0x140ULL)};
    s[7] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_CURVE_ENTRY,     0xA9BD5FFEU, a64_b(Z63_VA_LOG3G10_CURVE_ENTRY, cave_base + 0x180ULL)};
    s[8] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_COLR_LEN,        0xB40000E0U, a64_b(Z63_VA_LOG3G10_COLR_LEN, cave_base + 0x300ULL)};
    s[9] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_COLR_PAY,        0xF81E0FFEU, a64_b(Z63_VA_LOG3G10_COLR_PAY, cave_base + 0x380ULL)};
}

#undef LOG3G10_CAVE_BASE
#define LOG3G10_CAVE_BASE cave_base
static int build_log_type_cave(const z63_mem_io_t *io, uint32_t type, uint64_t cave_base,
                               uint8_t cave[Z63_LOG3G10_CAVE_SIZE],
                               const uint16_t *curve_override,
                               const char *name_override)
{
    uint32_t w[64];
    a64_buf_t b;
    uint32_t i;
    uint8_t nlog_tpl[0x110];
    static const uint32_t k_curve_slots[6] = {
        0xBE6u, 0xDB0u, 0xF7Au, 0x1144u, 0x130Eu, 0x14D8u
    };
    const uint32_t type_enum = type == 1u ? 0x8004u : 0x8003u;
    const uint32_t pcid = type == 1u ? 0x1F7u : 0x1F6u;
    const char *name = name_override ? name_override :
                       (type == 1u ? "S-LOG3" : "RWGLOG3G10");
    const uint16_t *curve = curve_override ? curve_override :
                            (type == 1u ? fx_z63_slog3_curve : fx_z63_log3g10_curve);
    if (type != 1u && type != 2u)
        return -1;

    for (i = 0u; i < Z63_LOG3G10_CAVE_SIZE; i++)
        cave[i] = 0u;

    /* Clone 0x110-byte N-Log template with a private enum/name per Log type. */
    if (z63_a64_read_bytes(io, Z63_VA_LOG3G10_TPL_NLOG, nlog_tpl, (uint32_t)sizeof(nlog_tpl)) != 0)
        return -1;
    if (nlog_tpl[0] != 0x01u || nlog_tpl[1] != 0x80u || nlog_tpl[8] != 'N')
        return -1;
    nlog_tpl[0] = (uint8_t)type_enum;
    nlog_tpl[1] = 0x80u;
    for (i = 0u; i < 11u && name[i]; i++)
        nlog_tpl[8u + i] = (uint8_t)name[i];
    for (; i < 16u; i++)
        nlog_tpl[8u + i] = 0u;
    for (i = 0u; i < (uint32_t)sizeof(nlog_tpl); i++)
        cave[0x400u + i] = nlog_tpl[i];

    /* 229-point Q15 curve table @ +0x600 */
    for (i = 0u; i < 229u; i++) {
        cave[0x600u + i * 2u + 0u] = (uint8_t)(curve[i] & 0xFFu);
        cave[0x600u + i * 2u + 1u] = (uint8_t)(curve[i] >> 8);
    }

    /* LOG3G10_TONE @ +0x000 */
    {
        uint32_t br_not3;
        a64_init_buf(&b, w, LOG3G10_TONE);
        a64_emit(&b, a64_cmp_imm(8u, 3u));
        br_not3 = a64_emit(&b, 0u);
        a64_buf_mov64(&b, 25u, LOG3G10_RWG_TPL);
        a64_emit_b(&b, Z63_VA_LOG3G10_TONE_BACK);
        a64_patch_bcond_here(&b, br_not3, Z63_CC_NE);
        a64_emit(&b, a64_cmp_imm(8u, 2u));
        a64_emit(&b, a64_csel(25u, 11u, 9u, Z63_CC_EQ));
        a64_emit_b(&b, Z63_VA_LOG3G10_TONE_BACK);
        a64_flush_buf(&b, cave, 0x000u);
    }

    /* LOG3G10_MAP @ +0x080 */
    {
        uint32_t br_cont;
        a64_init_buf(&b, w, LOG3G10_MAP);
        a64_emit(&b, a64_and_w_u16(8u, 0u));
        a64_emit(&b, a64_movz(9u, type_enum, 0u, 0u));
        a64_emit(&b, a64_cmp_reg(8u, 9u));
        br_cont = a64_emit(&b, 0u);
        a64_emit(&b, a64_movz(0u, pcid, 0u, 0u));
        a64_emit(&b, Z63_A64_RET);
        a64_patch_bcond_here(&b, br_cont, Z63_CC_NE);
        a64_emit_b(&b, Z63_VA_LOG3G10_MAP_CONT);
        a64_flush_buf(&b, cave, 0x080u);
    }

    /* LOG3G10_TPL @ +0x0C0 */
    {
        uint32_t br_502, br_501;
        a64_init_buf(&b, w, LOG3G10_TPL);
        a64_emit(&b, a64_cmp_imm(0u, pcid));
        br_502 = a64_emit(&b, 0u);
        a64_emit(&b, a64_cmp_imm(0u, 0x1F5u));
        br_501 = a64_emit(&b, 0u);
        a64_emit_b(&b, Z63_VA_LOG3G10_TPL_BACK);
        a64_patch_bcond_here(&b, br_502, Z63_CC_EQ);
        a64_buf_mov64(&b, 23u, LOG3G10_RWG_TPL);
        a64_emit_b(&b, Z63_VA_LOG3G10_TPL_BACK);
        a64_patch_bcond_here(&b, br_501, Z63_CC_EQ);
        a64_buf_mov64(&b, 23u, Z63_VA_LOG3G10_TPL_HLG);
        a64_emit_b(&b, Z63_VA_LOG3G10_TPL_BACK);
        a64_flush_buf(&b, cave, 0x0C0u);
    }

    /* LOG3G10_E4084 @ +0x100 */
    {
        uint32_t br_cont;
        a64_init_buf(&b, w, LOG3G10_E4084);
        a64_emit(&b, a64_and_w_u16(8u, 0u));
        a64_emit(&b, a64_movz(9u, type_enum, 0u, 0u));
        a64_emit(&b, a64_cmp_reg(8u, 9u));
        br_cont = a64_emit(&b, 0u);
        a64_buf_mov64(&b, 0u, LOG3G10_RWG_TPL);
        a64_emit(&b, Z63_A64_RET);
        a64_patch_bcond_here(&b, br_cont, Z63_CC_NE);
        a64_emit_b(&b, Z63_VA_LOG3G10_E4084_CONT);
        a64_flush_buf(&b, cave, 0x100u);
    }

    /* LOG3G10_E2BE8 @ +0x140 */
    {
        uint32_t br_cont;
        a64_init_buf(&b, w, LOG3G10_E2BE8);
        a64_emit(&b, a64_and_w_u16(8u, 0u));
        a64_emit(&b, a64_movz(9u, type_enum, 0u, 0u));
        a64_emit(&b, a64_cmp_reg(8u, 9u));
        br_cont = a64_emit(&b, 0u);
        a64_emit(&b, a64_movz(0u, 1u, 0u, 0u));
        a64_emit(&b, Z63_A64_RET);
        a64_patch_bcond_here(&b, br_cont, Z63_CC_NE);
        a64_emit_b(&b, Z63_VA_LOG3G10_E2BE8_CONT);
        a64_flush_buf(&b, cave, 0x140u);
    }

    /* LOG3G10_CURVE @ +0x180 */
    {
        uint32_t br_orig;
        a64_init_buf(&b, w, LOG3G10_CURVE);
        a64_buf_mov64(&b, 9u, Z63_VA_LOG3G10_PC_ID);
        a64_emit(&b, a64_ldr_w(9u, 9u, 0u));
        a64_emit(&b, a64_movz(10u, pcid, 0u, 0u));
        a64_emit(&b, a64_cmp_reg(9u, 10u));
        br_orig = a64_emit(&b, 0u);
        a64_emit(&b, a64_sub_imm(31u, 31u, 0x20u, 1u));
        a64_emit(&b, a64_stp_off(30u, 19u, 31u, 0));
        a64_emit(&b, a64_stp_off(20u, 21u, 31u, 0x10));
        a64_emit(&b, a64_mov_reg(19u, 0u, 1u));
        a64_emit(&b, a64_ldr_x(20u, 19u, 0x50u));
        a64_buf_mov64(&b, 21u, LOG3G10_CURVE_TBL);
        for (i = 0u; i < 6u; i++) {
            a64_emit(&b, a64_movz(9u, k_curve_slots[i], 0u, 1u));
            a64_emit(&b, a64_add_reg(0u, 20u, 9u, 1u));
            a64_emit(&b, a64_mov_reg(1u, 21u, 1u));
            a64_emit(&b, a64_movz(2u, 0x1CAu, 0u, 0u));
            a64_emit_bl(&b, Z63_VA_LOG3G10_MEMCPY);
        }
        a64_emit(&b, a64_ldp_off(20u, 21u, 31u, 0x10));
        a64_emit(&b, a64_ldp_off(30u, 19u, 31u, 0));
        a64_emit(&b, a64_add_imm(31u, 31u, 0x20u, 1u));
        a64_emit(&b, Z63_A64_RET);
        a64_patch_bcond_here(&b, br_orig, Z63_CC_NE);
        a64_emit(&b, a64_sub_imm(31u, 31u, 0x30u, 1u));
        a64_emit(&b, a64_stp_off(30u, 23u, 31u, 0));
        a64_emit_b(&b, Z63_VA_LOG3G10_CURVE_CONT);
        a64_flush_buf(&b, cave, 0x180u);
    }

    /* LOG3G10_COLR_LEN @ +0x300 */
    {
        uint32_t b1, b2, b3, b4, bzero;
        a64_init_buf(&b, w, LOG3G10_COLR_LEN);
        a64_buf_mov64(&b, 9u, Z63_VA_LOG3G10_PC_ID);
        a64_emit(&b, a64_ldr_w(9u, 9u, 0u));
        a64_emit(&b, a64_movz(10u, pcid, 0u, 0u));
        a64_emit(&b, a64_cmp_reg(9u, 10u));
        b1 = a64_emit(&b, 0u);
        b2 = a64_emit(&b, 0u);
        a64_emit(&b, a64_ldr_w(10u, 0u, 0xA5Cu));
        a64_emit(&b, a64_cmp_imm(10u, 1u));
        b3 = a64_emit(&b, 0u);
        b4 = a64_emit(&b, 0u);
        a64_emit(&b, a64_movz(10u, 10u, 0u, 0u));
        a64_emit(&b, a64_str_w(10u, 1u, 0u));
        a64_emit(&b, a64_movz(0u, 0u, 0u, 0u));
        a64_emit(&b, Z63_A64_RET);
        a64_patch_bcond_here(&b, b1, Z63_CC_NE);
        a64_patch_cbzx_here(&b, b2, 0u);
        a64_patch_bcond_here(&b, b3, Z63_CC_NE);
        a64_patch_cbzx_here(&b, b4, 1u);
        bzero = a64_emit(&b, 0u);
        a64_emit_b(&b, Z63_VA_LOG3G10_COLR_LEN_C);
        a64_patch_cbzx_here(&b, bzero, 0u);
        a64_emit_b(&b, Z63_VA_LOG3G10_COLR_ZERO);
        a64_flush_buf(&b, cave, 0x300u);
    }

    /* LOG3G10_COLR_PAY @ +0x380 */
    {
        uint32_t b1, b2, b3, b4;
        a64_init_buf(&b, w, LOG3G10_COLR_PAY);
        a64_buf_mov64(&b, 9u, Z63_VA_LOG3G10_PC_ID);
        a64_emit(&b, a64_ldr_w(9u, 9u, 0u));
        a64_emit(&b, a64_movz(10u, pcid, 0u, 0u));
        a64_emit(&b, a64_cmp_reg(9u, 10u));
        b1 = a64_emit(&b, 0u);
        b2 = a64_emit(&b, 0u);
        a64_emit(&b, a64_ldr_w(10u, 0u, 0xA5Cu));
        a64_emit(&b, a64_cmp_imm(10u, 1u));
        b3 = a64_emit(&b, 0u);
        b4 = a64_emit(&b, 0u);
        a64_buf_mov64(&b, 10u, 0x636C636EULL); /* "nclc" */
        a64_emit(&b, a64_str_w(10u, 1u, 0u));
        a64_emit(&b, a64_movz(10u, 0x0200u, 0u, 0u));
        a64_emit(&b, a64_movk(10u, 0x0200u, 16u, 0u));
        a64_emit(&b, a64_str_w(10u, 1u, 4u));
        a64_emit(&b, a64_movz(10u, 0x0200u, 0u, 0u));
        a64_emit(&b, a64_str_w(10u, 1u, 8u));
        a64_emit(&b, a64_movz(0u, 0u, 0u, 0u));
        a64_emit(&b, Z63_A64_RET);
        a64_patch_bcond_here(&b, b1, Z63_CC_NE);
        a64_patch_cbzx_here(&b, b2, 0u);
        a64_patch_bcond_here(&b, b3, Z63_CC_NE);
        a64_patch_cbzx_here(&b, b4, 1u);
        a64_emit(&b, a64_sub_imm(31u, 31u, 0x20u, 1u));
        a64_emit(&b, a64_str_x(30u, 31u, 0u));
        a64_emit_b(&b, Z63_VA_LOG3G10_COLR_PAY_C);
        a64_flush_buf(&b, cave, 0x380u);
    }

    return 0;
}

#undef LOG3G10_CAVE_BASE
#define LOG3G10_CAVE_BASE Z63_VA_LOG3G10_CAVE

static int cave_matches_at(const z63_mem_io_t *io, uint64_t base,
                           const uint8_t *bytes)
{
    for (uint32_t off = 0u; off < Z63_LOG3G10_CAVE_SIZE; off += 4u) {
        uint32_t want = (uint32_t)bytes[off] | ((uint32_t)bytes[off + 1u] << 8) |
                        ((uint32_t)bytes[off + 2u] << 16) | ((uint32_t)bytes[off + 3u] << 24);
        if (io->read32(io->ctx, base + off) != want)
            return 0;
    }
    return 1;
}

static int write_cave_at(const z63_mem_io_t *io, uint64_t base,
                         const uint8_t *bytes)
{
    if (io->patch_block &&
        io->patch_block(io->ctx, base, bytes, Z63_LOG3G10_CAVE_SIZE) == 0 &&
        cave_matches_at(io, base, bytes))
        return 0;
    for (uint32_t off = 0u; off < Z63_LOG3G10_CAVE_SIZE; off += 4u) {
        uint32_t word = (uint32_t)bytes[off] | ((uint32_t)bytes[off + 1u] << 8) |
                        ((uint32_t)bytes[off + 2u] << 16) | ((uint32_t)bytes[off + 3u] << 24);
        if (!io->patch32 || io->patch32(io->ctx, base + off, word) != 0)
            return -1;
    }
    return cave_matches_at(io, base, bytes) ? 0 : -1;
}

static int write_slot_words(const z63_mem_io_t *io, const z63_a64_word_slot_t *slots,
                            const uint32_t *words, uint32_t count)
{
    int result = 0;
    for (uint32_t i = 0u; i < count; i++) {
        if (io->read32(io->ctx, slots[i].va) == words[i])
            continue;
        if (!io->patch32 || io->patch32(io->ctx, slots[i].va, words[i]) != 0 ||
            io->read32(io->ctx, slots[i].va) != words[i])
            result = -1;
    }
    return result;
}

static uint64_t cave_for_type(uint32_t type)
{
    return type == Z63_LOG_TYPE_SLOG3 ? SLOG3_CAVE_BASE : LOG3G10_CAVE_BASE;
}

static int inspect_log_slots(const z63_mem_io_t *io, uint32_t *active_type,
                             uint64_t *active_base)
{
    z63_a64_word_slot_t slots[LOG3G10_SLOT_COUNT];
    int stock = 0;
    if (!io || !io->read32 || !active_type || !active_base)
        return -1;
    for (uint32_t type = Z63_LOG_TYPE_LOG3G10; type >= Z63_LOG_TYPE_SLOG3; --type) {
        uint64_t base = cave_for_type(type);
        fill_log_type_slots(slots, base);
        int state = z63_a64_inspect_slots(io, slots, LOG3G10_SLOT_COUNT);
        if (state == 1) {
            *active_type = type;
            *active_base = base;
            return 1;
        }
        if (state == 0)
            stock = 1;
    }
    if (stock) {
        *active_type = Z63_LOG_TYPE_NLOG;
        *active_base = 0u;
        return 0;
    }
    return -1;
}

int z63_log_type_detect_io(const z63_mem_io_t *io)
{
    uint32_t type = Z63_LOG_TYPE_NLOG;
    uint64_t base = 0u;
    uint8_t cave[Z63_LOG3G10_CAVE_SIZE];
    int state = inspect_log_slots(io, &type, &base);
    if (state <= 0)
        return state;
    if (build_log_type_cave(io, type, base, cave, NULL, NULL) != 0 ||
        !cave_matches_at(io, base, cave))
        return -1;
    return (int)type;
}

static int apply_log_type_io(const z63_mem_io_t *io, uint32_t type,
                             const uint16_t *curve_override,
                             const char *name_override, int force)
{
    z63_a64_word_slot_t slots[LOG3G10_SLOT_COUNT];
    uint8_t cave[Z63_LOG3G10_CAVE_SIZE];
    uint8_t original_cave[Z63_LOG3G10_CAVE_SIZE];
    uint8_t other_cave[Z63_LOG3G10_CAVE_SIZE];
    uint32_t original_slots[LOG3G10_SLOT_COUNT];
    uint32_t active_type = Z63_LOG_TYPE_NLOG;
    uint64_t active_base = 0u;

    if (!io || !io->read32 || !io->patch32 || !io->patch_block ||
        type >= Z63_LOG_TYPE_COUNT)
        return Z63_LOG3G10_ERR_PREIMAGE;
    int slot_state = inspect_log_slots(io, &active_type, &active_base);
    if (slot_state < 0)
        return Z63_LOG3G10_ERR_PREIMAGE;
    if (type == Z63_LOG_TYPE_NLOG && slot_state == 0) {
        if (!force)
            return 0;
        if (io->writable &&
            (!io->writable(io->ctx, LOG3G10_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE) ||
             !io->writable(io->ctx, SLOG3_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE)))
            return Z63_LOG3G10_ERR_MAPPING;
        int zero0 = z63_a64_zero_range(io, LOG3G10_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        int zero1 = z63_a64_zero_range(io, SLOG3_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        return (zero0 && zero1) ? 0 : Z63_LOG3G10_ERR_IO;
    }
    fill_log_type_slots(slots, slot_state ? active_base : LOG3G10_CAVE_BASE);
    if (type == Z63_LOG_TYPE_NLOG && slot_state == 0)
        return 0;

    if (io->writable) {
        if (type == Z63_LOG_TYPE_NLOG) {
            if (!io->writable(io->ctx, LOG3G10_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE) ||
                !io->writable(io->ctx, SLOG3_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE))
                return Z63_LOG3G10_ERR_MAPPING;
        } else if (!io->writable(io->ctx, cave_for_type(type), Z63_LOG3G10_CAVE_SIZE)) {
            return Z63_LOG3G10_ERR_MAPPING;
        }
        for (uint32_t i = 0u; i < LOG3G10_SLOT_COUNT; i++) {
            if (!io->writable(io->ctx, slots[i].va, 4u))
                return Z63_LOG3G10_ERR_MAPPING;
        }
    }

    if (!force && type != Z63_LOG_TYPE_NLOG && slot_state == 1 &&
        active_type == type) {
        if (build_log_type_cave(io, type, active_base, cave, NULL, NULL) != 0)
            return Z63_LOG3G10_ERR_PREIMAGE;
        return cave_matches_at(io, active_base, cave) ? 0 : Z63_LOG3G10_ERR_PREIMAGE;
    }
    for (uint32_t i = 0u; i < LOG3G10_SLOT_COUNT; i++)
        original_slots[i] = io->read32(io->ctx, slots[i].va);

    if (type == Z63_LOG_TYPE_NLOG) {
        uint64_t other = active_base == LOG3G10_CAVE_BASE ? SLOG3_CAVE_BASE :
                                                           LOG3G10_CAVE_BASE;
        if (z63_a64_read_bytes(io, active_base, original_cave,
                               Z63_LOG3G10_CAVE_SIZE) != 0 ||
            z63_a64_read_bytes(io, other, other_cave,
                               Z63_LOG3G10_CAVE_SIZE) != 0)
            return Z63_LOG3G10_ERR_PREIMAGE;
        fill_log_type_slots(slots, LOG3G10_CAVE_BASE);
        if (z63_a64_write_slots(io, slots, LOG3G10_SLOT_COUNT, 0) != 0) {
            (void)write_slot_words(io, slots, original_slots, LOG3G10_SLOT_COUNT);
            return Z63_LOG3G10_ERR_IO;
        }
        int zero0 = z63_a64_zero_range(io, LOG3G10_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        int zero1 = z63_a64_zero_range(io, SLOG3_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        if (zero0 && zero1)
            return 0;
        int restore0 = write_cave_at(io, LOG3G10_CAVE_BASE,
                                     LOG3G10_CAVE_BASE == active_base ?
                                         original_cave : other_cave) == 0;
        int restore1 = write_cave_at(io, SLOG3_CAVE_BASE,
                                     SLOG3_CAVE_BASE == active_base ?
                                         original_cave : other_cave) == 0;
        return (restore0 && restore1) ? Z63_LOG3G10_ERR_IO :
                                        Z63_LOG3G10_ERR_ROLLBACK;
    }

    uint64_t target = cave_for_type(type);
    if (z63_a64_read_bytes(io, target, original_cave,
                           Z63_LOG3G10_CAVE_SIZE) != 0 ||
        build_log_type_cave(io, type, target, cave, curve_override,
                            name_override) != 0)
        return Z63_LOG3G10_ERR_PREIMAGE;
    if (!cave_matches_at(io, target, cave) &&
        write_cave_at(io, target, cave) != 0) {
        return write_cave_at(io, target, original_cave) == 0
                   ? Z63_LOG3G10_ERR_IO : Z63_LOG3G10_ERR_ROLLBACK;
    }
    fill_log_type_slots(slots, target);
    if (z63_a64_write_slots(io, slots, LOG3G10_SLOT_COUNT, 1) == 0)
        return 0;
    if (write_slot_words(io, slots, original_slots, LOG3G10_SLOT_COUNT) != 0)
        return Z63_LOG3G10_ERR_ROLLBACK;
    (void)write_cave_at(io, target, original_cave);
    return Z63_LOG3G10_ERR_IO;
}

int z63_log_type_apply_io(const z63_mem_io_t *io, uint32_t type)
{
    return apply_log_type_io(io, type, NULL, NULL, 0);
}

int z63_log_type_apply_custom_curve_io(const z63_mem_io_t *io,
                                       const uint16_t curve[229])
{
    static const char k_custom_name[11] = "3D LUT";
    return apply_log_type_io(io, Z63_LOG_TYPE_SLOG3, curve, k_custom_name, 1);
}

int z63_log_type_restore_custom_io(const z63_mem_io_t *io, uint32_t type)
{
    return apply_log_type_io(io, type, NULL, NULL, 1);
}

int z63_log3g10_detect_io(const z63_mem_io_t *io)
{
    int state = z63_log_type_detect_io(io);
    return state == (int)Z63_LOG_TYPE_LOG3G10 ? 1 :
           state == 0 ? 0 : -1;
}

int z63_log3g10_apply_io(const z63_mem_io_t *io, int enable)
{
    return z63_log_type_apply_io(io, enable ? Z63_LOG_TYPE_LOG3G10 :
                                             Z63_LOG_TYPE_NLOG);
}
