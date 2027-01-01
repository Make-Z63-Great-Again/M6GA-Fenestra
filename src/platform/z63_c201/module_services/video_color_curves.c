/* camera.video.color v2 built-in 229-pt curves and dual-cave / 3-slot backend.
 * Ported from origin/dev-all-features-20261224 sdk_services/z63_log_curve.c
 * and assets/log_preload.c. */
#include "video_color_internal.h"
#include "color_observe.h"

/* ------------------------------------------------------------------ */
/* Built-in 229-point Q15 curves (EXPEED 7 linear input grid)          */
/* ------------------------------------------------------------------ */

static const uint16_t k_log3g10_curve[FX_Z63_LOG_CURVE_POINTS] = {
    0x0BB8u, 0x0C0Eu, 0x0C62u, 0x0CB4u, 0x0D04u, 0x0D52u, 0x0D9Eu, 0x0DE8u, 0x0E31u, 0x0EBDu, 0x0F44u, 0x0FC5u,
    0x1041u, 0x112Bu, 0x1206u, 0x12D2u, 0x1392u, 0x14F3u, 0x1631u, 0x1752u, 0x185Au, 0x194Fu, 0x1A32u, 0x1B06u,
    0x1BCDu, 0x1C88u, 0x1D39u, 0x1DE0u, 0x1E80u, 0x1FA8u, 0x20B7u, 0x21B1u, 0x2299u, 0x2371u, 0x243Bu, 0x24F9u,
    0x25ADu, 0x26F8u, 0x2824u, 0x2937u, 0x2A33u, 0x2B1Eu, 0x2BF8u, 0x2CC4u, 0x2D84u, 0x2E39u, 0x2EE4u, 0x2F87u,
    0x3021u, 0x30B5u, 0x3142u, 0x31C9u, 0x324Au, 0x32C7u, 0x333Fu, 0x33B2u, 0x3422u, 0x348Du, 0x34F5u, 0x355Au,
    0x35BCu, 0x3677u, 0x3728u, 0x37CFu, 0x386Eu, 0x3906u, 0x3996u, 0x3A21u, 0x3AA5u, 0x3B25u, 0x3B9Fu, 0x3C15u,
    0x3C87u, 0x3CF5u, 0x3D5Fu, 0x3DC6u, 0x3E29u, 0x3EE7u, 0x3F9Bu, 0x4045u, 0x40E6u, 0x4180u, 0x4212u, 0x429Eu,
    0x4325u, 0x43A5u, 0x4421u, 0x4498u, 0x450Bu, 0x457Au, 0x45E5u, 0x464Du, 0x46B1u, 0x4771u, 0x4826u, 0x48D1u,
    0x4974u, 0x4A0Fu, 0x4AA2u, 0x4B2Fu, 0x4BB6u, 0x4C38u, 0x4CB4u, 0x4D2Cu, 0x4D9Fu, 0x4E0Fu, 0x4E7Bu, 0x4EE3u,
    0x4F48u, 0x4FA9u, 0x5008u, 0x5064u, 0x50BEu, 0x5115u, 0x516Au, 0x51BDu, 0x520Du, 0x525Cu, 0x52A8u, 0x52F3u,
    0x533Cu, 0x5384u, 0x53CAu, 0x540Eu, 0x5451u, 0x5493u, 0x54D3u, 0x5512u, 0x5550u, 0x558Cu, 0x55C8u, 0x5602u,
    0x563Cu, 0x5674u, 0x56ABu, 0x56E2u, 0x5717u, 0x574Cu, 0x5780u, 0x57B3u, 0x57E5u, 0x5816u, 0x5847u, 0x5877u,
    0x58A6u, 0x58D5u, 0x5902u, 0x5930u, 0x595Cu, 0x5988u, 0x59B3u, 0x59DEu, 0x5A08u, 0x5A32u, 0x5A5Bu, 0x5A84u,
    0x5AACu, 0x5AD3u, 0x5AFAu, 0x5B21u, 0x5B47u, 0x5B6Du, 0x5B92u, 0x5BB7u, 0x5BDBu, 0x5BFFu, 0x5C23u, 0x5C46u,
    0x5C69u, 0x5C8Cu, 0x5CAEu, 0x5CCFu, 0x5CF1u, 0x5D12u, 0x5D32u, 0x5D53u, 0x5D73u, 0x5D93u, 0x5DB2u, 0x5DD1u,
    0x5DF0u, 0x5E0Eu, 0x5E2Du, 0x5E4Au, 0x5E68u, 0x5E85u, 0x5EA3u, 0x5EBFu, 0x5EDCu, 0x5EF8u, 0x5F14u, 0x5F30u,
    0x5F4Cu, 0x5F67u, 0x5F82u, 0x5F9Du, 0x5FB8u, 0x5FD2u, 0x5FEDu, 0x6007u, 0x6021u, 0x603Au, 0x6054u, 0x606Du,
    0x6086u, 0x60E8u, 0x6147u, 0x61A3u, 0x61FDu, 0x6255u, 0x62AAu, 0x62FDu, 0x634Du, 0x639Cu, 0x63E9u, 0x6434u,
    0x647Du, 0x64C5u, 0x650Bu, 0x6550u, 0x6593u, 0x6615u, 0x6692u, 0x670Au, 0x677Eu, 0x67EEu, 0x685Au, 0x68C3u,
    0x6928u
};

static const uint16_t k_slog3_curve[FX_Z63_LOG_CURVE_POINTS] = {
    0x0BE3u, 0x0C45u, 0x0CA6u, 0x0D08u, 0x0D6Au, 0x0DCBu, 0x0E2Du, 0x0E8Eu, 0x0EF0u, 0x0FB3u, 0x1077u, 0x113Au,
    0x11FDu, 0x1384u, 0x150Au, 0x164Cu, 0x1763u, 0x1958u, 0x1B10u, 0x1C98u, 0x1DFAu, 0x1F3Du, 0x2065u, 0x2178u,
    0x2276u, 0x2365u, 0x2444u, 0x2517u, 0x25DEu, 0x274Eu, 0x289Cu, 0x29CEu, 0x2AE9u, 0x2BEFu, 0x2CE3u, 0x2DC8u,
    0x2EA0u, 0x302Cu, 0x3191u, 0x32D6u, 0x3401u, 0x3514u, 0x3615u, 0x3704u, 0x37E5u, 0x38B9u, 0x3981u, 0x3A3Eu,
    0x3AF2u, 0x3B9Eu, 0x3C42u, 0x3CDFu, 0x3D75u, 0x3E06u, 0x3E90u, 0x3F16u, 0x3F97u, 0x4014u, 0x408Cu, 0x4101u,
    0x4172u, 0x424Au, 0x4316u, 0x43D7u, 0x448Eu, 0x453Du, 0x45E3u, 0x4683u, 0x471Bu, 0x47AEu, 0x483Au, 0x48C2u,
    0x4945u, 0x49C3u, 0x4A3Du, 0x4AB2u, 0x4B25u, 0x4BFFu, 0x4CCDu, 0x4D90u, 0x4E49u, 0x4EF9u, 0x4FA0u, 0x5041u,
    0x50DBu, 0x516Eu, 0x51FCu, 0x5284u, 0x5308u, 0x5387u, 0x5401u, 0x5478u, 0x54EBu, 0x55C6u, 0x5695u, 0x5759u,
    0x5812u, 0x58C3u, 0x596Cu, 0x5A0Du, 0x5AA7u, 0x5B3Bu, 0x5BC9u, 0x5C52u, 0x5CD6u, 0x5D55u, 0x5DD0u, 0x5E47u,
    0x5EBAu, 0x5F2Au, 0x5F96u, 0x5FFFu, 0x6066u, 0x60C9u, 0x612Au, 0x6188u, 0x61E4u, 0x623Eu, 0x6295u, 0x62EBu,
    0x633Eu, 0x6390u, 0x63DFu, 0x642Du, 0x647Au, 0x64C5u, 0x650Eu, 0x6556u, 0x659Du, 0x65E2u, 0x6626u, 0x6668u,
    0x66AAu, 0x66EAu, 0x6729u, 0x6767u, 0x67A4u, 0x67E0u, 0x681Bu, 0x6856u, 0x688Fu, 0x68C7u, 0x68FFu, 0x6935u,
    0x696Bu, 0x69A0u, 0x69D4u, 0x6A08u, 0x6A3Bu, 0x6A6Du, 0x6A9Eu, 0x6ACFu, 0x6AFFu, 0x6B2Fu, 0x6B5Eu, 0x6B8Cu,
    0x6BBAu, 0x6BE7u, 0x6C13u, 0x6C3Fu, 0x6C6Bu, 0x6C96u, 0x6CC0u, 0x6CEAu, 0x6D14u, 0x6D3Du, 0x6D66u, 0x6D8Eu,
    0x6DB5u, 0x6DDDu, 0x6E04u, 0x6E2Au, 0x6E50u, 0x6E76u, 0x6E9Bu, 0x6EC0u, 0x6EE5u, 0x6F09u, 0x6F2Cu, 0x6F50u,
    0x6F73u, 0x6F96u, 0x6FB8u, 0x6FDAu, 0x6FFCu, 0x701Eu, 0x703Fu, 0x7060u, 0x7080u, 0x70A1u, 0x70C1u, 0x70E1u,
    0x7100u, 0x711Fu, 0x713Eu, 0x715Du, 0x717Bu, 0x7199u, 0x71B7u, 0x71D5u, 0x71F2u, 0x7210u, 0x722Du, 0x7249u,
    0x7266u, 0x72D6u, 0x7342u, 0x73ACu, 0x7412u, 0x7476u, 0x74D7u, 0x7535u, 0x7591u, 0x75EBu, 0x7642u, 0x7698u,
    0x76ECu, 0x773Du, 0x778Du, 0x77DBu, 0x7828u, 0x78BCu, 0x794Bu, 0x79D4u, 0x7A58u, 0x7AD8u, 0x7B53u, 0x7BCBu,
    0x7C3Eu
};

static const uint16_t k_nlog_curve[FX_Z63_LOG_CURVE_POINTS] = {
    0x0FEBu, 0x103Bu, 0x1088u, 0x10D3u, 0x111Au, 0x1160u, 0x11A3u, 0x11E5u, 0x1224u, 0x129Fu, 0x1313u, 0x1382u,
    0x13ECu, 0x14B4u, 0x156Fu, 0x161Du, 0x16C1u, 0x17F0u, 0x1904u, 0x1A02u, 0x1AEEu, 0x1BCBu, 0x1C9Au, 0x1D5Fu,
    0x1E1Au, 0x1ECCu, 0x1F77u, 0x201Au, 0x20B8u, 0x21E2u, 0x22F8u, 0x23FFu, 0x24F7u, 0x25E3u, 0x26C4u, 0x279Bu,
    0x286Au, 0x29F0u, 0x2B5Bu, 0x2CB0u, 0x2DF2u, 0x2F23u, 0x3046u, 0x315Bu, 0x3265u, 0x3364u, 0x345Au, 0x3547u,
    0x362Cu, 0x3709u, 0x37E0u, 0x38B6u, 0x3983u, 0x3A47u, 0x3B03u, 0x3BB8u, 0x3C67u, 0x3D10u, 0x3DB3u, 0x3E50u,
    0x3EE9u, 0x400Cu, 0x411Fu, 0x4222u, 0x4319u, 0x4403u, 0x44E3u, 0x45B8u, 0x4685u, 0x4749u, 0x4805u, 0x48BBu,
    0x496Au, 0x4A12u, 0x4AB5u, 0x4B53u, 0x4BEBu, 0x4D0Eu, 0x4E21u, 0x4F25u, 0x501Bu, 0x5106u, 0x51E5u, 0x52BBu,
    0x5387u, 0x544Bu, 0x5508u, 0x55BDu, 0x566Cu, 0x5714u, 0x57B7u, 0x5855u, 0x58EDu, 0x5A11u, 0x5B23u, 0x5C27u,
    0x5D1Eu, 0x5E08u, 0x5EE8u, 0x5FBDu, 0x608Au, 0x614Eu, 0x620Au, 0x62BFu, 0x636Eu, 0x6417u, 0x64BAu, 0x6557u,
    0x65F0u, 0x6684u, 0x6713u, 0x679Eu, 0x6826u, 0x68A9u, 0x6929u, 0x69A6u, 0x6A20u, 0x6A97u, 0x6B0Au, 0x6B7Bu,
    0x6BEAu, 0x6C56u, 0x6CBFu, 0x6D27u, 0x6D8Cu, 0x6DEFu, 0x6E50u, 0x6EAFu, 0x6F0Du, 0x6F68u, 0x6FC2u, 0x701Au,
    0x7071u, 0x70C6u, 0x7119u, 0x716Bu, 0x71BCu, 0x720Bu, 0x725Au, 0x72A6u, 0x72F2u, 0x733Du, 0x7386u, 0x73CEu,
    0x7415u, 0x745Cu, 0x74A1u, 0x74E5u, 0x7528u, 0x756Au, 0x75ACu, 0x75ECu, 0x762Cu, 0x766Bu, 0x76A9u, 0x76E6u,
    0x7722u, 0x775Eu, 0x7799u, 0x77D3u, 0x780Du, 0x7846u, 0x787Eu, 0x78B5u, 0x78ECu, 0x7923u, 0x7958u, 0x798Du,
    0x79C2u, 0x79F6u, 0x7A29u, 0x7A5Cu, 0x7A8Eu, 0x7AC0u, 0x7AF1u, 0x7B22u, 0x7B52u, 0x7B82u, 0x7BB2u, 0x7BE0u,
    0x7C0Fu, 0x7C3Du, 0x7C6Au, 0x7C98u, 0x7CC4u, 0x7CF0u, 0x7D1Cu, 0x7D48u, 0x7D73u, 0x7D9Eu, 0x7DC8u, 0x7DF2u,
    0x7E1Cu, 0x7E45u, 0x7E6Eu, 0x7E96u, 0x7EBEu, 0x7EE6u, 0x7F0Eu, 0x7F35u, 0x7F5Cu, 0x7F83u, 0x7FA9u, 0x7FCFu,
    0x7FF5u, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu,
    0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu, 0x7FFFu,
    0x7FFFu,
};

const uint16_t *fx_z63_log_curve_base(uint32_t type)
{
    if (type == FX_Z63_LOG_CURVE_SLOG3)
        return k_slog3_curve;
    if (type == FX_Z63_LOG_CURVE_LOG3G10)
        return k_log3g10_curve;
    return k_nlog_curve;
}

/* Static PIE copy hooks only publish data. Retain the previous rows across a switch. */
typedef struct {
    uint32_t type;
    uint16_t rgb[FX_Z63_VIDEO_COLOR_POINTS], nlg[FX_Z63_VIDEO_COLOR_POINTS];
} LogRows;
static _Atomic(const LogRows *) s_live_rows, s_rgb_selected;

/* A staged curve is not proof that the ISP has requested it. Do not
 * switch M1 to a new gamut while stock RGB is still being used. */
int vc_i_rgb_pending(uint32_t type)
{
    const LogRows *row = atomic_load_explicit(&s_live_rows, memory_order_acquire);
    /* During hook teardown the old M1 type can briefly outlive its RGB rows. */
    if (!row) return !vc_i_log_io_valid();
    return row->type != type || atomic_load_explicit(&s_rgb_selected, memory_order_acquire) != row;
}

void vc_i_live_log_publish(const FxZ63VideoColorCurve *curve)
{
    vc_i_arm_rows(curve ? curve->type : 0u);
    CO_SET(CO_GAMUT, 0u);
    CO_SET(CO_ROW_GATE, 0u);
    static LogRows buffers[2];
    static unsigned next;
    LogRows *rows = 0;
    if (curve) {
        rows = &buffers[next];
        next ^= 1u;
        rows->type = curve->type;
        memcpy(rows->rgb, fx_z63_log_curve_base(curve->type), sizeof(rows->rgb));
        for (unsigned i = 0; i < FX_Z63_VIDEO_COLOR_POINTS; ++i)
            rows->nlg[i] = rows->rgb[i] >> 3;
    }
    atomic_store_explicit(&s_rgb_selected, 0, memory_order_release);
    atomic_store_explicit(&s_live_rows, rows, memory_order_release);
}

uint32_t vc_i_live_log_type(void)
{
    const LogRows *rows = atomic_load_explicit(&s_live_rows, memory_order_acquire);
    return rows ? rows->type : 0u;
}

const uint16_t *vc_i_log_copy_row(uint64_t src, uint64_t bytes, uint32_t nlg)
{
    const LogRows *rows = atomic_load_explicit(&s_live_rows, memory_order_acquire);
    if (!vc_i_accept_row(rows ? rows->type : 0u, src, bytes, nlg) || !rows) return 0;
    if (!nlg) atomic_store_explicit(&s_rgb_selected, rows, memory_order_release);
    CO_HIT(nlg ? CO_NLG : CO_RGB);
    return nlg ? rows->nlg : rows->rgb;
}

/* ------------------------------------------------------------------ */
/* AArch64 dual-cave / 3-slot log_curve backend (z63.log_curve v1)     */
/* ------------------------------------------------------------------ */

typedef struct {
    uint64_t va;
    uint32_t stock;
    uint32_t target;
} LogSlot;

static FxZ63LogCurveIo s_log_io;
static int s_log_io_valid;

int vc_i_log_io_valid(void)
{
    return s_log_io_valid;
}

void vc_i_log_io_reset(void)
{
    memset(&s_log_io, 0, sizeof(s_log_io));
    s_log_io_valid = 0;
}

void fx_z63_log_curve_set_io(const FxZ63LogCurveIo *io)
{
    if (io && io->read32 && io->patch32) {
        s_log_io = *io;
        s_log_io_valid = 1;
    } else {
        vc_i_log_io_reset();
    }
}

static const FxZ63LogCurveIo *resolve_io(const FxZ63LogCurveIo *io)
{
    if (io)
        return io;
    return s_log_io_valid ? &s_log_io : 0;
}

static uint32_t enc_ldr_lit(uint32_t rt, uint64_t pc, uint64_t target)
{
    const int64_t diff = (int64_t)(target - pc);
    const uint32_t imm19 = ((uint32_t)(diff >> 2)) & 0x7ffffu;
    return 0x58000000u | (imm19 << 5) | (rt & 31u);
}

static uint32_t enc_cmp_x_reg(uint32_t rn, uint32_t rm)
{
    return 0xeb00001fu | ((rm & 31u) << 16) | ((rn & 31u) << 5);
}

static uint32_t enc_bcond(uint32_t cond, uint64_t pc, uint64_t target)
{
    const int64_t diff = (int64_t)(target - pc);
    const uint32_t imm19 = ((uint32_t)(diff >> 2)) & 0x7ffffu;
    return 0x54000000u | (imm19 << 5) | (cond & 15u);
}

static uint32_t enc_b(uint64_t pc, uint64_t target)
{
    const int64_t diff = (int64_t)(target - pc);
    const uint32_t imm26 = ((uint32_t)(diff >> 2)) & 0x03ffffffu;
    return 0x14000000u | imm26;
}

static uint32_t enc_bl(uint64_t pc, uint64_t target)
{
    const int64_t diff = (int64_t)(target - pc);
    const uint32_t imm26 = ((uint32_t)(diff >> 2)) & 0x03ffffffu;
    return 0x94000000u | imm26;
}

static uint32_t enc_mov_x_reg(uint32_t rd, uint32_t rm)
{
    return 0xaa0003e0u | ((rm & 31u) << 16) | (rd & 31u);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_le64(uint8_t *p, uint64_t v)
{
    put_le32(p, (uint32_t)v);
    put_le32(p + 4, (uint32_t)(v >> 32));
}

static uint64_t cave_for_type(uint32_t type)
{
    return type == FX_Z63_LOG_CURVE_SLOG3 ? Z63_VC_LOG_CAVE_SLOG3 : Z63_VC_LOG_CAVE_LOG3G10;
}

static void fill_slots(LogSlot s[FX_Z63_LOG_CURVE_SLOT_COUNT], uint64_t cave_base)
{
    s[0] = (LogSlot){
        Z63_VC_LOG_RGB_COPY_SITE, Z63_VC_LOG_RGB_COPY_STOCK,
        enc_bl(Z63_VC_LOG_RGB_COPY_SITE, cave_base + 0x180u)
    };
    s[1] = (LogSlot){
        Z63_VC_LOG_NLG_A_SITE, Z63_VC_LOG_NLG_A_STOCK,
        enc_bl(Z63_VC_LOG_NLG_A_SITE, cave_base + 0x280u)
    };
    s[2] = (LogSlot){
        Z63_VC_LOG_NLG_B_SITE, Z63_VC_LOG_NLG_B_STOCK,
        enc_bl(Z63_VC_LOG_NLG_B_SITE, cave_base + 0x2c0u)
    };
}

static int inspect_slots(const FxZ63LogCurveIo *io,
                         const LogSlot s[FX_Z63_LOG_CURVE_SLOT_COUNT])
{
    int all_stock = 1;
    int all_target = 1;
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i) {
        const uint32_t v = io->read32(io->ctx, s[i].va);
        if (v != s[i].stock)
            all_stock = 0;
        if (v != s[i].target)
            all_target = 0;
    }
    if (all_stock)
        return 0;
    if (all_target)
        return 1;
    return -1;
}

static int write_slot_words(const FxZ63LogCurveIo *io,
                            const LogSlot s[FX_Z63_LOG_CURVE_SLOT_COUNT],
                            const uint32_t words[FX_Z63_LOG_CURVE_SLOT_COUNT])
{
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i) {
        if (io->patch32(io->ctx, s[i].va, words[i]) != 0)
            return -1;
    }
    return 0;
}

static int read_cave(const FxZ63LogCurveIo *io, uint64_t base,
                     uint8_t out[FX_Z63_LOG_CURVE_CAVE_SIZE])
{
    for (uint32_t off = 0u; off < FX_Z63_LOG_CURVE_CAVE_SIZE; off += 4u)
        put_le32(out + off, io->read32(io->ctx, base + off));
    return 0;
}

static int cave_matches(const FxZ63LogCurveIo *io, uint64_t base,
                        const uint8_t bytes[FX_Z63_LOG_CURVE_CAVE_SIZE])
{
    for (uint32_t off = 0u; off < FX_Z63_LOG_CURVE_CAVE_SIZE; off += 4u) {
        const uint32_t want = (uint32_t)bytes[off] |
                              ((uint32_t)bytes[off + 1u] << 8) |
                              ((uint32_t)bytes[off + 2u] << 16) |
                              ((uint32_t)bytes[off + 3u] << 24);
        if (io->read32(io->ctx, base + off) != want)
            return 0;
    }
    return 1;
}

static int write_cave(const FxZ63LogCurveIo *io, uint64_t base,
                      const uint8_t bytes[FX_Z63_LOG_CURVE_CAVE_SIZE])
{
    if (io->patch_block &&
        io->patch_block(io->ctx, base, bytes, FX_Z63_LOG_CURVE_CAVE_SIZE) == 0 &&
        cave_matches(io, base, bytes)) {
        return 0;
    }
    for (uint32_t off = 0u; off < FX_Z63_LOG_CURVE_CAVE_SIZE; off += 4u) {
        const uint32_t word = (uint32_t)bytes[off] |
                              ((uint32_t)bytes[off + 1u] << 8) |
                              ((uint32_t)bytes[off + 2u] << 16) |
                              ((uint32_t)bytes[off + 3u] << 24);
        if (io->patch32(io->ctx, base + off, word) != 0)
            return -1;
    }
    return cave_matches(io, base, bytes) ? 0 : -1;
}

static int build_cave(uint32_t type, uint64_t cave_base,
                      const uint16_t *curve_override,
                      uint8_t cave[FX_Z63_LOG_CURVE_CAVE_SIZE])
{
    if (type != FX_Z63_LOG_CURVE_SLOG3 && type != FX_Z63_LOG_CURVE_LOG3G10)
        return -1;
    const uint16_t *curve = curve_override ? curve_override : fx_z63_log_curve_base(type);
    memset(cave, 0, FX_Z63_LOG_CURVE_CAVE_SIZE);

    /* Q15 table at +0x600 (ROW0..2), 12-bit >>3 table at +0x320 (NLG_ROW1). */
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_POINTS; ++i) {
        const uint16_t v15 = curve[i];
        const uint16_t v12 = (uint16_t)(v15 >> 3);
        cave[0x600u + i * 2u]      = (uint8_t)v15;
        cave[0x600u + i * 2u + 1u] = (uint8_t)(v15 >> 8);
        cave[0x320u + i * 2u]      = (uint8_t)v12;
        cave[0x320u + i * 2u + 1u] = (uint8_t)(v12 >> 8);
    }

    /* RGB_COPY trampoline at +0x180 (BL target from Z63_VC_LOG_RGB_COPY_SITE). */
    const uint64_t rgb_at = cave_base + 0x180u;
    put_le32(cave + 0x180u + 0x00u, enc_ldr_lit(16u, rgb_at + 0x00u, rgb_at + 0x40u));
    put_le32(cave + 0x180u + 0x04u, enc_cmp_x_reg(1u, 16u));
    put_le32(cave + 0x180u + 0x08u, enc_bcond(1u /* NE */, rgb_at + 0x08u, Z63_VC_STOCK_MEMCPY));
    put_le32(cave + 0x180u + 0x0cu, enc_ldr_lit(1u, rgb_at + 0x0cu, rgb_at + 0x48u));
    put_le32(cave + 0x180u + 0x10u, enc_mov_x_reg(22u, 1u));
    put_le32(cave + 0x180u + 0x14u, enc_mov_x_reg(19u, 1u));
    put_le32(cave + 0x180u + 0x18u, enc_mov_x_reg(20u, 1u));
    put_le32(cave + 0x180u + 0x1cu, enc_b(rgb_at + 0x1cu, Z63_VC_STOCK_MEMCPY));
    put_le64(cave + 0x180u + 0x40u, Z63_VC_LOG_NLOG_ROW0);
    put_le64(cave + 0x180u + 0x48u, cave_base + 0x600u);

    /* NLG_A (+0x280) and NLG_B (+0x2C0) trampolines (BL from NLG_A/B sites). */
    for (uint32_t n = 0u; n < 2u; ++n) {
        const uint32_t off = n ? 0x2c0u : 0x280u;
        const uint64_t at = cave_base + off;
        put_le32(cave + off + 0x00u, enc_ldr_lit(16u, at + 0x00u, at + 0x18u));
        put_le32(cave + off + 0x04u, enc_cmp_x_reg(1u, 16u));
        put_le32(cave + off + 0x08u, enc_bcond(1u /* NE */, at + 0x08u, Z63_VC_STOCK_MEMCPY));
        put_le32(cave + off + 0x0cu, enc_ldr_lit(1u, at + 0x0cu, at + 0x20u));
        put_le32(cave + off + 0x10u, enc_b(at + 0x10u, Z63_VC_STOCK_MEMCPY));
        put_le64(cave + off + 0x18u, Z63_VC_LOG_NLG_ROW1);
        put_le64(cave + off + 0x20u, cave_base + 0x320u);
    }
    return 0;
}

int fx_z63_log_curve_detect(const FxZ63LogCurveIo *io)
{
    io = resolve_io(io);
    if (!io)
        return vc_i_live_log_detect();
    if (!io->read32)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    LogSlot slots[FX_Z63_LOG_CURVE_SLOT_COUNT];
    fill_slots(slots, Z63_VC_LOG_CAVE_LOG3G10);
    if (inspect_slots(io, slots) == 0)
        return (int)FX_Z63_LOG_CURVE_NLOG;
    if (inspect_slots(io, slots) == 1)
        return (int)FX_Z63_LOG_CURVE_LOG3G10;
    fill_slots(slots, Z63_VC_LOG_CAVE_SLOG3);
    if (inspect_slots(io, slots) == 1)
        return (int)FX_Z63_LOG_CURVE_SLOG3;
    return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
}

/* z63.log_curve v1 DETECT has no payload. It must not acquire the v2 writer. */
static FxResult log_curve_query(uint32_t op, FxPlatformOwner *owner, uint64_t token,
                                const FxServiceRequest *q, FxServiceReply *a)
{
    if (!owner || !token)
        return FX_ARGUMENT;
    if (op == FX_RESOURCE_ATTACH || op == FX_RESOURCE_DETACH || op == FX_RESOURCE_PANIC)
        return FX_OK;
    if (op != FX_RESOURCE_CALL || !q || !a || q->bytes || q->arg[2] || q->arg[3])
        return FX_ARGUMENT;
    if (!fx_z63_app_ready() || !fx_z63_service_master_allowed())
        return FX_CAPABILITY;
    if (!vc_i_lock_acquire())
        return FX_BUSY;
    const int type = fx_z63_log_curve_detect(0);
    vc_i_lock_release();
    if (type < 0)
        return FX_INTEGRITY;
    a->bytes = 0u;
    a->value[0] = (uint32_t)type;
    return FX_OK;
}

const FxZ63ModuleService fx_z63_log_curve_query_service = {.shared = log_curve_query};

int fx_z63_log_curve_snapshot(const FxZ63LogCurveIo *io, FxZ63LogCurveSnapshot *out)
{
    io = resolve_io(io);
    if (!io || !io->read32 || !out)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    LogSlot slots[FX_Z63_LOG_CURVE_SLOT_COUNT];
    fill_slots(slots, Z63_VC_LOG_CAVE_LOG3G10);
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i)
        out->slot[i] = io->read32(io->ctx, slots[i].va);
    (void)read_cave(io, Z63_VC_LOG_CAVE_LOG3G10, out->cave[0]);
    (void)read_cave(io, Z63_VC_LOG_CAVE_SLOG3, out->cave[1]);
    return 0;
}

int fx_z63_log_curve_verify_slots(const FxZ63LogCurveIo *io, uint32_t type)
{
    io = resolve_io(io);
    if (!io || !io->read32 || type >= FX_Z63_LOG_CURVE_TYPE_COUNT)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    LogSlot slots[FX_Z63_LOG_CURVE_SLOT_COUNT];
    fill_slots(slots, type == FX_Z63_LOG_CURVE_NLOG
                          ? Z63_VC_LOG_CAVE_LOG3G10 : cave_for_type(type));
    const int st = inspect_slots(io, slots);
    if (type == FX_Z63_LOG_CURVE_NLOG)
        return st == 0 ? 0 : FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    return st == 1 ? 0 : FX_Z63_LOG_CURVE_ERR_PREIMAGE;
}

static int check_writable_all(const FxZ63LogCurveIo *io,
                              const LogSlot slots[FX_Z63_LOG_CURVE_SLOT_COUNT],
                              uint64_t cave_a, uint64_t cave_b)
{
    if (!io->writable)
        return 1;
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i) {
        if (!io->writable(io->ctx, slots[i].va, 4u))
            return 0;
    }
    if (cave_a && !io->writable(io->ctx, cave_a, FX_Z63_LOG_CURVE_CAVE_SIZE))
        return 0;
    if (cave_b && !io->writable(io->ctx, cave_b, FX_Z63_LOG_CURVE_CAVE_SIZE))
        return 0;
    return 1;
}

int fx_z63_log_curve_rollback(const FxZ63LogCurveIo *io,
                              const FxZ63LogCurveSnapshot *snapshot)
{
    io = resolve_io(io);
    if (!io || !snapshot || !io->read32 || !io->patch32)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    LogSlot slots[FX_Z63_LOG_CURVE_SLOT_COUNT];
    fill_slots(slots, Z63_VC_LOG_CAVE_LOG3G10);
    if (!check_writable_all(io, slots, Z63_VC_LOG_CAVE_LOG3G10, Z63_VC_LOG_CAVE_SLOG3))
        return FX_Z63_LOG_CURVE_ERR_MAPPING;
    uint32_t stock[FX_Z63_LOG_CURVE_SLOT_COUNT];
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i)
        stock[i] = slots[i].stock;
    if (write_slot_words(io, slots, stock) != 0)
        return FX_Z63_LOG_CURVE_ERR_ROLLBACK;
    if (write_cave(io, Z63_VC_LOG_CAVE_LOG3G10, snapshot->cave[0]) != 0 ||
        write_cave(io, Z63_VC_LOG_CAVE_SLOG3, snapshot->cave[1]) != 0 ||
        write_slot_words(io, slots, snapshot->slot) != 0)
        return FX_Z63_LOG_CURVE_ERR_ROLLBACK;
    return 0;
}

static int apply_curve_internal(const FxZ63LogCurveIo *io, uint32_t type,
                                const uint16_t *curve_override, const char *name)
{
    (void)name;
    io = resolve_io(io);
    if (!io || !io->read32 || !io->patch32 || type >= FX_Z63_LOG_CURVE_TYPE_COUNT)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    const int cur = fx_z63_log_curve_detect(io);
    if (cur < 0)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;

    LogSlot slots[FX_Z63_LOG_CURVE_SLOT_COUNT];
    if (type == FX_Z63_LOG_CURVE_NLOG) {
        fill_slots(slots, Z63_VC_LOG_CAVE_LOG3G10);
        if (!check_writable_all(io, slots, Z63_VC_LOG_CAVE_LOG3G10, Z63_VC_LOG_CAVE_SLOG3))
            return FX_Z63_LOG_CURVE_ERR_MAPPING;
        uint32_t stock[FX_Z63_LOG_CURVE_SLOT_COUNT];
        for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i)
            stock[i] = slots[i].stock;
        if (write_slot_words(io, slots, stock) != 0)
            return FX_Z63_LOG_CURVE_ERR_IO;
        static const uint8_t k_zero[FX_Z63_LOG_CURVE_CAVE_SIZE] = {0};
        if (write_cave(io, Z63_VC_LOG_CAVE_LOG3G10, k_zero) != 0 ||
            write_cave(io, Z63_VC_LOG_CAVE_SLOG3, k_zero) != 0)
            return FX_Z63_LOG_CURVE_ERR_IO;
        return 0;
    }

    const uint64_t target = cave_for_type(type);
    fill_slots(slots, target);
    if (!check_writable_all(io, slots, target, 0u))
        return FX_Z63_LOG_CURVE_ERR_MAPPING;

    uint8_t orig_cave[FX_Z63_LOG_CURVE_CAVE_SIZE];
    uint8_t new_cave[FX_Z63_LOG_CURVE_CAVE_SIZE];
    uint32_t orig_slots[FX_Z63_LOG_CURVE_SLOT_COUNT];
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i)
        orig_slots[i] = io->read32(io->ctx, slots[i].va);
    (void)read_cave(io, target, orig_cave);
    if (build_cave(type, target, curve_override, new_cave) != 0)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;

    /* Put stock words while rewriting active cave to prevent jumping mid-write. */
    uint32_t stock[FX_Z63_LOG_CURVE_SLOT_COUNT];
    uint32_t armed[FX_Z63_LOG_CURVE_SLOT_COUNT];
    for (uint32_t i = 0u; i < FX_Z63_LOG_CURVE_SLOT_COUNT; ++i) {
        stock[i] = slots[i].stock;
        armed[i] = slots[i].target;
    }
    if (cur == (int)type && write_slot_words(io, slots, stock) != 0)
        return FX_Z63_LOG_CURVE_ERR_IO;
    if (write_cave(io, target, new_cave) != 0 ||
        write_slot_words(io, slots, armed) != 0 ||
        inspect_slots(io, slots) != 1) {
        const int r0 = write_slot_words(io, slots, orig_slots);
        const int r1 = write_cave(io, target, orig_cave);
        return (r0 == 0 && r1 == 0) ? FX_Z63_LOG_CURVE_ERR_IO : FX_Z63_LOG_CURVE_ERR_ROLLBACK;
    }
    return 0;
}

int fx_z63_log_curve_apply(const FxZ63LogCurveIo *io, uint32_t type)
{
    return apply_curve_internal(io, type, 0, 0);
}

int fx_z63_log_curve_apply_named(const FxZ63LogCurveIo *io, uint32_t type,
                                 const uint16_t curve[FX_Z63_LOG_CURVE_POINTS],
                                 const char *name)
{
    if (!curve)
        return FX_Z63_LOG_CURVE_ERR_PREIMAGE;
    return apply_curve_internal(io, type, curve, name);
}

int fx_z63_log_curve_restore(const FxZ63LogCurveIo *io, uint32_t type)
{
    return apply_curve_internal(io, type, 0, 0);
}
