#include "fenestra_native_ui_dispatch.h"
extern void *fx_z63_current_page(void);
/* The Core invokes this only at the original main-loop poll sites.
 * Preserve the native flags and result, including in the menu-only image. */
extern void fx_z63_log_hud_poll(void);
#pragma weak fx_z63_log_hud_poll
static uint32_t z63_ui_poll(void *flags) {
    uint32_t result = ((uint32_t (*)(void *))(uintptr_t)0x403e9510u)(flags);
    if (fx_z63_log_hud_poll) fx_z63_log_hud_poll();
    return result;
}
const FxNativeUiDispatchProfile fx_native_ui_dispatch_profile={(uintptr_t)fx_z63_current_page,(uintptr_t)z63_ui_poll,0x403e9688u,16u,0u,
    0x403eddf0u,0x403edebcu,0x200000u,0u};
