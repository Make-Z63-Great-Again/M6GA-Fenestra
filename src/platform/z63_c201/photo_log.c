#include "photo_log.h"
#include "port.h"
#include "sdk_services/z63_video_color.h"
#include "view_assist_runtime.h"
#include "fenestra_weak.h"

extern uint32_t fx_z63_color_read_setting(uint32_t key, uint32_t *value);
extern uint32_t fx_z63_video_native_get(uint32_t key, uint32_t *value);
#if !defined(__aarch64__)
FX_WEAK_DEF(uint32_t, fx_z63_color_read_setting, (uint32_t key, uint32_t *value))
{
    (void)key; (void)value;
    return 0u;
}
#endif

#if defined(__aarch64__)
/* Stock C2.01 image-pipeline N-Log curve (229 u16, file source 0x52763CC). */
#define Z63_VA_NLOG_CURVE UINT64_C(0x0A029E93CC)
#else
#define Z63_VA_NLOG_CURVE UINT64_C(0)
#endif

int fx_z63_photo_log_context_is_photo(void)
{
    uint32_t context = UINT32_MAX;
    return fx_z63_color_read_setting(FX_Z63_PHOTO_CONTEXT_KEY, &context) == 1u &&
           context == 0u;
}

int fx_z63_photo_log_effective(const FxZ63PortState *port)
{
    const FxZ63PhotoLogCache *cache =
        z63_svc_video_color_photo_log_active(0);
    FxZ63VideoColorView view;
    if (!port || !cache || cache->enable != 1u ||
        !z63_svc_video_color_ui_view(&view) || view.sequence == 0u ||
        !view.lut_active || !view.lut_photo_log ||
        (view.lut_route != FX_Z63_VA_MODE_MONITOR &&
         view.lut_route != FX_Z63_VA_MODE_BOTH) ||
        fx_z63_item51_record_busy())
        return 0;
    uint32_t tone = UINT32_MAX;
    if (fx_z63_color_read_setting(FX_Z63_PHOTO_TONE_KEY, &tone) != 1u ||
        tone != 0u ||
        !fx_z63_photo_log_context_is_photo())
        return 0;
    uint32_t view_assist = 0u;
    if (fx_z63_video_native_get(FX_Z63_VIEW_ASSIST_KEY, &view_assist) != 1u ||
        view_assist != 1u)
        return 0;
    return 1;
}

void fx_z63_photo_log_curve_c(void *ctx)
{
    FxZ63PortState *port = fx_z63_port_state();
#if defined(__aarch64__)
    if (!ctx || !fx_z63_photo_log_effective(port) ||
        *(const volatile uint8_t *)((const uint8_t *)ctx + 0x29u) == 0u)
        return;
    const FxZ63PhotoLogCache *cache =
        z63_svc_video_color_photo_log_active(0);
    FxZ63VideoColorView view;
    int stock_nlog = z63_svc_video_color_ui_view(&view) &&
        view.sequence != 0u && view.log_type == FX_Z63_LOG_NLOG &&
        !view.curve_active;
    const uint16_t *curve = cache && cache->curve[0] != 0u &&
        cache->curve[228] != 0u ? cache->curve : 0;
    const volatile uint16_t *hw =
        (const volatile uint16_t *)(uintptr_t)Z63_VA_NLOG_CURVE;
    if (!curve && (!stock_nlog || hw[0] != UINT16_C(0x1000) ||
                   hw[228] != UINT16_C(0x7FE0)))
        return;
    uintptr_t dst = *(const volatile uintptr_t *)((const uint8_t *)ctx + 0x50u);
    if (!dst)
        return;
    static const uint32_t slots[6] = {
        0xbe6u, 0xdb0u, 0xf7au, 0x1144u, 0x130eu, 0x14d8u,
    };
    for (uint32_t slot = 0u; slot < 6u; slot++) {
        volatile uint16_t *out =
            (volatile uint16_t *)(uintptr_t)(dst + slots[slot]);
        for (uint32_t i = 0u; i < 229u; i++)
            out[i] = curve ? curve[i] : hw[i];
    }
#else
    (void)port;
    (void)ctx;
#endif
}
