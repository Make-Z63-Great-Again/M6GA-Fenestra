#include "fenestra_native_ui_dispatch.h"
extern void *fx_z63_current_page(void);
/* The standalone native link has no module services. Only main UI loops
 * use this profile, so nested timer polls cannot re-enter the grid update. */
extern void fx_z63_grid_ui_refresh(void) __attribute__((weak));

static uint32_t ui_poll(void *flags) {
    uint32_t result = ((uint32_t (*)(void *))(uintptr_t)0x403e9510u)(flags);
    if (fx_z63_grid_ui_refresh) fx_z63_grid_ui_refresh();
    return result;
}

const FxNativeUiDispatchProfile fx_native_ui_dispatch_profile={(uintptr_t)fx_z63_current_page,(uintptr_t)ui_poll,0x403e9688u,16u,0u,
    0x403eddf0u,0x403edebcu,0x200000u,0u};
