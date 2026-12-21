#include "view_assist_runtime.h"
#include "sdk_services/z63_view_assist.h"
#include "item51.h"
#include "item51_runtime.h"
#include "port.h"
#include <stdatomic.h>

extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_set(uint32_t key, uint32_t value);

/* Precomputed native View Assist decode curves (33 Q13 points) for N-Log,
 * S-Log3 and Log3G10. The curve math and source tables stay in the
 * video_color_lut WLM; Port keeps the record-ready constants because the
 * baseline z63.view_assist v1 SYNC carries only log_type, not a payload. */
static const uint16_t k_va_decode_curve[3][33] = {
    {
        0u, 0u, 0u, 0u, 5u, 273u, 675u, 1140u, 1601u, 2069u, 2548u,
        3038u, 3540u, 4053u, 4579u, 5122u, 5720u, 6356u, 7078u, 7873u, 8192u, 8192u,
        8192u, 8192u, 8192u, 8192u, 8192u, 8192u, 8192u, 8192u, 8192u, 8192u, 8192u,
    },
    {
        0u, 0u, 0u, 0u, 0u, 2u, 105u, 209u, 313u, 428u, 564u,
        733u, 909u, 1094u, 1287u, 1491u, 1708u, 1937u, 2181u, 2441u, 2720u, 3017u,
        3336u, 3679u, 4047u, 4443u, 4868u, 5325u, 5817u, 6346u, 6916u, 7531u, 8192u,
    },
    {
        0u, 0u, 0u, 0u, 0u, 0u, 7u, 115u, 237u, 380u, 548u,
        745u, 945u, 1151u, 1361u, 1579u, 1809u, 2048u, 2302u, 2569u, 2853u, 3155u,
        3476u, 3818u, 4184u, 4574u, 4991u, 5437u, 5915u, 6426u, 6973u, 7562u, 8192u,
    },
};

int fx_z63_view_assist_decode_curve33(uint32_t log_type, uint16_t out[33])
{
    if (!out || log_type >= FX_Z63_LOG_COUNT)
        return 0;
    for (uint32_t i = 0u; i < 33u; i++)
        out[i] = k_va_decode_curve[log_type][i];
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

static int view_assist_restore_saved(FxZ63PortState *port,
                                     _Atomic uint32_t *valid,
                                     _Atomic uint32_t *saved_slot)
{
    if (!port)
        return -1;
    if (!atomic_load_explicit(valid, memory_order_acquire))
        return 0;
    uint32_t saved = atomic_load_explicit(saved_slot, memory_order_acquire);
    uint32_t readback = 0u;
    if (fx_z63_video_native_set(FX_Z63_VIEW_ASSIST_KEY, saved) != 1u ||
        fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &readback) != 1u ||
        readback != saved)
        return -1;
    atomic_store_explicit(valid, 0u, memory_order_release);
    fx_z63_view_assist_lut_invalidate();
    return 0;
}

int fx_z63_view_assist_lut_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    return view_assist_restore_saved(port,
                                     &port->item51.view_assist_lut_saved_valid,
                                     &port->item51.view_assist_lut_saved);
}

int fx_z63_view_assist_restore(FxZ63PortState *port)
{
    if (!port)
        return -1;
    return view_assist_restore_saved(port, &port->item51.view_assist_saved_valid,
                                     &port->item51.view_assist_saved);
}
