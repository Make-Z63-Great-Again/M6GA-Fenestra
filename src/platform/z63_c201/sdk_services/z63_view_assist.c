#include "z63_view_assist.h"
#include "fenestra_weak.h"
#include "../view_assist_runtime.h"
#include "../item51.h"
#include "../item51_runtime.h"
#include "../port.h"
#include "../lut3d.h"
#include "../photo_log.h"
#include "z63_video_color.h"
#include "fenestra_memory.h"
#include "h265_log3g10.h"
#include <stdatomic.h>

extern const uint16_t fx_z63_slog3_curve[229];
extern const uint16_t fx_z63_log3g10_curve[229];

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
#if defined(__aarch64__)
extern uint32_t fx_z63_color_read_setting(uint32_t key, uint32_t *value);
#endif
FX_WEAK_DECL(const uint8_t *, z63_svc_video_color_view_assist_record, (
    uint32_t *bytes, uint32_t *generation));

#if !defined(__aarch64__)
FX_WEAK_DEF(int, fx_z63_photo_log_context_is_photo, (void)) { return 0; }
FX_WEAK_DEF(int, fx_z63_photo_log_effective, (const FxZ63PortState *port))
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

static const uint8_t va_matrix_data[0x60] = {
    0x01u,0x01u,0xCFu,0x06u,0x20u,0xFDu,0x12u,0x00u,0x44u,0xFFu,0x61u,0x05u,0x5Au,0xFFu,0x08u,0x00u,
    0xC4u,0xFEu,0x34u,0x05u,0x01u,0x00u,0x00u,0x00u,0x01u,0x01u,0xADu,0x04u,0x47u,0xFFu,0x0Du,0x00u,
    0x9Cu,0xFFu,0x0Fu,0x05u,0x56u,0xFFu,0x07u,0x00u,0x45u,0xFFu,0xB5u,0x04u,0x01u,0x00u,0x00u,0x00u,
    0x01u,0x01u,0xEEu,0x07u,0x66u,0xFCu,0xACu,0xFFu,0x4Au,0xFFu,0x00u,0x06u,0xB6u,0xFEu,0x98u,0xFFu,
    0xDCu,0xFDu,0x8Cu,0x06u,0x01u,0x00u,0x00u,0x00u,0x01u,0x01u,0x77u,0x05u,0xECu,0xFEu,0x9Du,0xFFu,
    0xA8u,0xFFu,0x9Fu,0x05u,0xB9u,0xFEu,0xB4u,0xFFu,0x65u,0xFEu,0xE8u,0x05u,0x01u,0x00u,0x00u,0x00u,
};
static const uint8_t va_curve_points[4][66] = {
    {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x01u,0x00u,0x01u,0x00u,0x09u,0x00u,0x61u,0x00u,
    0x15u,0x01u,0xA7u,0x01u,0x8Bu,0x02u,0x4Bu,0x03u,0xD9u,0x04u,0x68u,
    0x06u,0x79u,0x09u,0xD9u,0x0Cu,0xFDu,0x12u,0x5Au,0x17u,0xF0u,0x19u,
    0xB4u,0x1Bu,0xE3u,0x1Cu,0xB8u,0x1Du,0x4Fu,0x1Eu,0xC0u,0x1Eu,0xFBu,
    0x1Eu,0xC3u,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,
    },
    {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x01u,
    0x00u,0x01u,0x00u,0x19u,0x00u,0x50u,0x00u,0x1Fu,0x01u,0x3Du,0x02u,
    0x44u,0x03u,0xCDu,0x03u,0xBBu,0x04u,0x95u,0x05u,0x38u,0x07u,0xD5u,
    0x08u,0xF0u,0x0Bu,0x49u,0x0Fu,0x84u,0x14u,0x43u,0x18u,0x85u,0x1Au,
    0x0Fu,0x1Cu,0x1Cu,0x1Du,0xD9u,0x1Du,0x5Fu,0x1Eu,0xC9u,0x1Eu,0xFEu,
    0x1Eu,0xC3u,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,0xCCu,0x1Fu,
    },
    {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x1Cu,0x00u,0x60u,0x00u,
    0x3Cu,0x01u,0x1Eu,0x02u,0x84u,0x03u,0xCEu,0x04u,0x5Au,0x07u,0xD6u,
    0x09u,0xF2u,0x0Eu,0x6Cu,0x13u,0xD8u,0x18u,0xA6u,0x1Bu,0x3Cu,0x1Du,
    0x2Cu,0x1Eu,0xC4u,0x1Eu,0x24u,0x1Fu,0x66u,0x1Fu,0x94u,0x1Fu,0xB4u,
    0x1Fu,0xCCu,0x1Fu,0xDEu,0x1Fu,0xEAu,0x1Fu,0xF6u,0x1Fu,0xFEu,0x1Fu,
    },
    {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x18u,0x00u,0x90u,0x00u,0x82u,0x01u,0x3Cu,0x02u,
    0x62u,0x03u,0x4Au,0x04u,0xD0u,0x05u,0x2Cu,0x07u,0xCCu,0x09u,0x4Cu,
    0x0Cu,0x1Au,0x11u,0xEEu,0x14u,0x96u,0x19u,0x04u,0x1Cu,0x6Cu,0x1Du,
    0x40u,0x1Eu,0xCCu,0x1Eu,0x26u,0x1Fu,0x66u,0x1Fu,0x94u,0x1Fu,0xB4u,
    0x1Fu,0xCCu,0x1Fu,0xDEu,0x1Fu,0xEAu,0x1Fu,0xF6u,0x1Fu,0xFEu,0x1Fu,
    }
};
static const uint8_t stock_b0_points[2][66] = {
    {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x44u,0x00u,0xCEu,0x00u,0x6Au,0x02u,0xC8u,0x03u,0x52u,0x06u,0xA0u,
    0x08u,0xB2u,0x0Cu,0x2Cu,0x10u,0xD2u,0x14u,0xA8u,0x17u,0xA0u,0x19u,
    0x0Au,0x1Bu,0x12u,0x1Cu,0xDAu,0x1Cu,0x72u,0x1Du,0xEAu,0x1Du,0x48u,
    0x1Eu,0x90u,0x1Eu,0xCCu,0x1Eu,0xFCu,0x1Eu,0x24u,0x1Fu,0xD0u,0x1Fu,
    },
    {
    0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x00u,0x16u,0x00u,0x60u,0x00u,0xD8u,0x00u,
    0xFCu,0x01u,0xF0u,0x02u,0x98u,0x04u,0x1Cu,0x06u,0xBEu,0x08u,0x18u,
    0x0Bu,0x20u,0x0Fu,0x2Au,0x12u,0x0Au,0x16u,0x8Eu,0x18u,0x3Eu,0x1Au,
    0x7Au,0x1Bu,0x62u,0x1Cu,0x14u,0x1Du,0x9Au,0x1Du,0x06u,0x1Eu,0x58u,
    0x1Eu,0x9Cu,0x1Eu,0xD4u,0x1Eu,0x00u,0x1Fu,0x26u,0x1Fu,0xD0u,0x1Fu,
    }
};
static const uint8_t stock_m0_rear[0x18] = {
    0x01u,0x01u,0x61u,0x00u,0xD7u,0xFFu,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x01u,0x00u,0x00u,0x00u,
};
static const uint8_t stock_m0_evf[0x18] = {
    0x01u,0x01u,0x44u,0x00u,0xF2u,0xFFu,0x03u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,0x00u,
    0x00u,0x00u,0x00u,0x00u,0x01u,0x00u,0x00u,0x00u,
};
static const uint16_t va_curve_tail[31] = {
0x0002u, 0x0004u, 0x0006u, 0x0008u, 0x000cu, 0x0010u, 0x0018u, 0x0020u,
0x0030u, 0x0040u, 0x0060u, 0x0080u, 0x00c0u, 0x0100u, 0x0180u, 0x0200u,
0x0300u, 0x0400u, 0x0600u, 0x0800u, 0x0a00u, 0x0c00u, 0x0e00u, 0x1000u,
0x1200u, 0x1400u, 0x1600u, 0x1800u, 0x1a00u, 0x1c00u, 0x1e00u, 
};
#define VA_STOCK_CURVE_COUNT 6u
static uint8_t stock_curves[VA_STOCK_CURVE_COUNT][0x80];
static uint64_t matrix_tables[8];
static uint64_t curve_tables[8];
static _Atomic uint32_t va_stock_ready;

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

/* The six stock curve records share the same 31-word C2 tail, so it is
 * stored once and the contiguous 0x80-byte records and their pointer
 * tables are built in BSS on first stock-table use. */
static void ensure_stock_tables(void)
{
    if (atomic_load_explicit(&va_stock_ready, memory_order_acquire))
        return;
    for (uint32_t c = 0u; c < VA_STOCK_CURVE_COUNT; c++) {
        const uint8_t *src = c < 4u ? va_curve_points[c]
                                    : stock_b0_points[c - 4u];
        for (uint32_t i = 0u; i < 66u; i++)
            stock_curves[c][i] = src[i];
        for (uint32_t i = 0u; i < 31u; i++)
            va_put16(stock_curves[c] + 0x42u + 2u * i, va_curve_tail[i]);
    }
    for (uint32_t g = 0u; g < 2u; g++) {
        uint32_t base = 4u * g;
        const uint8_t *mat = va_matrix_data + 0x30u * g;
        matrix_tables[base] = (uint64_t)(uintptr_t)mat;
        matrix_tables[base + 1u] = (uint64_t)(uintptr_t)(mat + 0x18u);
        matrix_tables[base + 2u] = (uint64_t)(uintptr_t)stock_m0_rear;
        matrix_tables[base + 3u] = (uint64_t)(uintptr_t)stock_m0_evf;
        curve_tables[base] = (uint64_t)(uintptr_t)stock_curves[2u * g];
        curve_tables[base + 1u] = (uint64_t)(uintptr_t)stock_curves[2u * g + 1u];
        curve_tables[base + 2u] = (uint64_t)(uintptr_t)stock_curves[4];
        curve_tables[base + 3u] = (uint64_t)(uintptr_t)stock_curves[5];
    }
    atomic_store_explicit(&va_stock_ready, 1u, memory_order_release);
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
        va_put16(ca + 0x42u + 2u * i, (uint16_t)(0x20u * (i + 1u)));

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
        va_put16(cb + 0x42u + 2u * i, va_curve_tail[i]);
}

void z63_svc_view_assist_sync(FxZ63PortState *port, uint32_t log_type)
{
    uint64_t gen = fx_z63_lut3d_generation();
    if (!fx_z63_lut3d_active()) {
        atomic_store_explicit(&va_custom_active, UINT32_C(0xffffffff),
                              memory_order_release);
        atomic_store_explicit(&va_custom_generation, gen, memory_order_release);
        return;
    }
    uint32_t strength = FX_Z63_LUT3D_STRENGTH_100;
    uint32_t kind = FX_Z63_LUT3D_KIND_CREATIVE;
    if (port) {
        (void)fx_z63_item51_lut3d_strength(port, &strength);
        (void)fx_z63_item51_lut3d_kind_for_log(port, log_type, &kind);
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

void z63_svc_view_assist_restore(void)
{
    atomic_store_explicit(&va_custom_active, UINT32_C(0xffffffff),
                          memory_order_release);
}

void z63_svc_view_assist_invalidate(void)
{
    /* 0xFF never equals IX (0 or 1), so stock re-uploads its LUT rows through
     * the redirected selects instead of trusting a stale cached table. */
    FX_Z63_VA_CACHE_BYTE = 0xFFu;
}

static uint64_t custom_table_ptr(uint64_t tables[2][12], uint32_t type)
{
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

/* The plugin publishes a complete 280-byte View Assist record through
 * camera.video.color.  Return a stable slot holding the active record's
 * section pointer so the route hook can join without touching EL0 memory. */
#if FX_Z63_DEV_DIAG
static _Atomic uint32_t s_va_pub_hits;
static _Atomic uint32_t s_va_raw_hits;
static _Atomic uint32_t s_va_pub_rej;
static _Atomic uint32_t s_va_rej_ctx = UINT32_MAX;
static _Atomic uint32_t s_va_rej_ms = UINT32_MAX;

static uint32_t va_read_ctx_key(void)
{
#if defined(__aarch64__)
    uint32_t ctx = UINT32_MAX;
    (void)fx_z63_color_read_setting(UINT32_C(0x06000016), &ctx);
    return ctx;
#else
    return UINT32_MAX;
#endif
}

static uint32_t va_read_movie_state(void)
{
#if defined(__aarch64__)
    return *(const volatile uint32_t *)(uintptr_t)UINT64_C(0xa03d857e0);
#else
    return UINT32_MAX;
#endif
}

uint32_t z63_svc_view_assist_pub_hits(void)
{
    return atomic_load_explicit(&s_va_pub_hits, memory_order_acquire);
}

void z63_svc_view_assist_diag(uint32_t *pub, uint32_t *raw, uint32_t *rej,
                              uint32_t *cache, uint32_t *idx,
                              uint32_t *ctx, uint32_t *ms)
{
    if (pub) *pub = atomic_load_explicit(&s_va_pub_hits, memory_order_acquire);
    if (raw) *raw = atomic_load_explicit(&s_va_raw_hits, memory_order_acquire);
    if (rej) *rej = atomic_load_explicit(&s_va_pub_rej, memory_order_acquire);
    if (cache) *cache = (uint32_t)FX_Z63_VA_CACHE_BYTE;
    if (idx) *idx = (uint32_t)FX_Z63_VA_INDEX;
    uint32_t rc = atomic_load_explicit(&s_va_rej_ctx, memory_order_acquire);
    uint32_t rm = atomic_load_explicit(&s_va_rej_ms, memory_order_acquire);
    if (ctx) *ctx = rc != UINT32_MAX ? rc : va_read_ctx_key();
    if (ms) *ms = rm != UINT32_MAX ? rm : va_read_movie_state();
}
#endif

static uint64_t published_va_table(uint32_t table)
{
#if FX_Z63_DEV_DIAG
    uint32_t ctx = va_read_ctx_key();
    uint32_t ms = va_read_movie_state();
    atomic_store_explicit(&s_va_rej_ctx, ctx, memory_order_release);
    atomic_store_explicit(&s_va_rej_ms, ms, memory_order_release);
#endif
    /* Record when 0x06000016 reads 0 (flag 0x10), but do not drop an active
     * plugin-published View Assist record solely on that key: on Z6III C2.01
     * real-camera video standby hits this hook with 0x06000016 == 0 and
     * movie_state == 0 while m1 is active (va_diag=0:64:1:255:0:1:14:0:0). */
    if (fx_z63_photo_log_context_is_photo()) {
#if FX_Z63_DEV_DIAG
        atomic_fetch_or_explicit(&s_va_pub_rej, 0x10u, memory_order_release);
#endif
    }
    uint32_t native = 0u;
    if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &native) != 1u ||
        native != FX_Z63_VIEW_ASSIST_ON) {
#if FX_Z63_DEV_DIAG
        atomic_fetch_or_explicit(&s_va_pub_rej, 2u, memory_order_release);
#endif
        return 0u;
    }
    if (!FX_WEAK_HOOK_PRESENT(z63_svc_video_color_view_assist_record)) {
#if FX_Z63_DEV_DIAG
        atomic_fetch_or_explicit(&s_va_pub_rej, 4u, memory_order_release);
#endif
        return 0u;
    }
    uint32_t bytes = 0u, generation = 0u;
    const uint8_t *record =
        z63_svc_video_color_view_assist_record(&bytes, &generation);
    if (!record || bytes != FX_Z63_VIDEO_COLOR_VA_BYTES) {
#if FX_Z63_DEV_DIAG
        atomic_fetch_or_explicit(&s_va_pub_rej, 8u, memory_order_release);
#endif
        return 0u;
    }
#if FX_Z63_DEV_DIAG
    atomic_fetch_add_explicit(&s_va_pub_hits, 1u, memory_order_release);
#endif
    static uint64_t published_slots[3];
    uint32_t offset = table == Z63_SVC_VA_TABLE_MATRIX ? 0u :
                      table == Z63_SVC_VA_TABLE_CURVE_A ? 0x18u : 0x98u;
    published_slots[table] = (uint64_t)(uintptr_t)(record + offset);
    return (uint64_t)(uintptr_t)&published_slots[table];
}

uint64_t z63_svc_view_assist_table(FxZ63PortState *port, uint32_t table)
{
#if FX_Z63_DEV_DIAG
    atomic_fetch_add_explicit(&s_va_raw_hits, 1u, memory_order_release);
#endif
    if (!port || table >= Z63_SVC_VA_TABLE_COUNT ||
        FX_Z63_VA_INDEX > 1u || FX_Z63_VA_VARIANT > 1u)
        return 0u;
    uint64_t published = published_va_table(table);
    if (published)
        return published;
    if (!view_assist_active(port))
        return 0u;
    uint32_t type = fx_z63_photo_log_effective(port)
        ? FX_Z63_LOG_NLOG : view_assist_log_type(port);
    if (view_assist_custom_lut_allowed(port)) {
        z63_svc_view_assist_sync(port, type);
        uint64_t p = table == Z63_SVC_VA_TABLE_MATRIX
            ? custom_table_ptr(va_custom_matrix_ptrs, type)
            : table == Z63_SVC_VA_TABLE_CURVE_A
                ? custom_table_ptr(va_custom_curve_a_ptrs, type)
                : custom_table_ptr(va_custom_curve_b_ptrs, type);
        if (p) return p;
    }
    if (table == Z63_SVC_VA_TABLE_CURVE_A || type == FX_Z63_LOG_NLOG)
        return 0u;
    ensure_stock_tables();
    return table == Z63_SVC_VA_TABLE_MATRIX
        ? (uint64_t)(uintptr_t)&matrix_tables[4u * (type - 1u)]
        : (uint64_t)(uintptr_t)&curve_tables[4u * (type - 1u)];
}

#include "z63_gate_ops.h"
#include "../../../../core/extension_gate/z63_feature_catalog.h"

FX_WEAK_DECL(int, fx_z63_view_assist_restore, (FxZ63PortState *));

static int view_assist_gate_ctrl(FxZ63PortState *port, uint32_t op)
{
    if (op == Z63_GATE_OP_ARM) {
        uint32_t native = 0u;
        if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &native) == 1u) {
            atomic_store_explicit(&port->item51.view_assist,
                                  native == 1u ? FX_Z63_VIEW_ASSIST_ON : FX_Z63_VIEW_ASSIST_OFF,
                                  memory_order_release);
            atomic_store_explicit(&port->item51.view_assist_selected, 1u,
                                  memory_order_release);
        }
        atomic_fetch_or_explicit(&port->item51.allowed, FX_Z63_ITEM51_ALLOW_VIEW_ASSIST,
                                 memory_order_release);
        return 0;
    }
    if (op == Z63_GATE_OP_ROLLBACK) {
        int restored = FX_WEAK_HOOK_PRESENT(fx_z63_view_assist_restore) ? fx_z63_view_assist_restore(port) : 0;
        atomic_fetch_and_explicit(&port->item51.allowed, ~FX_Z63_ITEM51_ALLOW_VIEW_ASSIST,
                                  memory_order_release);
        atomic_store_explicit(&port->item51.view_assist, FX_Z63_VIEW_ASSIST_OFF,
                              memory_order_release);
        atomic_store_explicit(&port->item51.view_assist_selected, 0u, memory_order_release);
        return restored < 0 ? -1 : 0;
    }
    if (op == Z63_GATE_OP_IS_ENABLED)
        return port && (atomic_load_explicit(&port->item51.allowed, memory_order_acquire) &
                        FX_Z63_ITEM51_ALLOW_VIEW_ASSIST) != 0u;
    return 0;
}

Z63_GATE_REGISTER_FEATURE(view_assist, {
    .id_code = Z63_FEATURE_VIEW_ASSIST,
    .ops_mask = Z63_GATE_HAS_ARM | Z63_GATE_HAS_ROLLBACK | Z63_GATE_HAS_IS_ENABLED,
    .control = view_assist_gate_ctrl,
});
