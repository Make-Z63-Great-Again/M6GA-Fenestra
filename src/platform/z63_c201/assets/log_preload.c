#include "h265_log3g10.h"
#include "z63_fw_addrs.h"
#include "fenestra_weak.h"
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

/* 229-point RED Log3G10 Q15 LUT evaluated from the published RED Log3G10 formula
 * on the EXPEED 7 229-node linear input grid (L = node * 0.18 / 400.0, 0..29.49). */
const uint16_t fx_z63_log3g10_curve[229] = {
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

/* 229-point Sony S-Log3 Q15 LUT evaluated from the published Sony S-Log3 OETF
 * on the EXPEED 7 229-node linear input grid (L = node * 0.18 / 400.0, 0..29.49). */
const uint16_t fx_z63_slog3_curve[229] = {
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

/* 229-point N-Log Q15 table from the N-Log formula Nikon publishes, on the same
 * linear input grid, clipped at full scale. Only the input of a LUT curve: N-Log
 * without a LUT stays on the camera's own row and never uses this table. */
const uint16_t fx_z63_nlog_curve[229] = {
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
    return type == Z63_LOG_TYPE_SLOG3 ? fx_z63_slog3_curve :
           type == Z63_LOG_TYPE_LOG3G10 ? fx_z63_log3g10_curve : fx_z63_nlog_curve;
}

#if FX_Z63_DEV_DIAG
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
#endif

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
#if FX_Z63_DEV_DIAG
        const uint64_t lits[4] = {
            Z63_VA_LOG3G10_NLOG_ROW0,
            LOG3G10_CURVE_TBL,
            (uint64_t)(uintptr_t)&fx_z63_log_curve_hit_counts[type],
            (uint64_t)(uintptr_t)&fx_z63_log_curve_copy_counts[type],
        };
#else
        const uint64_t lits[2] = {
            Z63_VA_LOG3G10_NLOG_ROW0,
            LOG3G10_CURVE_TBL,
        };
#endif
        a64_init_buf(&b, w, LOG3G10_CURVE);
        a64_emit(&b, a64_ldr_lit(16u, a64_pc(&b), LOG3G10_CURVE + 0x40u));
        a64_emit(&b, a64_cmp_x_reg(1u, 16u));
        a64_emit_bcond(&b, Z63_CC_NE, Z63_VA_LOG3G10_MEMCPY);
        a64_emit(&b, a64_ldr_lit(1u, a64_pc(&b), LOG3G10_CURVE + 0x48u));
        a64_emit(&b, a64_mov_reg(22u, 1u, 1u));
        a64_emit(&b, a64_mov_reg(19u, 1u, 1u));
        a64_emit(&b, a64_mov_reg(20u, 1u, 1u));
#if FX_Z63_DEV_DIAG
        a64_emit(&b, a64_ldr_lit(9u, a64_pc(&b), LOG3G10_CURVE + 0x50u));
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
        a64_emit(&b, a64_ldr_lit(9u, a64_pc(&b), LOG3G10_CURVE + 0x58u));
        a64_emit(&b, a64_ldr_w(10u, 9u, 0u));
        a64_emit(&b, a64_add_imm(10u, 10u, 1u, 0u));
        a64_emit(&b, a64_str_w(10u, 9u, 0u));
#endif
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

#if FX_Z63_DEV_DIAG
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
#endif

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

#if FX_Z63_DEV_DIAG
FX_WEAK_DECL(void, fx_z63_log_pipeline_trace, (uint32_t op, uint32_t type,
                                      int32_t rc, uint32_t detail));

static void log_trace(uint32_t op, uint32_t type, int32_t rc, uint32_t detail)
{
    if (FX_WEAK_HOOK_PRESENT(fx_z63_log_pipeline_trace))
        fx_z63_log_pipeline_trace(op, type, rc, detail);
}
#else
#define log_trace(op, type, rc, detail) ((void)0)
#endif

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
    /* Stock words first, so nothing jumps into the code while it changes.
     * The snapshot can itself be an active curve: its words go in last. */
    uint32_t stock[LOG3G10_SLOT_COUNT];
    for (uint32_t i = 0u; i < LOG3G10_SLOT_COUNT; ++i) stock[i] = slots[i].stock;
    if (write_slot_words(io, slots, stock, LOG3G10_SLOT_COUNT) != 0)
        return Z63_LOG3G10_ERR_ROLLBACK;
    int cave0 = write_cave_at(io, LOG3G10_CAVE_BASE, snapshot->cave[0]);
    int cave1 = write_cave_at(io, SLOG3_CAVE_BASE, snapshot->cave[1]);
    if (cave0 != 0 || cave1 != 0 ||
        write_slot_words(io, slots, snapshot->slot, LOG3G10_SLOT_COUNT) != 0)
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

#if FX_Z63_DEV_DIAG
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
#endif
