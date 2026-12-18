#include "fenestra_native_ui_dispatch.h"
/* Z6III C2.02 EXPEED UI task. poll/next_wait are the routines the ten
 * redirected UI loops call (0x403e9510 / 0x403e9688); event_group builds the
 * 0xa03420da8 GUI mailbox the loop waits on with mask 0xffbbffff; event_set is
 * the RTOS event.set primitive (0x4017ffc4) — the Z9 event_set_native /
 * wake_reference / current_task slots have no Z63 equivalent (IPC mailbox model).
 * The firmware has no argument-less current-page getter (callers copy the
 * 0xa03420d88 record via 0x403edd58), so read the live page pointer directly. */
static const FxNativePage *z63_current_page(void) {
    return *(const FxNativePage *const *)(uintptr_t)0xa03420cf8u;
}
const FxNativeUiDispatchProfile fx_native_ui_dispatch_profile={(uintptr_t)z63_current_page,0x403e9510u,0x403e9688u,16u,0u,
    0x403eddf0u,0x4017ffc4u,0x1u,0u};
