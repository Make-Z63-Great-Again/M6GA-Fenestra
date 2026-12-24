/* What the rewritten video features (rewrite/) ask the Port for. Everything here only reads memory: no lock, no
 * wait, no stock call, no floating point. */
#include "fenestra.h"
#include "recording_state.h"
#include "route_site.h"
#include "sdk_services/z63_video_color.h"
#include "../../../include/h265_log3g10.h"
#include "rewrite/h265_quality/src/h265_quality_port.h"
#include "rewrite/log_view_assist/src/log_view_assist_port.h"
#include "rewrite/prores_grades/src/prores_grades_port.h"
#include "rewrite/prores_grades/src/prores_grades_writer.h"
#include "rewrite_port.h"

_Static_assert((unsigned)Z63_LOG_TYPE_SLOG3 == RWVA_LOG_SLOG3 && (unsigned)Z63_LOG_TYPE_LOG3G10 == RWVA_LOG_LOG3G10,
               "Log type numbers");
_Static_assert((int)FX_Z63_RECORDING_IDLE == (int)RWPR_PHASE_IDLE &&
               (int)FX_Z63_RECORDING_PREPARE == (int)RWPR_PHASE_PREPARE &&
               (int)FX_Z63_RECORDING_ACTIVE == (int)RWPR_PHASE_RECORDING &&
               (int)FX_Z63_RECORDING_FINISHING == (int)RWPR_PHASE_FINISHING, "phase numbers");
_Static_assert(sizeof(RwvaSet) == FX_Z63_VIDEO_COLOR_VA_BYTES, "display record");

#if defined(__aarch64__)
#define RAM32(address) (*(const volatile uint32_t *)(uintptr_t)UINT64_C(address))
#define RAM8(address)  (*(const volatile uint8_t *)(uintptr_t)UINT64_C(address))
#else
extern uint32_t fx_test_rewrite_ram32(uint64_t address);
extern uint8_t fx_test_rewrite_ram8(uint64_t address);
#define RAM32(address) fx_test_rewrite_ram32(UINT64_C(address))
#define RAM8(address)  fx_test_rewrite_ram8(UINT64_C(address))
#endif

uint32_t rwhq_port_recording_session(void) { return fx_z63_recording_session(); }
RwprPhase rwpr_port_recording_phase(void) { return (RwprPhase)fx_z63_recording_phase(); }

#if defined(__aarch64__)
/* The Port's routes pass through a stub, so a site never holds a branch to the handler itself. */
uint64_t fx_z63_rewrite_entry(uint64_t handler)
{
    static const struct { uint32_t site; void (*handler)(void); } sites[] = {
        {UINT32_C(0x402fbfcc), (void (*)(void))rwhq_copy_row},
        {UINT32_C(0x40d22ae4), rwpr_start_stub},
        {UINT32_C(0x40d1b770), (void (*)(void))rwpr_on_describe}};
    for (uint32_t i = 0; i < sizeof sites / sizeof *sites; ++i) {
        const volatile uint32_t *const at = (const volatile uint32_t *)(uintptr_t)sites[i].site;
        const uintptr_t target = fx_z63_call_target(at);
        if ((uint64_t)(uintptr_t)sites[i].handler == handler && fx_z63_route_leads_to(target, (uintptr_t)handler))
            return target;
    }
    return 0u;
}
uint32_t rwhq_port_hook_installed(void)
{
    return fx_z63_rewrite_entry((uint64_t)(uintptr_t)&rwhq_copy_row) != 0u;
}
#else
uint32_t rwhq_port_hook_installed(void) { return 0u; }
#endif

/* The curve recordings use now; 0 also for a recorded LUT. */
uint32_t rwva_port_log_type(void) { return z63_svc_video_color_pure_log_type(); }

/* Kind of picture the live-view pipeline is set up for, 0 when it is down
 * (playback). Emulator: 5 with the lever on photo, 10 on video. 6..11 are the
 * numbers the stock code handles together as video. After video the pipeline
 * can stay as it was with the lever back on photo, so setting 0x02000003 has
 * to agree; the stock code takes its value 1 for the video side. */
uint32_t rwva_port_scene(void)
{
    const uint32_t kind = RAM32(0xa03d42108);
    if (!kind) return RWVA_SCENE_OTHER;
    if (kind == 5u || RAM32(0xa03f20f04) != 1u) return RWVA_SCENE_PHOTO;
    return kind >= 6u && kind <= 11u ? RWVA_SCENE_VIDEO : RWVA_SCENE_OTHER;
}

/* The word the stock getter 0x41006700 reads for this setting: its table gives a
 * fixed address and type 9, plain 32 bits, and the getter checks nothing else. */
FxResult rwva_port_view_assist(uint32_t *value)
{
    if (!value) return FX_ARGUMENT;
    *value = RAM32(0xa03f118a8);
    return FX_OK;
}

/* The Port's own code at both sites shows the user LUT, with the same conditions, and comes first. The feature
 * runs only when it does not, so it has no user LUT to know about. */
RwvaUserLut rwva_port_user_lut(void) { return (RwvaUserLut){0, 0u}; }
int fx_z63_rewrite_user_lut_shown(void)
{
    uint32_t assist = 0u, bytes = 0u, number = 0u;
    if (RAM8(0xa02fa4f9e) > 1u || RAM32(0xa028104d0) > 1u ||
        rwva_port_view_assist(&assist) != FX_OK || assist != 1u)
        return 0;
    return z63_svc_video_color_view_assist_record(&bytes, &number) && bytes == FX_Z63_VIDEO_COLOR_VA_BYTES;
}
