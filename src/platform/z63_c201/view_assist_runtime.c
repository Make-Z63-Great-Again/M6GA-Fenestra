#include "view_assist_runtime.h"
#include "item51.h"
#include "item51_runtime.h"
#include "port.h"
#include "lut3d.h"
#include "photo_log.h"
#include "fenestra_memory.h"
#include <stdatomic.h>

extern const uint16_t fx_z63_slog3_curve[229];
extern const uint16_t fx_z63_log3g10_curve[229];

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);

#if !defined(__aarch64__)
__attribute__((weak)) int fx_z63_photo_log_context_is_photo(void) { return 0; }
__attribute__((weak)) int fx_z63_photo_log_effective(const FxZ63PortState *port)
{
    (void)port;
    return 0;
}
#endif

#if defined(__aarch64__)
/* Stock LUT cache state read at 0x402D50B4 and updated at 0x402D5154:
 * IX (byte) 0xA02FA4F9E, CB (byte) 0xA02FA4FA1, variant word 0xA028104D0. */
#define FX_Z63_VA_INDEX (*(const volatile uint8_t *)(uintptr_t)UINT64_C(0xA02FA4F9E))
#define FX_Z63_VA_VARIANT (*(const volatile uint32_t *)(uintptr_t)UINT64_C(0xA028104D0))
#define FX_Z63_VA_CACHE_BYTE (*(volatile uint8_t *)(uintptr_t)UINT64_C(0xA02FA4FA1))
#else
extern uint8_t fx_test_z63_va_index;
extern uint32_t fx_test_z63_va_variant;
extern uint8_t fx_test_z63_va_cache_byte;
#define FX_Z63_VA_INDEX fx_test_z63_va_index
#define FX_Z63_VA_VARIANT fx_test_z63_va_variant
#define FX_Z63_VA_CACHE_BYTE fx_test_z63_va_cache_byte
#endif

static const uint8_t va_data[0x280] = {
    0x01u,0x01u,0xCFu,0x06u,0x20u,0xFDu,0x12u,0x00u,0x44u,0xFFu,0x61u,0x05u,0x5Au,0xFFu,0x08u,0x00u,
    0xC4u,0xFEu,0x34u,0x05u,0x01u,0x00u,0x00u,0x00u,0x01u,0x01u,0xADu,0x04u,0x47u,0xFFu,0x0Du,0x00u,
    0x9Cu,0xFFu,0x0Fu,0x05u,0x56u,0xFFu,0x07u,0x00u,0x45u,0xFFu,0xB5u,0x04u,0x01u,0x00u,0x00u,0x00u,
    0x01u,0x01u,0xEEu,0x07u,0x66u,0xFCu,0xACu,0xFFu,0x4Au,0xFFu,0x00u,0x06u,0xB6u,0xFEu,0x98u,0xFFu,
    0xDCu,0xFDu,0x8Cu,0x06u,0x01u,0x00u,0x00u,0x00u,0x01u,0x01u,0x77u,0x05u,0xECu,0xFEu,0x9Du,0xFFu,
    0xA8u,0xFFu,0x9Fu,0x05u,0xB9u,0xFEu,0xB4u,0xFFu,0x65u,0xFEu,0xE8u,0x05u,0x01u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x01u,0x00u,
    0x01u,0x00u,0x09u,0x00u,0x61u,0x00u,0x15u,0x01u,0xA7u,0x01u,0x8Bu,0x02u,0x4Bu,0x03u,0xD9u,0x04u,
    0x68u,0x06u,0x79u,0x09u,0xD9u,0x0Cu,0xFDu,0x12u,0x5Au,0x17u,0xF0u,0x19u,0xB4u,0x1Bu,0xE3u,0x1Cu,
    0xB8u,0x1Du,0x4Fu,0x1Eu,0xC0u,0x1Eu,0xFBu,0x1Eu,0xC3u,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,
    0xCCu,0x1Fu,0x02u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Cu,0x00u,0x10u,0x00u,0x18u,0x00u,
    0x20u,0x00u,0x30u,0x00u,0x40u,0x00u,0x60u,0x00u,0x80u,0x00u,0xC0u,0x00u,0x00u,0x01u,0x80u,0x01u,
    0x00u,0x02u,0x00u,0x03u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Au,0x00u,0x0Cu,0x00u,0x0Eu,
    0x00u,0x10u,0x00u,0x12u,0x00u,0x14u,0x00u,0x16u,0x00u,0x18u,0x00u,0x1Au,0x00u,0x1Cu,0x00u,0x1Eu,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x01u,0x00u,0x01u,0x00u,0x19u,0x00u,
    0x50u,0x00u,0x1Fu,0x01u,0x3Du,0x02u,0x44u,0x03u,0xCDu,0x03u,0xBBu,0x04u,0x95u,0x05u,0x38u,0x07u,
    0xD5u,0x08u,0xF0u,0x0Bu,0x49u,0x0Fu,0x84u,0x14u,0x43u,0x18u,0x85u,0x1Au,0x0Fu,0x1Cu,0x1Cu,0x1Du,
    0xD9u,0x1Du,0x5Fu,0x1Eu,0xC9u,0x1Eu,0xFEu,0x1Eu,0xC3u,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,
    0xCCu,0x1Fu,0x02u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Cu,0x00u,0x10u,0x00u,0x18u,0x00u,
    0x20u,0x00u,0x30u,0x00u,0x40u,0x00u,0x60u,0x00u,0x80u,0x00u,0xC0u,0x00u,0x00u,0x01u,0x80u,0x01u,
    0x00u,0x02u,0x00u,0x03u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Au,0x00u,0x0Cu,0x00u,0x0Eu,
    0x00u,0x10u,0x00u,0x12u,0x00u,0x14u,0x00u,0x16u,0x00u,0x18u,0x00u,0x1Au,0x00u,0x1Cu,0x00u,0x1Eu,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x1Cu,0x00u,0x60u,0x00u,0x3Cu,0x01u,0x1Eu,0x02u,0x84u,0x03u,0xCEu,0x04u,0x5Au,0x07u,
    0xD6u,0x09u,0xF2u,0x0Eu,0x6Cu,0x13u,0xD8u,0x18u,0xA6u,0x1Bu,0x3Cu,0x1Du,0x2Cu,0x1Eu,0xC4u,0x1Eu,
    0x24u,0x1Fu,0x66u,0x1Fu,0x94u,0x1Fu,0xB4u,0x1Fu,0xCCu,0x1Fu,0xDEu,0x1Fu,0xEAu,0x1Fu,0xF6u,0x1Fu,
    0xFEu,0x1Fu,0x02u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Cu,0x00u,0x10u,0x00u,0x18u,0x00u,
    0x20u,0x00u,0x30u,0x00u,0x40u,0x00u,0x60u,0x00u,0x80u,0x00u,0xC0u,0x00u,0x00u,0x01u,0x80u,0x01u,
    0x00u,0x02u,0x00u,0x03u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Au,0x00u,0x0Cu,0x00u,0x0Eu,
    0x00u,0x10u,0x00u,0x12u,0x00u,0x14u,0x00u,0x16u,0x00u,0x18u,0x00u,0x1Au,0x00u,0x1Cu,0x00u,0x1Eu,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x18u,0x00u,
    0x90u,0x00u,0x82u,0x01u,0x3Cu,0x02u,0x62u,0x03u,0x4Au,0x04u,0xD0u,0x05u,0x2Cu,0x07u,0xCCu,0x09u,
    0x4Cu,0x0Cu,0x1Au,0x11u,0xEEu,0x14u,0x96u,0x19u,0x04u,0x1Cu,0x6Cu,0x1Du,0x40u,0x1Eu,0xCCu,0x1Eu,
    0x26u,0x1Fu,0x66u,0x1Fu,0x94u,0x1Fu,0xB4u,0x1Fu,0xCCu,0x1Fu,0xDEu,0x1Fu,0xEAu,0x1Fu,0xF6u,0x1Fu,
    0xFEu,0x1Fu,0x02u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Cu,0x00u,0x10u,0x00u,0x18u,0x00u,
    0x20u,0x00u,0x30u,0x00u,0x40u,0x00u,0x60u,0x00u,0x80u,0x00u,0xC0u,0x00u,0x00u,0x01u,0x80u,0x01u,
    0x00u,0x02u,0x00u,0x03u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Au,0x00u,0x0Cu,0x00u,0x0Eu,
    0x00u,0x10u,0x00u,0x12u,0x00u,0x14u,0x00u,0x16u,0x00u,0x18u,0x00u,0x1Au,0x00u,0x1Cu,0x00u,0x1Eu,
};

static const uint8_t stock_m0_rear[0x18] = {
    0x01u,0x01u,0x61u,0x00u,0xD7u,0xFFu,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x01u,0x00u,0x00u,0x00u,
};
static const uint8_t stock_m0_evf[0x18] = {
    0x01u,0x01u,0x44u,0x00u,0xF2u,0xFFu,0x03u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x01u,0x00u,0x00u,0x00u,
};
static const uint8_t stock_b0_rear[0x80] = {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x44u,0x00u,0xCEu,0x00u,0x6Au,0x02u,0xC8u,0x03u,0x52u,0x06u,
    0xA0u,0x08u,0xB2u,0x0Cu,0x2Cu,0x10u,0xD2u,0x14u,0xA8u,0x17u,0xA0u,0x19u,0x0Au,0x1Bu,0x12u,0x1Cu,
    0xDAu,0x1Cu,0x72u,0x1Du,0xEAu,0x1Du,0x48u,0x1Eu,0x90u,0x1Eu,0xCCu,0x1Eu,0xFCu,0x1Eu,0x24u,0x1Fu,
    0xD0u,0x1Fu,0x02u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Cu,0x00u,0x10u,0x00u,0x18u,0x00u,
    0x20u,0x00u,0x30u,0x00u,0x40u,0x00u,0x60u,0x00u,0x80u,0x00u,0xC0u,0x00u,0x00u,0x01u,0x80u,0x01u,
    0x00u,0x02u,0x00u,0x03u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Au,0x00u,0x0Cu,0x00u,0x0Eu,
    0x00u,0x10u,0x00u,0x12u,0x00u,0x14u,0x00u,0x16u,0x00u,0x18u,0x00u,0x1Au,0x00u,0x1Cu,0x00u,0x1Eu,
};
static const uint8_t stock_b0_evf[0x80] = {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x16u,0x00u,0x60u,0x00u,0xD8u,0x00u,0xFCu,0x01u,0xF0u,0x02u,0x98u,0x04u,0x1Cu,0x06u,0xBEu,0x08u,
    0x18u,0x0Bu,0x20u,0x0Fu,0x2Au,0x12u,0x0Au,0x16u,0x8Eu,0x18u,0x3Eu,0x1Au,0x7Au,0x1Bu,0x62u,0x1Cu,
    0x14u,0x1Du,0x9Au,0x1Du,0x06u,0x1Eu,0x58u,0x1Eu,0x9Cu,0x1Eu,0xD4u,0x1Eu,0x00u,0x1Fu,0x26u,0x1Fu,
    0xD0u,0x1Fu,0x02u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Cu,0x00u,0x10u,0x00u,0x18u,0x00u,
    0x20u,0x00u,0x30u,0x00u,0x40u,0x00u,0x60u,0x00u,0x80u,0x00u,0xC0u,0x00u,0x00u,0x01u,0x80u,0x01u,
    0x00u,0x02u,0x00u,0x03u,0x00u,0x04u,0x00u,0x06u,0x00u,0x08u,0x00u,0x0Au,0x00u,0x0Cu,0x00u,0x0Eu,
    0x00u,0x10u,0x00u,0x12u,0x00u,0x14u,0x00u,0x16u,0x00u,0x18u,0x00u,0x1Au,0x00u,0x1Cu,0x00u,0x1Eu,
};

static const uint64_t matrix_tables[8] = {
    (uint64_t)(uintptr_t)(va_data + 0x00u),
    (uint64_t)(uintptr_t)(va_data + 0x18u),
    (uint64_t)(uintptr_t)stock_m0_rear,
    (uint64_t)(uintptr_t)stock_m0_evf,
    (uint64_t)(uintptr_t)(va_data + 0x30u),
    (uint64_t)(uintptr_t)(va_data + 0x48u),
    (uint64_t)(uintptr_t)stock_m0_rear,
    (uint64_t)(uintptr_t)stock_m0_evf,
};
static const uint64_t curve_tables[8] = {
    (uint64_t)(uintptr_t)(va_data + 0x80u),
    (uint64_t)(uintptr_t)(va_data + 0x100u),
    (uint64_t)(uintptr_t)stock_b0_rear,
    (uint64_t)(uintptr_t)stock_b0_evf,
    (uint64_t)(uintptr_t)(va_data + 0x180u),
    (uint64_t)(uintptr_t)(va_data + 0x200u),
    (uint64_t)(uintptr_t)stock_b0_rear,
    (uint64_t)(uintptr_t)stock_b0_evf,
};

#define VA_CUSTOM_RECORD_BYTES (0x18u + 0x80u + 0x80u)
static uint8_t va_custom_records[2][VA_CUSTOM_RECORD_BYTES];
static uint64_t va_custom_matrix_ptrs[2][12];
static uint64_t va_custom_curve_a_ptrs[2][12];
static uint64_t va_custom_curve_b_ptrs[2][12];
static _Atomic uint32_t va_custom_active = UINT32_C(0xffffffff);
static _Atomic uint64_t va_custom_generation;
static _Atomic uint32_t va_custom_strength;
static _Atomic uint32_t va_custom_log;
static _Atomic uint32_t va_custom_kind;

static const uint16_t k_va_curve_a_c2[31] = {
    0x0020u, 0x0040u, 0x0060u, 0x0080u, 0x00a0u, 0x00c0u, 0x00e0u, 0x0100u,
    0x0120u, 0x0140u, 0x0160u, 0x0180u, 0x01a0u, 0x01c0u, 0x01e0u, 0x0200u,
    0x0220u, 0x0240u, 0x0260u, 0x0280u, 0x02a0u, 0x02c0u, 0x02e0u, 0x0300u,
    0x0320u, 0x0340u, 0x0360u, 0x0380u, 0x03a0u, 0x03c0u, 0x03e0u,
};
static const uint16_t k_va_curve_b_c2[31] = {
    0x0002u, 0x0004u, 0x0006u, 0x0008u, 0x000cu, 0x0010u, 0x0018u, 0x0020u,
    0x0030u, 0x0040u, 0x0060u, 0x0080u, 0x00c0u, 0x0100u, 0x0180u, 0x0200u,
    0x0300u, 0x0400u, 0x0600u, 0x0800u, 0x0a00u, 0x0c00u, 0x0e00u, 0x1000u,
    0x1200u, 0x1400u, 0x1600u, 0x1800u, 0x1a00u, 0x1c00u, 0x1e00u,
};

static void va_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void va_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static int32_t exp2_q16(int32_t z)
{
    int32_t whole = z >> 16;
    uint32_t frac = (uint32_t)z & 0xffffu;
    uint32_t u = (frac * 45426u) >> 16;
    int64_t term = INT64_C(65536);
    int64_t sum = term;
    for (uint32_t n = 1u; n <= 6u; n++) {
        term = (term * (int64_t)u) / (INT64_C(65536) * (int64_t)n);
        sum += term;
    }
    if (whole >= 0) {
        if (whole > 4)
            whole = 4;
        return (int32_t)(sum << (uint32_t)whole);
    }
    uint32_t shift = (uint32_t)(-whole);
    if (shift > 30u)
        return 0;
    return (int32_t)((sum + (INT64_C(1) << (shift - 1u))) >> shift);
}

static int32_t log2_q16(uint32_t y)
{
    if (y == 0u)
        return INT32_MIN;
    uint32_t bits = 0u;
    for (uint32_t v = y; v; v >>= 1)
        bits++;
    int32_t exp = (int32_t)bits - 17;
    uint32_t mant = exp < 0 ? y << (uint32_t)(-exp) : y >> (uint32_t)exp;
    uint32_t frac = 0u;
    for (uint32_t i = 0u; i < 16u; i++) {
        uint64_t sq = (uint64_t)mant * mant;
        mant = (uint32_t)(sq >> 16);
        frac <<= 1;
        if (mant >= 131072u) {
            mant >>= 1;
            frac |= 1u;
        }
    }
    return (exp << 16) | (int32_t)frac;
}

static int32_t rec709_q16(int32_t y)
{
    if (y <= 0)
        return 0;
    if (y >= 65536)
        return 65536;
    if (y < 1179) {
        int32_t v = (y * 45) / 10;
        return v > 65536 ? 65536 : v;
    }
    int32_t lg = log2_q16((uint32_t)y);
    int32_t pow45 = exp2_q16((lg * 45) / 100);
    int32_t v = (1099 * pow45) / 1000 - (99 * 65536) / 1000;
    if (v < 0)
        return 0;
    return v > 65536 ? 65536 : v;
}

static int32_t floor_div(int64_t num, int64_t den)
{
    if (num >= 0)
        return (int32_t)(num / den);
    return (int32_t)(-((-num + den - 1) / den));
}

static uint16_t display_q14(int32_t q16)
{
    uint64_t q = ((uint64_t)(uint32_t)q16 * 8192u + 32768u) >> 16;
    return (uint16_t)(q > 8192u ? 8192u : q);
}

static void nlog_decode_curve33(uint16_t out[33])
{
    static const int64_t k650_cube = INT64_C(274625000);
    for (uint32_t i = 0u; i < 33u; i++) {
        uint32_t u = (i * 65535u + 16u) / 32u;
        uint32_t x = (u * 1023u + 32767u) / 65535u;
        int32_t y;
        if (x < 452u) {
            int64_t cube = (int64_t)x * (int64_t)x * (int64_t)x;
            y = (int32_t)((cube * INT64_C(65536)) / k650_cube) - 492;
            if (y < 0)
                y = 0;
        } else {
            int32_t z = floor_div((int64_t)((int32_t)x - 619) * INT64_C(94548),
                                  INT64_C(150));
            y = exp2_q16(z);
        }
        if (y > 65536)
            y = 65536;
        out[i] = display_q14(rec709_q16(y));
    }
}

static void encoded_decode_curve33(const uint16_t *table, uint16_t out[33])
{
    uint32_t scale = table[228] ? table[228] : 1u;
    for (uint32_t i = 0u; i < 33u; i++) {
        uint32_t u = (i * 65535u + 16u) / 32u;
        uint32_t enc = (uint32_t)(((uint64_t)u * scale + 32767u) / 65535u);
        uint32_t j = 0u;
        while (j < 228u && table[j] < enc)
            j++;
        uint32_t lin;
        if (j == 0u) {
            lin = 0u;
        } else if (j >= 228u && enc >= table[228]) {
            lin = 65536u;
        } else {
            uint32_t lo = table[j - 1u];
            uint32_t hi = table[j];
            uint32_t frac = hi > lo ?
                (uint32_t)(((uint64_t)(enc - lo) * 65536u) / (hi - lo)) : 0u;
            uint64_t pos = (uint64_t)(j - 1u) * 65536u + frac;
            lin = (uint32_t)((pos + 114u) / 228u);
            if (lin > 65536u)
                lin = 65536u;
        }
        out[i] = display_q14(rec709_q16((int32_t)lin));
    }
}

int fx_z63_view_assist_decode_curve33(uint32_t log_type, uint16_t out[33])
{
    if (!out || log_type >= FX_Z63_LOG_COUNT)
        return 0;
    if (log_type == FX_Z63_LOG_NLOG)
        nlog_decode_curve33(out);
    else if (log_type == FX_Z63_LOG_SLOG3)
        encoded_decode_curve33(fx_z63_slog3_curve, out);
    else
        encoded_decode_curve33(fx_z63_log3g10_curve, out);
    return 1;
}

static void build_va_custom_records(uint8_t *rec, uint32_t strength,
                                    uint32_t log_type, uint32_t kind)
{
    memset(rec, 0, VA_CUSTOM_RECORD_BYTES);
    if (strength > 100u)
        strength = 100u;
    uint32_t w = (strength * 32768u + 50u) / 100u;
    uint32_t inv = 32768u - w;
    uint16_t pr[3] = {0u, 0u, 0u};
    uint16_t pg[3] = {0u, 0u, 0u};
    uint16_t pb[3] = {0u, 0u, 0u};
    int sampled = fx_z63_lut3d_sample_q16(16384u, 0u, 0u, pr) &&
                  fx_z63_lut3d_sample_q16(0u, 16384u, 0u, pg) &&
                  fx_z63_lut3d_sample_q16(0u, 0u, 16384u, pb);
    rec[0] = 1u;
    rec[1] = 1u;
    for (uint32_t o = 0u; o < 3u; o++) {
        int64_t raw[3] = {0, 0, 0};
        if (sampled) {
            raw[0] = ((int64_t)pr[o] * 1024 + 8192) / 16384;
            raw[1] = ((int64_t)pg[o] * 1024 + 8192) / 16384;
            raw[2] = ((int64_t)pb[o] * 1024 + 8192) / 16384;
        }
        int64_t sum = raw[0] + raw[1] + raw[2];
        int64_t coeff[3] = {0, 0, 0};
        if (!sampled || sum <= 0) {
            coeff[o] = 1024;
        } else {
            for (uint32_t c = 0u; c < 3u; c++) {
                int64_t n = raw[c];
                if (n < 0)
                    coeff[c] = -((-n * 1024 + sum / 2) / sum);
                else
                    coeff[c] = (n * 1024 + sum / 2) / sum;
            }
            coeff[2] = 1024 - coeff[0] - coeff[1];
        }
        for (uint32_t c = 0u; c < 3u; c++) {
            int64_t ident = o == c ? 1024 : 0;
            int64_t num = coeff[c] * (int64_t)w + ident * (int64_t)inv;
            int64_t v = num >= 0 ? (num + 16384) / 32768
                                 : -((-num + 16384) / 32768);
            if (v < -2047) v = -2047;
            if (v > 2047) v = 2047;
            va_put16(rec + 2u + 2u * (o * 3u + c), (uint16_t)(int16_t)v);
        }
    }
    va_put32(rec + 20u, 1u);

    uint8_t *ca = rec + 0x18u;
    uint16_t decode[33];
    if (kind == FX_Z63_LUT3D_KIND_PASSTHROUGH) {
        for (uint32_t i = 0u; i < 33u; i++)
            decode[i] = (uint16_t)(i * 0x100u);
    } else {
        (void)fx_z63_view_assist_decode_curve33(log_type, decode);
    }
    for (uint32_t i = 0u; i < 33u; i++)
        va_put16(ca + 2u * i, decode[i]);
    for (uint32_t i = 0u; i < 31u; i++)
        va_put16(ca + 0x42u + 2u * i, k_va_curve_a_c2[i]);

    uint8_t *cb = rec + 0x98u;
    for (uint32_t i = 0u; i < 33u; i++) {
        uint32_t u = (i * 65535u + 16u) / 32u;
        uint16_t rgb[3] = {0u, 0u, 0u};
        uint16_t q = 0u;
        if (fx_z63_lut3d_sample_q16((uint16_t)u, (uint16_t)u,
                                    (uint16_t)u, rgb)) {
            uint64_t avg = ((uint64_t)rgb[0] + rgb[1] + rgb[2] + 1u) / 3u;
            uint64_t v = (avg * 8192u + 32767u) / 65535u;
            if (v > 0x2000u) v = 0x2000u;
            uint64_t ident = (uint64_t)i * 0x100u;
            uint64_t mixed = (v * w + ident * inv + 16384u) >> 15;
            if (mixed > 0x2000u) mixed = 0x2000u;
            q = (uint16_t)mixed;
        }
        va_put16(cb + 2u * i, q);
    }
    for (uint32_t i = 0u; i < 31u; i++)
        va_put16(cb + 0x42u + 2u * i, k_va_curve_b_c2[i]);
}

static void va_custom_sync(uint32_t strength, uint32_t log_type, uint32_t kind)
{
    uint64_t gen = fx_z63_lut3d_generation();
    if (!fx_z63_lut3d_active()) {
        atomic_store_explicit(&va_custom_active, UINT32_C(0xffffffff),
                              memory_order_release);
        atomic_store_explicit(&va_custom_generation, gen, memory_order_release);
        return;
    }
    uint32_t cur = atomic_load_explicit(&va_custom_active, memory_order_acquire);
    if (cur <= 1u &&
        atomic_load_explicit(&va_custom_generation, memory_order_acquire) == gen &&
        atomic_load_explicit(&va_custom_strength, memory_order_acquire) == strength &&
        atomic_load_explicit(&va_custom_log, memory_order_acquire) == log_type &&
        atomic_load_explicit(&va_custom_kind, memory_order_acquire) == kind)
        return;
    uint32_t target = cur == 0u ? 1u : 0u;
    uint8_t *rec = va_custom_records[target];
    build_va_custom_records(rec, strength, log_type, kind);
    uint64_t mptr = (uint64_t)(uintptr_t)rec;
    uint64_t aptr = mptr + 0x18u;
    uint64_t bptr = aptr + 0x80u;
    for (uint32_t g = 0u; g < 3u; g++) {
        uint32_t base = 4u * g;
        /* Every variant slot carries the custom record so either stock select
         * family (dev 0/1 IX table, dev 2/3 variant table) lands on it. */
        for (uint32_t v = 0u; v < 4u; v++) {
            va_custom_matrix_ptrs[target][base + v] = mptr;
            va_custom_curve_a_ptrs[target][base + v] = aptr;
            va_custom_curve_b_ptrs[target][base + v] = bptr;
        }
    }
    atomic_store_explicit(&va_custom_strength, strength, memory_order_release);
    atomic_store_explicit(&va_custom_log, log_type, memory_order_release);
    atomic_store_explicit(&va_custom_kind, kind, memory_order_release);
    atomic_store_explicit(&va_custom_generation, gen, memory_order_release);
    atomic_store_explicit(&va_custom_active, target, memory_order_release);
}

static uint64_t custom_table_ptr(uint64_t tables[2][12], uint32_t type)
{
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    uint32_t kind = FX_Z63_LUT3D_KIND_CREATIVE;
    FxZ63PortState *port = fx_z63_port_state();
    if (port) {
        (void)fx_z63_item51_lut3d_strength(port, &strength);
        (void)fx_z63_item51_lut3d_kind_for_log(port, type, &kind);
    }
    va_custom_sync(strength, type, kind);
    uint32_t act = atomic_load_explicit(&va_custom_active, memory_order_acquire);
    if (act > 1u)
        return 0u;
    uint32_t group = type < 3u ? type : 0u;
    /* The join hook replaces one already-selected stock slot, so hand back
     * one slot rather than the head of a table. */
    uint32_t variant = FX_Z63_VA_VARIANT < 4u ? FX_Z63_VA_VARIANT : 0u;
    return (uint64_t)(uintptr_t)&tables[act][4u * group + variant];
}

static int view_assist_active(const FxZ63PortState *port)
{
    int lut_selected = port &&
        atomic_load_explicit(&port->item51.lut3d_selected, memory_order_acquire) &&
        fx_z63_lut3d_active();
    if (!port ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) ||
        (!atomic_load_explicit(&port->item51.view_assist_selected, memory_order_acquire) &&
         !lut_selected))
        return 0;
    /* View Assist/LUT is a video live-view path. Never leak it into the
     * photo preview or playback contexts that share the native tables. */
    if (fx_z63_photo_log_context_is_photo())
        return 0;
    /* The stock key is the single source of truth; the mirror is only a cache. */
    uint32_t native = 0u;
    return fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &native) == 1u &&
           native == FX_Z63_VIEW_ASSIST_ON;
}

static uint32_t view_assist_log_type(const FxZ63PortState *port)
{
    uint32_t type = FX_Z63_LOG_NLOG;
    (void)fx_z63_item51_log_type(port, &type);
    return type < FX_Z63_LOG_COUNT ? type : FX_Z63_LOG_NLOG;
}

static int view_assist_custom_lut_allowed(const FxZ63PortState *port)
{
    if (!port || !fx_z63_lut3d_active() ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_LUT3D))
        return 0;
    uint32_t mode = FX_Z63_VA_MODE_OFF;
    if (!fx_z63_item51_lut3d_route(port, &mode))
        return 0;
    if (mode != FX_Z63_VA_MODE_MONITOR && mode != FX_Z63_VA_MODE_BOTH)
        return 0;
    if (fx_z63_photo_log_context_is_photo())
        return fx_z63_photo_log_effective(port);
    return 1;
}

uint64_t fx_z63_view_assist_matrix_table(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !view_assist_active(port) ||
        FX_Z63_VA_INDEX > 1u || FX_Z63_VA_VARIANT > 1u)
        return 0u;
    uint32_t type = fx_z63_photo_log_effective(port)
        ? FX_Z63_LOG_NLOG : view_assist_log_type(port);
    if (view_assist_custom_lut_allowed(port)) {
        uint64_t p = custom_table_ptr(va_custom_matrix_ptrs, type);
        if (p) return p;
    }
    if (type == FX_Z63_LOG_NLOG)
        return 0u;
    return (uint64_t)(uintptr_t)&matrix_tables[4u * (type - 1u)];
}

uint64_t fx_z63_view_assist_curve_table(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !view_assist_active(port) ||
        FX_Z63_VA_INDEX > 1u || FX_Z63_VA_VARIANT > 1u)
        return 0u;
    uint32_t type = fx_z63_photo_log_effective(port)
        ? FX_Z63_LOG_NLOG : view_assist_log_type(port);
    if (view_assist_custom_lut_allowed(port)) {
        uint64_t p = custom_table_ptr(va_custom_curve_b_ptrs, type);
        if (p) return p;
    }
    if (type == FX_Z63_LOG_NLOG)
        return 0u;
    return (uint64_t)(uintptr_t)&curve_tables[4u * (type - 1u)];
}

uint64_t fx_z63_view_assist_curve_a_table(void)
{
    FxZ63PortState *port = fx_z63_port_state();
    if (!port || !view_assist_active(port) ||
        FX_Z63_VA_INDEX > 1u || FX_Z63_VA_VARIANT > 1u ||
        !view_assist_custom_lut_allowed(port))
        return 0u;
    uint32_t type = fx_z63_photo_log_effective(port)
        ? FX_Z63_LOG_NLOG : view_assist_log_type(port);
    return custom_table_ptr(va_custom_curve_a_ptrs, type);
}

void fx_z63_view_assist_lut_invalidate(void)
{
    /* 0xFF never equals IX (0 or 1), so stock re-uploads its LUT rows through
     * the redirected selects instead of trusting a stale cached table. */
    FX_Z63_VA_CACHE_BYTE = 0xFFu;
}

int fx_z63_item51_apply_view_assist(FxZ63PortState *port, uint32_t enabled)
{
    if (!port || enabled >= FX_Z63_VIEW_ASSIST_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) ||
        fx_z63_item51_record_busy())
        return -1;
    uint32_t current = 0u;
    if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &current) != 1u)
        return -1;
    if (!atomic_load_explicit(&port->item51.view_assist_saved_valid, memory_order_acquire)) {
        atomic_store_explicit(&port->item51.view_assist_saved, current, memory_order_release);
        atomic_store_explicit(&port->item51.view_assist_saved_valid, 1u, memory_order_release);
    }
    if (fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, enabled) != 1u) {
        (void)fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, current);
        return -1;
    }
    uint32_t readback = 0u;
    if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &readback) != 1u ||
        readback != enabled) {
        (void)fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, current);
        return -1;
    }
    if (!fx_z63_item51_select_view_assist(port, enabled)) {
        (void)fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, current);
        return -1;
    }
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

int fx_z63_view_assist_lut_sync(FxZ63PortState *port, uint32_t enabled)
{
    if (!port || enabled >= FX_Z63_VIEW_ASSIST_COUNT ||
        !fx_z63_item51_feature_allowed(&port->item51,
                                       FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) ||
        fx_z63_item51_record_busy())
        return -1;
    uint32_t current = 0u;
    if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &current) != 1u)
        return -1;
    int saved = atomic_load_explicit(&port->item51.view_assist_lut_saved_valid,
                                     memory_order_acquire) != 0u;
    if (!saved) {
        atomic_store_explicit(&port->item51.view_assist_lut_saved, current,
                              memory_order_release);
        atomic_store_explicit(&port->item51.view_assist_lut_saved_valid, 1u,
                              memory_order_release);
    }
    if (current == enabled)
        return 0;
    if (fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, enabled) != 1u) {
        if (!saved)
            atomic_store_explicit(&port->item51.view_assist_lut_saved_valid, 0u,
                                  memory_order_release);
        return -1;
    }
    uint32_t readback = 0u;
    if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &readback) != 1u ||
        readback != enabled) {
        (void)fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, current);
        if (!saved)
            atomic_store_explicit(&port->item51.view_assist_lut_saved_valid, 0u,
                                  memory_order_release);
        return -1;
    }
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

int fx_z63_view_assist_lut_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    if (!atomic_load_explicit(&port->item51.view_assist_lut_saved_valid,
                             memory_order_acquire))
        return 0;
    uint32_t saved = atomic_load_explicit(&port->item51.view_assist_lut_saved,
                                          memory_order_acquire);
    uint32_t readback = 0u;
    if (fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, saved) != 1u ||
        fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &readback) != 1u ||
        readback != saved)
        return -1;
    atomic_store_explicit(&port->item51.view_assist_lut_saved_valid, 0u,
                          memory_order_release);
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

int fx_z63_view_assist_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    if (!atomic_load_explicit(&port->item51.view_assist_saved_valid, memory_order_acquire))
        return 0;
    uint32_t saved = atomic_load_explicit(&port->item51.view_assist_saved,
                                          memory_order_acquire);
    uint32_t readback = 0u;
    if (fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, saved) != 1u ||
        fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &readback) != 1u ||
        readback != saved)
        return -1;
    atomic_store_explicit(&port->item51.view_assist_saved_valid, 0u, memory_order_release);
    fx_z63_view_assist_lut_invalidate();
    return 0;
}
