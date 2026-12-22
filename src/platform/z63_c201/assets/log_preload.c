#include "h265_log3g10.h"
#include "z63_fw_addrs.h"
#include "z63_a64_emit.h"
#include "fenestra_memory.h"

#define LOG3G10_CAVE_BASE  Z63_VA_LOG3G10_CAVE
#define SLOG3_CAVE_BASE    (Z63_VA_LOG3G10_CAVE + 0x800ULL)
#define LOG3G10_TONE       (LOG3G10_CAVE_BASE + 0x000ULL)
#define LOG3G10_MAP        (LOG3G10_CAVE_BASE + 0x080ULL)
#define LOG3G10_TPL        (LOG3G10_CAVE_BASE + 0x0C0ULL)
#define LOG3G10_E4084      (LOG3G10_CAVE_BASE + 0x100ULL)
#define LOG3G10_E2BE8      (LOG3G10_CAVE_BASE + 0x140ULL)
#define LOG3G10_CURVE      (LOG3G10_CAVE_BASE + 0x180ULL)
#define LOG3G10_NLG_A      (LOG3G10_CAVE_BASE + 0x280ULL)
#define LOG3G10_NLG_B      (LOG3G10_CAVE_BASE + 0x2C0ULL)
#define LOG3G10_COLR_LEN   (LOG3G10_CAVE_BASE + 0x300ULL)
#define LOG3G10_COLR_PAY   (LOG3G10_CAVE_BASE + 0x380ULL)
#define LOG3G10_RWG_TPL    (LOG3G10_CAVE_BASE + 0x400ULL)
#define LOG3G10_COLR_COUNT_LIT (LOG3G10_CAVE_BASE + 0x510ULL)
#define LOG3G10_GAMUT      (LOG3G10_CAVE_BASE + 0x540ULL)
#define LOG3G10_GAMUT_ST   (LOG3G10_CAVE_BASE + 0x7D0ULL) /* M1 probe record */
#define LOG3G10_CURVE_TBL  (LOG3G10_CAVE_BASE + 0x600ULL)

#define LOG3G10_SLOT_COUNT 12u
_Static_assert(LOG3G10_SLOT_COUNT == Z63_LOG_SLOT_COUNT,
               "Log slot count ABI");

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

/* Sony S-Log3 OETF, x=i/228, rounded to the firmware's positive Q15 row. */
const uint16_t fx_z63_slog3_curve[229] = {
    0x0BE3u,     0x0F9Bu,     0x1352u,     0x16A5u,     0x191Cu,     0x1B35u,     0x1D0Au,     0x1EA8u,     0x201Du,     0x216Eu,     0x22A3u,     0x23C0u,
    0x24C8u,     0x25BEu,     0x26A5u,     0x277Eu,     0x284Au,     0x290Cu,     0x29C4u,     0x2A73u,     0x2B1Au,     0x2BBAu,     0x2C53u,     0x2CE6u,
    0x2D73u,     0x2DFBu,     0x2E7Eu,     0x2EFCu,     0x2F76u,     0x2FEDu,     0x305Fu,     0x30CEu,     0x313Au,     0x31A2u,     0x3208u,     0x326Bu,
    0x32CBu,     0x3329u,     0x3384u,     0x33DEu,     0x3435u,     0x348Au,     0x34DDu,     0x352Eu,     0x357Eu,     0x35CBu,     0x3617u,     0x3662u,
    0x36ABu,     0x36F3u,     0x3739u,     0x377Eu,     0x37C2u,     0x3804u,     0x3845u,     0x3885u,     0x38C4u,     0x3902u,     0x393Fu,     0x397Bu,
    0x39B6u,     0x39F0u,     0x3A29u,     0x3A61u,     0x3A98u,     0x3ACFu,     0x3B04u,     0x3B39u,     0x3B6Du,     0x3BA1u,     0x3BD3u,     0x3C05u,
    0x3C37u,     0x3C67u,     0x3C97u,     0x3CC7u,     0x3CF6u,     0x3D24u,     0x3D51u,     0x3D7Eu,     0x3DABu,     0x3DD7u,     0x3E02u,     0x3E2Du,
    0x3E57u,     0x3E81u,     0x3EABu,     0x3ED4u,     0x3EFCu,     0x3F24u,     0x3F4Cu,     0x3F73u,     0x3F9Au,     0x3FC0u,     0x3FE6u,     0x400Cu,
    0x4031u,     0x4056u,     0x407Au,     0x409Fu,     0x40C2u,     0x40E6u,     0x4109u,     0x412Bu,     0x414Eu,     0x4170u,     0x4192u,     0x41B3u,
    0x41D4u,     0x41F5u,     0x4216u,     0x4236u,     0x4256u,     0x4276u,     0x4295u,     0x42B4u,     0x42D3u,     0x42F2u,     0x4310u,     0x432Eu,
    0x434Cu,     0x436Au,     0x4387u,     0x43A4u,     0x43C1u,     0x43DEu,     0x43FAu,     0x4417u,     0x4433u,     0x444Eu,     0x446Au,     0x4485u,
    0x44A1u,     0x44BCu,     0x44D6u,     0x44F1u,     0x450Bu,     0x4526u,     0x4540u,     0x4559u,     0x4573u,     0x458Du,     0x45A6u,     0x45BFu,
    0x45D8u,     0x45F1u,     0x4609u,     0x4622u,     0x463Au,     0x4652u,     0x466Au,     0x4682u,     0x469Au,     0x46B1u,     0x46C8u,     0x46E0u,
    0x46F7u,     0x470Eu,     0x4724u,     0x473Bu,     0x4752u,     0x4768u,     0x477Eu,     0x4794u,     0x47AAu,     0x47C0u,     0x47D6u,     0x47EBu,
    0x4801u,     0x4816u,     0x482Bu,     0x4840u,     0x4855u,     0x486Au,     0x487Fu,     0x4893u,     0x48A8u,     0x48BCu,     0x48D0u,     0x48E4u,
    0x48F8u,     0x490Cu,     0x4920u,     0x4934u,     0x4947u,     0x495Bu,     0x496Eu,     0x4981u,     0x4995u,     0x49A8u,     0x49BBu,     0x49CDu,
    0x49E0u,     0x49F3u,     0x4A05u,     0x4A18u,     0x4A2Au,     0x4A3Du,     0x4A4Fu,     0x4A61u,     0x4A73u,     0x4A85u,     0x4A97u,     0x4AA9u,
    0x4ABAu,     0x4ACCu,     0x4ADDu,     0x4AEFu,     0x4B00u,     0x4B11u,     0x4B23u,     0x4B34u,     0x4B45u,     0x4B56u,     0x4B66u,     0x4B77u,
    0x4B88u,     0x4B99u,     0x4BA9u,     0x4BBAu,     0x4BCAu,     0x4BDAu,     0x4BEBu,     0x4BFBu,     0x4C0Bu,     0x4C1Bu,     0x4C2Bu,     0x4C3Bu,
    0x4C4Bu,
};

static uint32_t fx_z63_log_curve_hit_counts[Z63_LOG_TYPE_COUNT];
static uint32_t fx_z63_log_curve_copy_counts[Z63_LOG_TYPE_COUNT];
typedef struct {
    uint32_t len_hits;
    uint32_t payload_writes;
} z63_log_colr_counts_t;
static z63_log_colr_counts_t fx_z63_log_colr_counts[Z63_LOG_TYPE_COUNT];

uint32_t fx_z63_log_curve_hits(uint32_t type)
{
    return type < Z63_LOG_TYPE_COUNT ? fx_z63_log_curve_hit_counts[type] : 0u;
}

uint32_t fx_z63_log_curve_copies(uint32_t type)
{
    return type < Z63_LOG_TYPE_COUNT ? fx_z63_log_curve_copy_counts[type] : 0u;
}

uint32_t fx_z63_log_colr_len_hits(uint32_t type)
{
    return type < Z63_LOG_TYPE_COUNT ? fx_z63_log_colr_counts[type].len_hits : 0u;
}

uint32_t fx_z63_log_colr_payload_writes(uint32_t type)
{
    return type < Z63_LOG_TYPE_COUNT ?
        fx_z63_log_colr_counts[type].payload_writes : 0u;
}

void fx_z63_log_curve_reset(void)
{
    for (uint32_t i = 0u; i < Z63_LOG_TYPE_COUNT; ++i) {
        fx_z63_log_curve_hit_counts[i] = 0u;
        fx_z63_log_curve_copy_counts[i] = 0u;
        fx_z63_log_colr_counts[i].len_hits = 0u;
        fx_z63_log_colr_counts[i].payload_writes = 0u;
    }
}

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
    s[8] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_NLG_A_ENTRY,     0x941467C3U, a64_b(Z63_VA_LOG3G10_NLG_A_ENTRY, cave_base + 0x280ULL)};
    s[9] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_NLG_B_ENTRY,     0x9414573BU, a64_b(Z63_VA_LOG3G10_NLG_B_ENTRY, cave_base + 0x2C0ULL)};
    s[10] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_COLR_LEN,       0xB40000E0U, a64_b(Z63_VA_LOG3G10_COLR_LEN, cave_base + 0x300ULL)};
    s[11] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_COLR_PAY,       0xF81E0FFEU, a64_b(Z63_VA_LOG3G10_COLR_PAY, cave_base + 0x380ULL)};
    /* The stock cave is RX: a live M1 probe cannot store its record there.
     * Keep 0x4111D12C stock until the record moves to a writable buffer. */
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

    /* LOG3G10_TONE @ +0x000
     * Both custom Logs ride the stock N-Log carrier (tone 2). Select this
     * cave's private template for that carrier; every other tone keeps the
     * exact stock CSEL so OFF/N-Log never reaches this cave. */
    {
        uint32_t br_stock;
        a64_init_buf(&b, w, LOG3G10_TONE);
        a64_emit(&b, a64_cmp_imm(8u, 2u));
        br_stock = a64_emit(&b, 0u);
        a64_buf_mov64(&b, 25u, LOG3G10_RWG_TPL);
        a64_emit_b(&b, Z63_VA_LOG3G10_TONE_BACK);
        a64_patch_bcond_here(&b, br_stock, Z63_CC_NE);
        a64_emit(&b, a64_csel_x(25u, 11u, 9u, Z63_CC_EQ));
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
        /* The stock selector is cfg[+0x31] (1 = N-Log), not the PictureControl
         * id; only the N-Log carrier gets the custom rows. */
        a64_emit(&b, a64_ldr_x(8u, 0u, 0x98u));
        a64_emit(&b, a64_ldrb(9u, 8u, 0x31u));
        a64_emit(&b, a64_cmp_imm(9u, 1u));
        br_orig = a64_emit(&b, 0u);
        a64_emit(&b, a64_sub_imm(31u, 31u, 0x20u, 1u));
        a64_emit(&b, a64_stp_off(30u, 19u, 31u, 0));
        a64_emit(&b, a64_stp_off(20u, 21u, 31u, 0x10));
        a64_emit(&b, a64_mov_reg(19u, 0u, 1u));
        a64_emit(&b, a64_ldr_x(20u, 19u, 0x50u));
        a64_buf_mov64(&b, 21u, LOG3G10_CURVE_TBL);
        a64_buf_mov64(&b, 9u, (uint64_t)(uintptr_t)&fx_z63_log_curve_hit_counts[type]);
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
        for (i = 0u; i < 6u; i++) {
            a64_emit(&b, a64_movz(9u, k_curve_slots[i], 0u, 1u));
            a64_emit(&b, a64_add_reg(0u, 20u, 9u, 1u));
            a64_emit(&b, a64_mov_reg(1u, 21u, 1u));
            a64_emit(&b, a64_movz(2u, 0x1CAu, 0u, 0u));
            a64_emit_bl(&b, Z63_VA_LOG3G10_MEMCPY);
        }
        a64_buf_mov64(&b, 9u, (uint64_t)(uintptr_t)&fx_z63_log_curve_copy_counts[type]);
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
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

    /* LOG3G10_NLG_A / NLG_B @ +0x280 / +0x2C0: the seventh slot (+0x16a2)
     * copy takes the custom row when the caller computed the stock N-Log row. */
    {
        for (uint32_t nlg = 0u; nlg < 2u; nlg++) {
            const uint64_t at = nlg ? LOG3G10_NLG_B : LOG3G10_NLG_A;
            const uint32_t off = (uint32_t)(at - LOG3G10_CAVE_BASE);
            a64_init_buf(&b, w, at);
            a64_emit(&b, a64_ldr_lit(16u, at + 0x00u, at + 0x18u));
            a64_emit(&b, a64_cmp_x_reg(1u, 16u));
            a64_emit_bcond(&b, Z63_CC_NE, Z63_VA_LOG3G10_MEMCPY);
            a64_emit(&b, a64_ldr_lit(1u, at + 0x0Cu, at + 0x20u));
            a64_emit_b(&b, Z63_VA_LOG3G10_MEMCPY);
            a64_flush_buf(&b, cave, off);
            const uint64_t lits[2] = {Z63_VA_LOG3G10_NLG_ROW1, LOG3G10_CURVE_TBL};
            for (uint32_t j = 0u; j < 16u; j++)
                cave[off + 0x18u + j] = (uint8_t)(lits[j >> 3] >> (8u * (j & 7u)));
        }
    }

    /* LOG3G10_COLR_LEN @ +0x300
     * The recorded H.265 hvc1 sample description gets an explicit nclc box
     * with primaries/transfer/matrix = unspecified (2) instead of BT.709.
     * Only the private PictureControl ids installed above take this path. */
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
        a64_emit(&b, a64_ldr_lit(9u, a64_pc(&b), LOG3G10_COLR_COUNT_LIT));
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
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

    /* LOG3G10_COLR_PAY @ +0x380: "nclc", primaries/transfer/matrix = 2. */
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
        a64_emit(&b, a64_ldr_lit(9u, a64_pc(&b), LOG3G10_COLR_COUNT_LIT));
        a64_emit(&b, a64_ldr_w(10u, 9u, 4u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 4u));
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
    {
        const uint64_t counts =
            (uint64_t)(uintptr_t)&fx_z63_log_colr_counts[type];
        for (uint32_t j = 0u; j < 8u; j++)
            cave[0x510u + j] = (uint8_t)(counts >> (8u * j));
    }

    /* LOG3G10_GAMUT @ +0x540 (dormant host-test bytes): record-only probe on the M1 colour-matrix
     * producer. It finishes the stock movk, stores the live cfg pointer,
     * the N-Log flag (w12) and the gamut row index (w14) into the cave, bumps
     * the hit counter, and rejoins stock at 0x4111D130. The two scratches
     * are rebuilt to their exact stock values before the rejoin: x13 is the
     * constant gamut base 0xA029E8E06 (0x4111D114..0x4111D12C) and w3 is 3
     * (0x4111D11C mov w3,#3, read only by the csel at 0x4111D124). Every
     * register and the frame are therefore bit-identical to the stock path at
     * 0x4111D130; none of these instructions touches NZCV. */
    {
        a64_init_buf(&b, w, LOG3G10_GAMUT);
        a64_emit(&b, a64_movk(13u, 0u, 48u, 1u));
        a64_emit(&b, a64_ldr_lit(3u, LOG3G10_GAMUT + 0x04u, LOG3G10_GAMUT + 0x40u));
        a64_emit(&b, a64_str_w(12u, 3u, 4u));
        a64_emit(&b, a64_str_w(14u, 3u, 8u));
        a64_emit(&b, a64_str_x(8u, 3u, 16u));
        a64_emit(&b, a64_ldr_w(13u, 3u, 0u));
        a64_emit(&b, a64_add_imm(13u, 13u, 1u, 0u));
        a64_emit(&b, a64_str_w(13u, 3u, 0u));
        a64_emit(&b, a64_movz(13u, 0x8E06u, 0u, 1u));
        a64_emit(&b, a64_movk(13u, 0x29Eu, 16u, 1u));
        a64_emit(&b, a64_movk(13u, 0xAu, 32u, 1u));
        a64_emit(&b, a64_movk(13u, 0u, 48u, 1u));
        a64_emit(&b, a64_movz(3u, 3u, 0u, 0u));
        a64_emit_b(&b, Z63_VA_LOG3G10_GAMUT_BACK);
        a64_flush_buf(&b, cave, 0x540u);
        const uint64_t lit = LOG3G10_GAMUT_ST;
        for (uint32_t j = 0u; j < 8u; j++)
            cave[0x580u + j] = (uint8_t)(lit >> (8u * j));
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
    fx_z63_log_curve_reset();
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

int z63_log_type_apply_custom_curve_for_type_io(const z63_mem_io_t *io,
                                               uint32_t type,
                                               const uint16_t curve[229])
{
    static const char k_custom_name[11] = "3D LUT";
    return apply_log_type_io(io, type, curve, k_custom_name, 1);
}

int z63_log_type_apply_custom_curve_io(const z63_mem_io_t *io,
                                       const uint16_t curve[229])
{
    return z63_log_type_apply_custom_curve_for_type_io(io,
                                                       Z63_LOG_TYPE_SLOG3,
                                                       curve);
}

int z63_log_type_restore_custom_io(const z63_mem_io_t *io, uint32_t type)
{
    return apply_log_type_io(io, type, NULL, NULL, 1);
}

int z63_log_type_apply_custom_named_io(const z63_mem_io_t *io, uint32_t type,
                                       const uint16_t curve[229],
                                       const char *name)
{
    char safe[12];
    if (!curve)
        return Z63_LOG3G10_ERR_PREIMAGE;
    memset(safe, 0, sizeof(safe));
    if (name != NULL) {
        for (uint32_t i = 0u; i < 11u && name[i]; ++i)
            safe[i] = name[i];
    }
    return apply_log_type_io(io, type, curve, name != NULL ? safe : NULL, 1);
}

int z63_log_type_snapshot_io(const z63_mem_io_t *io, z63_log_snapshot_t *out)
{
    z63_a64_word_slot_t slots[LOG3G10_SLOT_COUNT];
    if (!io || !io->read32 || !out)
        return Z63_LOG3G10_ERR_PREIMAGE;
    fill_log_type_slots(slots, LOG3G10_CAVE_BASE);
    for (uint32_t i = 0u; i < LOG3G10_SLOT_COUNT; ++i)
        out->slot[i] = io->read32(io->ctx, slots[i].va);
    if (z63_a64_read_bytes(io, LOG3G10_CAVE_BASE, out->cave[0],
                           Z63_LOG3G10_CAVE_SIZE) != 0 ||
        z63_a64_read_bytes(io, SLOG3_CAVE_BASE, out->cave[1],
                           Z63_LOG3G10_CAVE_SIZE) != 0)
        return Z63_LOG3G10_ERR_PREIMAGE;
    return 0;
}

int z63_log_type_rollback_io(const z63_mem_io_t *io,
                             const z63_log_snapshot_t *snapshot)
{
    z63_a64_word_slot_t slots[LOG3G10_SLOT_COUNT];
    if (!io || !snapshot || !io->read32 || !io->patch32 || !io->patch_block)
        return Z63_LOG3G10_ERR_PREIMAGE;
    fill_log_type_slots(slots, LOG3G10_CAVE_BASE);
    if (io->writable) {
        for (uint32_t i = 0u; i < LOG3G10_SLOT_COUNT; ++i)
            if (!io->writable(io->ctx, slots[i].va, 4u))
                return Z63_LOG3G10_ERR_MAPPING;
        if (!io->writable(io->ctx, LOG3G10_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE) ||
            !io->writable(io->ctx, SLOG3_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE))
            return Z63_LOG3G10_ERR_MAPPING;
    }
    int cave0 = write_cave_at(io, LOG3G10_CAVE_BASE, snapshot->cave[0]);
    int cave1 = write_cave_at(io, SLOG3_CAVE_BASE, snapshot->cave[1]);
    int slot = write_slot_words(io, slots, snapshot->slot, LOG3G10_SLOT_COUNT);
    if (cave0 != 0 || cave1 != 0 || slot != 0)
        return Z63_LOG3G10_ERR_ROLLBACK;
    return cave_matches_at(io, LOG3G10_CAVE_BASE, snapshot->cave[0]) &&
           cave_matches_at(io, SLOG3_CAVE_BASE, snapshot->cave[1])
               ? 0 : Z63_LOG3G10_ERR_ROLLBACK;
}

int z63_log_type_verify_slots_io(const z63_mem_io_t *io, uint32_t type)
{
    z63_a64_word_slot_t slots[LOG3G10_SLOT_COUNT];
    if (!io || !io->read32 || type >= Z63_LOG_TYPE_COUNT)
        return Z63_LOG3G10_ERR_PREIMAGE;
    fill_log_type_slots(slots, type == Z63_LOG_TYPE_NLOG
                                   ? LOG3G10_CAVE_BASE : cave_for_type(type));
    int state = z63_a64_inspect_slots(io, slots, LOG3G10_SLOT_COUNT);
    if (type == Z63_LOG_TYPE_NLOG)
        return state == 0 ? 0 : Z63_LOG3G10_ERR_PREIMAGE;
    return state == 1 ? 0 : Z63_LOG3G10_ERR_PREIMAGE;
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

static int read_i16_row(const z63_mem_io_t *io, uint64_t va, int16_t row[9])
{
    uint8_t raw[18];
    if (z63_a64_read_bytes(io, va, raw, (uint32_t)sizeof(raw)) != 0)
        return -1;
    for (uint32_t i = 0u; i < 9u; i++)
        row[i] = (int16_t)(uint16_t)((uint16_t)raw[2u * i] |
                                     ((uint16_t)raw[2u * i + 1u] << 8));
    return 0;
}

static void sum_row(const int16_t row[9], int32_t rsum[3], int32_t csum[3])
{
    for (uint32_t i = 0u; i < 3u; i++) {
        rsum[i] = (int32_t)row[3u * i] + (int32_t)row[3u * i + 1u] +
                  (int32_t)row[3u * i + 2u];
        csum[i] = (int32_t)row[i] + (int32_t)row[i + 3u] + (int32_t)row[i + 6u];
    }
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int z63_log_gamut_probe_io(const z63_mem_io_t *io, z63_log_gamut_probe_t *out)
{
    static const z63_log_gamut_probe_t k_zero;
    uint32_t active_type = Z63_LOG_TYPE_NLOG;
    uint64_t base = 0u;
    uint8_t st[24], cfg[0x128];

    if (!io || !io->read32 || !out)
        return -1;
    *out = k_zero;
    for (uint32_t r = 0u; r < Z63_LOG_GAMUT_ROWS; r++) {
        if (read_i16_row(io, Z63_VA_LOG3G10_GAMUT_BASE + r * 0x12u,
                         out->gamut[r]) != 0)
            return -1;
        sum_row(out->gamut[r], out->gamut_rsum[r], out->gamut_csum[r]);
    }
    for (uint32_t g = 0u; g < Z63_LOG_GAIN_ENTRIES; g++) {
        uint8_t raw[2];
        if (z63_a64_read_bytes(io, Z63_VA_LOG3G10_GAIN_BASE + 2u * g, raw,
                               2u) != 0)
            return -1;
        out->gain[g] = (int16_t)(uint16_t)((uint16_t)raw[0] | ((uint16_t)raw[1] << 8));
    }
    if (inspect_log_slots(io, &active_type, &base) <= 0)
        return -1;
    if (z63_a64_read_bytes(io, base + 0x7D0u, st, (uint32_t)sizeof(st)) != 0)
        return -1;
    out->hits = le32(st);
    out->nlog_flag = le32(st + 4u);
    out->gamut_idx = le32(st + 8u);
    out->cfg_va = (uint64_t)le32(st + 16u) | ((uint64_t)le32(st + 20u) << 32);
    if (out->hits == 0u || out->cfg_va < 0xA00000000ULL ||
        out->cfg_va >= 0xA40000000ULL)
        return -1;
    if (z63_a64_read_bytes(io, out->cfg_va, cfg, (uint32_t)sizeof(cfg)) != 0)
        return -1;
    /* Stock index math at 0x4111CD7C..0x4111CDAC: the CCT row is selected by
     * (cfg[+0x3c] - base) & 0xff, clamped to 10, with base 0x7a only when
     * both cfg[+0x106] and cfg[+0x107] are set. */
    const uint32_t bias = (cfg[0x106u] != 0u && cfg[0x107u] != 0u) ? 0x7au : 0x7fu;
    uint32_t cct_idx = (le32(cfg + 0x3cu) - bias) & 0xFFu;
    out->cct_idx = cct_idx < 10u ? cct_idx : 10u;
    out->cct_scale = (uint32_t)(uint16_t)((uint16_t)cfg[0x126u] |
                                          ((uint16_t)cfg[0x127u] << 8));
    out->gain_idx = le32(cfg + 0xbcu);
    if (read_i16_row(io, Z63_VA_LOG3G10_CCT_BASE + out->cct_idx * 0x12u,
                     out->cct) != 0)
        return -1;
    sum_row(out->cct, out->cct_rsum, out->cct_csum);
    return 0;
}
