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
#define LOG3G10_CURVE_TBL12 (LOG3G10_CAVE_BASE + 0x320ULL) /* 12-bit ROW0>>3 for NLG_A/B */
#define LOG3G10_GAMUT      (LOG3G10_CAVE_BASE + 0x540ULL)
#define LOG3G10_GAMUT_ST   (LOG3G10_CAVE_BASE + 0x7D0ULL) /* M1 probe record */
#define LOG3G10_CURVE_TBL  (LOG3G10_CAVE_BASE + 0x600ULL)

#define LOG3G10_SLOT_COUNT 3u
_Static_assert(LOG3G10_SLOT_COUNT == Z63_LOG_SLOT_COUNT,
               "Log slot count ABI");

/* 229-point RED Log3G10 Q15 LUT evaluated at C2.01's real N-Log linear nodes
 * (inverted from live RAM ROW0 0xA029E93CC: 0x1000..0x7FE0, 0..+6.36 stops). */
const uint16_t fx_z63_log3g10_curve[229] = {
    0x0BCFu, 0x0C0Bu, 0x0C5Fu, 0x0CB0u, 0x0D01u, 0x0D4Cu, 0x0D96u, 0x0DE1u, 0x0E2Eu, 0x0EB0u, 0x0F34u, 0x0FB8u,
    0x103Du, 0x111Fu, 0x1201u, 0x12C7u, 0x138Du, 0x14EEu, 0x162Bu, 0x174Bu, 0x1854u, 0x1949u, 0x1A2Bu, 0x1B00u,
    0x1BC6u, 0x1C80u, 0x1D32u, 0x1DD9u, 0x1E78u, 0x1FA0u, 0x20AFu, 0x21A8u, 0x2290u, 0x2368u, 0x2432u, 0x24F0u,
    0x25A4u, 0x26EEu, 0x281Au, 0x292Cu, 0x2A29u, 0x2B13u, 0x2BEDu, 0x2CB9u, 0x2D78u, 0x2E2Du, 0x2ED8u, 0x2F7Au,
    0x3015u, 0x30A9u, 0x3135u, 0x31BCu, 0x323Eu, 0x32BBu, 0x3334u, 0x33A7u, 0x3417u, 0x3483u, 0x34EBu, 0x3551u,
    0x35B3u, 0x366Fu, 0x3720u, 0x37C8u, 0x3868u, 0x3900u, 0x3992u, 0x3A1Du, 0x3AA2u, 0x3B23u, 0x3B9Eu, 0x3C15u,
    0x3C87u, 0x3CF6u, 0x3D61u, 0x3DC9u, 0x3E2Du, 0x3EEDu, 0x3FA2u, 0x404Eu, 0x40F1u, 0x418Cu, 0x4221u, 0x42AEu,
    0x4336u, 0x43B9u, 0x4437u, 0x44B0u, 0x4524u, 0x4595u, 0x4602u, 0x466Cu, 0x46D2u, 0x4795u, 0x484Eu, 0x48FDu,
    0x49A3u, 0x4A41u, 0x4AD8u, 0x4B69u, 0x4BF4u, 0x4C79u, 0x4CF9u, 0x4D75u, 0x4DECu, 0x4E5Fu, 0x4ECEu, 0x4F3Au,
    0x4FA3u, 0x5009u, 0x506Bu, 0x50CAu, 0x5128u, 0x5183u, 0x51DCu, 0x5232u, 0x5286u, 0x52D8u, 0x5329u, 0x5378u,
    0x53C4u, 0x540Fu, 0x5459u, 0x54A2u, 0x54E8u, 0x552Du, 0x5572u, 0x55B5u, 0x55F6u, 0x5636u, 0x5675u, 0x56B4u,
    0x56F1u, 0x572Du, 0x5768u, 0x57A2u, 0x57DCu, 0x5814u, 0x584Bu, 0x5882u, 0x58B8u, 0x58EEu, 0x5922u, 0x5956u,
    0x5988u, 0x59BBu, 0x59ECu, 0x5A1Du, 0x5A4Eu, 0x5A7Eu, 0x5AADu, 0x5ADBu, 0x5B09u, 0x5B37u, 0x5B63u, 0x5B8Fu,
    0x5BBCu, 0x5BE7u, 0x5C12u, 0x5C3Cu, 0x5C66u, 0x5C8Fu, 0x5CB9u, 0x5CE1u, 0x5D09u, 0x5D31u, 0x5D58u, 0x5D80u,
    0x5DA6u, 0x5DCCu, 0x5DF2u, 0x5E18u, 0x5E3Du, 0x5E62u, 0x5E86u, 0x5EABu, 0x5ECFu, 0x5EF2u, 0x5F15u, 0x5F38u,
    0x5F5Bu, 0x5F7Du, 0x5F9Fu, 0x5FC1u, 0x5FE2u, 0x6003u, 0x6024u, 0x6045u, 0x6065u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u, 0x6075u,
    0x6075u
};

/* 229-point Sony S-Log3 Q15 LUT evaluated at C2.01's real N-Log linear nodes
 * (inverted from live RAM ROW0 0xA029E93CC: 0x1000..0x7FE0, 0..+6.36 stops). */
const uint16_t fx_z63_slog3_curve[229] = {
    0x0BFEu, 0x0C41u, 0x0CA3u, 0x0D03u, 0x0D66u, 0x0DC4u, 0x0E24u, 0x0E86u, 0x0EEDu, 0x0FA2u, 0x1061u, 0x1127u,
    0x11F8u, 0x1370u, 0x1505u, 0x163Du, 0x175Cu, 0x1951u, 0x1B09u, 0x1C90u, 0x1DF3u, 0x1F36u, 0x205Du, 0x2170u,
    0x226Du, 0x235Bu, 0x243Bu, 0x250Du, 0x25D4u, 0x2744u, 0x2892u, 0x29C4u, 0x2ADEu, 0x2BE4u, 0x2CD9u, 0x2DBDu,
    0x2E94u, 0x301Fu, 0x3184u, 0x32C9u, 0x33F4u, 0x3508u, 0x3608u, 0x36F7u, 0x37D7u, 0x38AAu, 0x3973u, 0x3A2Fu,
    0x3AE3u, 0x3B8Fu, 0x3C33u, 0x3CD0u, 0x3D66u, 0x3DF8u, 0x3E83u, 0x3F09u, 0x3F8Au, 0x4007u, 0x4080u, 0x40F6u,
    0x4167u, 0x423Fu, 0x430Cu, 0x43CEu, 0x4486u, 0x4536u, 0x45DDu, 0x467Eu, 0x4717u, 0x47AAu, 0x4838u, 0x48C0u,
    0x4944u, 0x49C3u, 0x4A3Eu, 0x4AB5u, 0x4B28u, 0x4C05u, 0x4CD4u, 0x4D99u, 0x4E54u, 0x4F06u, 0x4FB0u, 0x5052u,
    0x50EEu, 0x5184u, 0x5213u, 0x529Eu, 0x5323u, 0x53A4u, 0x5420u, 0x549Au, 0x550Eu, 0x55EEu, 0x56C1u, 0x5789u,
    0x5847u, 0x58FCu, 0x59A8u, 0x5A4Eu, 0x5AECu, 0x5B84u, 0x5C17u, 0x5CA4u, 0x5D2Cu, 0x5DAFu, 0x5E2Fu, 0x5EAAu,
    0x5F21u, 0x5F95u, 0x6006u, 0x6073u, 0x60DDu, 0x6146u, 0x61ABu, 0x620Du, 0x626Du, 0x62CBu, 0x6327u, 0x6381u,
    0x63D8u, 0x642Eu, 0x6482u, 0x64D5u, 0x6525u, 0x6574u, 0x65C2u, 0x660Eu, 0x6659u, 0x66A3u, 0x66EAu, 0x6732u,
    0x6777u, 0x67BCu, 0x67FFu, 0x6842u, 0x6883u, 0x68C4u, 0x6902u, 0x6941u, 0x697Eu, 0x69BCu, 0x69F7u, 0x6A32u,
    0x6A6Cu, 0x6AA5u, 0x6ADEu, 0x6B16u, 0x6B4Du, 0x6B84u, 0x6BB9u, 0x6BEEu, 0x6C23u, 0x6C57u, 0x6C89u, 0x6CBCu,
    0x6CEFu, 0x6D20u, 0x6D51u, 0x6D81u, 0x6DB1u, 0x6DE0u, 0x6E0Fu, 0x6E3Du, 0x6E6Bu, 0x6E99u, 0x6EC5u, 0x6EF2u,
    0x6F1Eu, 0x6F4Au, 0x6F75u, 0x6FA0u, 0x6FCAu, 0x6FF4u, 0x701Du, 0x7047u, 0x7070u, 0x7098u, 0x70C0u, 0x70E8u,
    0x7110u, 0x7137u, 0x715Eu, 0x7184u, 0x71AAu, 0x71D0u, 0x71F6u, 0x721Bu, 0x7240u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u, 0x7252u,
    0x7252u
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
    /* All three sites are stock `bl memcpy` instructions inside the curve
     * producer and its two callers. They MUST be patched with `a64_bl` (never
     * `a64_b`) so x30 holds site+4 when each trampoline tail-branches to
     * memcpy; using `a64_b` leaves x30 pointing before the call and loops
     * infinitely on the first recorded frame. */
    s[0] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_RGB_COPY,    0x941450BCU, a64_bl(Z63_VA_LOG3G10_RGB_COPY,    cave_base + 0x180ULL)};
    s[1] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_NLG_A_ENTRY, 0x941467C3U, a64_bl(Z63_VA_LOG3G10_NLG_A_ENTRY, cave_base + 0x280ULL)};
    s[2] = (z63_a64_word_slot_t){Z63_VA_LOG3G10_NLG_B_ENTRY, 0x9414573BU, a64_bl(Z63_VA_LOG3G10_NLG_B_ENTRY, cave_base + 0x2C0ULL)};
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
    const uint16_t *curve = curve_override ? curve_override :
                            (type == 1u ? fx_z63_slog3_curve : fx_z63_log3g10_curve);
    (void)io;
    (void)name_override;
    if (type != 1u && type != 2u)
        return -1;

    for (i = 0u; i < Z63_LOG3G10_CAVE_SIZE; i++)
        cave[i] = 0u;

    /* 229-point Q15 curve table @ +0x600 (ROW0..2), and 12-bit (>>3) @ +0x320 (NLG_ROW1) */
    for (i = 0u; i < 229u; i++) {
        uint16_t v15 = curve[i];
        uint16_t v12 = (uint16_t)(v15 >> 3);
        cave[0x600u + i * 2u + 0u] = (uint8_t)(v15 & 0xFFu);
        cave[0x600u + i * 2u + 1u] = (uint8_t)(v15 >> 8);
        cave[0x320u + i * 2u + 0u] = (uint8_t)(v12 & 0xFFu);
        cave[0x320u + i * 2u + 1u] = (uint8_t)(v12 >> 8);
    }

    /* LOG3G10_CURVE @ +0x180 (called via `bl` from 0x411272D0 inside
     * 0x41127250). When x1 == stock N-Log row 0 (0xA029E93CC), redirect all
     * six copies (x1 now, plus x22/x19/x20 used at 0x411272D8..0x4112739C)
     * to the custom 229-point table at +0x600, bump the Port BSS counters,
     * and tail-branch to memcpy. Non-N-Log rows fall straight through to
     * memcpy with every register intact. */
    {
        const uint64_t lits[4] = {
            Z63_VA_LOG3G10_NLOG_ROW0,
            LOG3G10_CURVE_TBL,
            (uint64_t)(uintptr_t)&fx_z63_log_curve_hit_counts[type],
            (uint64_t)(uintptr_t)&fx_z63_log_curve_copy_counts[type],
        };
        a64_init_buf(&b, w, LOG3G10_CURVE);
        a64_emit(&b, a64_ldr_lit(16u, a64_pc(&b), LOG3G10_CURVE + 0x40u));
        a64_emit(&b, a64_cmp_x_reg(1u, 16u));
        a64_emit_bcond(&b, Z63_CC_NE, Z63_VA_LOG3G10_MEMCPY);
        a64_emit(&b, a64_ldr_lit(1u, a64_pc(&b), LOG3G10_CURVE + 0x48u));
        a64_emit(&b, a64_mov_reg(22u, 1u, 1u));
        a64_emit(&b, a64_mov_reg(19u, 1u, 1u));
        a64_emit(&b, a64_mov_reg(20u, 1u, 1u));
        a64_emit(&b, a64_ldr_lit(9u, a64_pc(&b), LOG3G10_CURVE + 0x50u));
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
        a64_emit(&b, a64_ldr_lit(9u, a64_pc(&b), LOG3G10_CURVE + 0x58u));
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
        a64_emit_b(&b, Z63_VA_LOG3G10_MEMCPY);
        a64_flush_buf(&b, cave, 0x180u);
        for (uint32_t j = 0u; j < (uint32_t)sizeof(lits); j++)
            cave[0x180u + 0x40u + j] = (uint8_t)(lits[j >> 3] >> (8u * (j & 7u)));
    }

    /* LOG3G10_NLG_A / NLG_B @ +0x280 / +0x2C0 (called via `bl` from
     * 0x411216B4 / 0x411258D4): swap the seventh slot (+0x16a2) copy when
     * the caller computed the stock N-Log row 1 (0xA029EA808). */
    {
        for (uint32_t nlg = 0u; nlg < 2u; nlg++) {
            const uint64_t at = nlg ? LOG3G10_NLG_B : LOG3G10_NLG_A;
            const uint32_t off = (uint32_t)(at - LOG3G10_CAVE_BASE);
            a64_init_buf(&b, w, at);
            a64_emit(&b, a64_ldr_lit(16u, a64_pc(&b), at + 0x18u));
            a64_emit(&b, a64_cmp_x_reg(1u, 16u));
            a64_emit_bcond(&b, Z63_CC_NE, Z63_VA_LOG3G10_MEMCPY);
            a64_emit(&b, a64_ldr_lit(1u, a64_pc(&b), at + 0x20u));
            a64_emit_b(&b, Z63_VA_LOG3G10_MEMCPY);
            a64_flush_buf(&b, cave, off);
            const uint64_t lits[2] = {Z63_VA_LOG3G10_NLG_ROW1, LOG3G10_CURVE_TBL12};
            for (uint32_t j = 0u; j < 16u; j++)
                cave[off + 0x18u + j] = (uint8_t)(lits[j >> 3] >> (8u * (j & 7u)));
        }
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

extern void fx_z63_log_pipeline_trace(uint32_t op, uint32_t type,
                                      int32_t rc, uint32_t detail) __attribute__((weak));

static void log_trace(uint32_t op, uint32_t type, int32_t rc, uint32_t detail)
{
    if (fx_z63_log_pipeline_trace)
        fx_z63_log_pipeline_trace(op, type, rc, detail);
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
        type >= Z63_LOG_TYPE_COUNT) {
        log_trace(4u, type, Z63_LOG3G10_ERR_PREIMAGE, 0x00010000u);
        return Z63_LOG3G10_ERR_PREIMAGE;
    }
    fx_z63_log_curve_reset();
    int slot_state = inspect_log_slots(io, &active_type, &active_base);
    if (slot_state < 0) {
        log_trace(4u, type, Z63_LOG3G10_ERR_PREIMAGE, 0x00020000u);
        return Z63_LOG3G10_ERR_PREIMAGE;
    }
    if (type == Z63_LOG_TYPE_NLOG && slot_state == 0) {
        if (!force)
            return 0;
        if (io->writable &&
            (!io->writable(io->ctx, LOG3G10_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE) ||
             !io->writable(io->ctx, SLOG3_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE))) {
            log_trace(4u, type, Z63_LOG3G10_ERR_MAPPING, 0x00030000u);
            return Z63_LOG3G10_ERR_MAPPING;
        }
        int zero0 = z63_a64_zero_range(io, LOG3G10_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        int zero1 = z63_a64_zero_range(io, SLOG3_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        int rc0 = (zero0 && zero1) ? 0 : Z63_LOG3G10_ERR_IO;
        log_trace(rc0 ? 4u : 2u, type, rc0, 0x00040000u);
        return rc0;
    }
    fill_log_type_slots(slots, slot_state ? active_base : LOG3G10_CAVE_BASE);
    if (type == Z63_LOG_TYPE_NLOG && slot_state == 0)
        return 0;

    if (io->writable) {
        if (type == Z63_LOG_TYPE_NLOG) {
            if (!io->writable(io->ctx, LOG3G10_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE) ||
                !io->writable(io->ctx, SLOG3_CAVE_BASE, Z63_LOG3G10_CAVE_SIZE)) {
                log_trace(4u, type, Z63_LOG3G10_ERR_MAPPING, 0x00050000u);
                return Z63_LOG3G10_ERR_MAPPING;
            }
        } else if (!io->writable(io->ctx, cave_for_type(type), Z63_LOG3G10_CAVE_SIZE)) {
            log_trace(4u, type, Z63_LOG3G10_ERR_MAPPING,
                      0x00060000u | (uint32_t)(cave_for_type(type) & 0xffffu));
            return Z63_LOG3G10_ERR_MAPPING;
        }
        for (uint32_t i = 0u; i < LOG3G10_SLOT_COUNT; i++) {
            if (!io->writable(io->ctx, slots[i].va, 4u)) {
                log_trace(4u, type, Z63_LOG3G10_ERR_MAPPING, 0x00070000u | i);
                return Z63_LOG3G10_ERR_MAPPING;
            }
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
                               Z63_LOG3G10_CAVE_SIZE) != 0) {
            log_trace(4u, type, Z63_LOG3G10_ERR_PREIMAGE, 0x00080000u);
            return Z63_LOG3G10_ERR_PREIMAGE;
        }
        fill_log_type_slots(slots, LOG3G10_CAVE_BASE);
        if (z63_a64_write_slots(io, slots, LOG3G10_SLOT_COUNT, 0) != 0) {
            (void)write_slot_words(io, slots, original_slots, LOG3G10_SLOT_COUNT);
            log_trace(4u, type, Z63_LOG3G10_ERR_IO, 0x00090000u);
            return Z63_LOG3G10_ERR_IO;
        }
        int zero0 = z63_a64_zero_range(io, LOG3G10_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        int zero1 = z63_a64_zero_range(io, SLOG3_CAVE_BASE,
                                       Z63_LOG3G10_CAVE_SIZE) == 0;
        if (zero0 && zero1) {
            log_trace(2u, type, 0, 0x000a0000u | (uint32_t)(active_base & 0xffffu));
            return 0;
        }
        int restore0 = write_cave_at(io, LOG3G10_CAVE_BASE,
                                     LOG3G10_CAVE_BASE == active_base ?
                                         original_cave : other_cave) == 0;
        int restore1 = write_cave_at(io, SLOG3_CAVE_BASE,
                                     SLOG3_CAVE_BASE == active_base ?
                                         original_cave : other_cave) == 0;
        int rcr = (restore0 && restore1) ? Z63_LOG3G10_ERR_IO :
                                           Z63_LOG3G10_ERR_ROLLBACK;
        log_trace(4u, type, rcr, 0x000b0000u);
        return rcr;
    }

    uint64_t target = cave_for_type(type);
    if (z63_a64_read_bytes(io, target, original_cave,
                           Z63_LOG3G10_CAVE_SIZE) != 0 ||
        build_log_type_cave(io, type, target, cave, curve_override,
                            name_override) != 0) {
        log_trace(4u, type, Z63_LOG3G10_ERR_PREIMAGE,
                  0x000c0000u | (uint32_t)(target & 0xffffu));
        return Z63_LOG3G10_ERR_PREIMAGE;
    }
    if (!cave_matches_at(io, target, cave) &&
        write_cave_at(io, target, cave) != 0) {
        log_trace(7u, type, Z63_LOG3G10_ERR_IO,
                  0x000d0000u | (uint32_t)(target & 0xffffu));
        return write_cave_at(io, target, original_cave) == 0
                   ? Z63_LOG3G10_ERR_IO : Z63_LOG3G10_ERR_ROLLBACK;
    }
    fill_log_type_slots(slots, target);
    if (z63_a64_write_slots(io, slots, LOG3G10_SLOT_COUNT, 1) == 0) {
        log_trace(3u, type, 0, 0x000e0000u | (uint32_t)(target & 0xffffu));
        return 0;
    }
    log_trace(4u, type, Z63_LOG3G10_ERR_IO,
              0x000f0000u | (uint32_t)(target & 0xffffu));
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
