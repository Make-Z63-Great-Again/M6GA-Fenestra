#include "view_assist_runtime.h"
#include "sdk_services/z63_view_assist.h"
#include "item51.h"
#include "item51_runtime.h"
#include "port.h"
#include <stdatomic.h>

extern const uint16_t fx_z63_slog3_curve[229];
extern const uint16_t fx_z63_log3g10_curve[229];

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);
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

uint64_t fx_z63_view_assist_matrix_table(void)
{
    return z63_svc_view_assist_table(fx_z63_port_state(),
                                     Z63_SVC_VA_TABLE_MATRIX);
}

uint64_t fx_z63_view_assist_curve_table(void)
{
    return z63_svc_view_assist_table(fx_z63_port_state(),
                                     Z63_SVC_VA_TABLE_CURVE_B);
}

uint64_t fx_z63_view_assist_curve_a_table(void)
{
    return z63_svc_view_assist_table(fx_z63_port_state(),
                                     Z63_SVC_VA_TABLE_CURVE_A);
}

void fx_z63_view_assist_lut_invalidate(void)
{
    z63_svc_view_assist_invalidate();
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
