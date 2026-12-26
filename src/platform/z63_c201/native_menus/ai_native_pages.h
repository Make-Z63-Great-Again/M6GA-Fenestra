/* PIE-safe native AF & i-menu page overrides for camera.ai.model on Z6III C2.01.
 * Covers pages 0x92 (photo AF), 0x266 (photo i-menu), 0x169/0x16A (video AF),
 * and the AI model version picker page (Z63_AI_NATIVE_MODEL_PAGE). */
#ifndef FENESTRA_Z63_AI_NATIVE_PAGES_H
#define FENESTRA_Z63_AI_NATIVE_PAGES_H

#include "fenestra_native_menu.h"
#include "ai_native_pages_addrs.h"
#include <stdint.h>

typedef struct FxZ63AiNativeCallbacks {
    /* Return non-zero only when camera.ai.model is active and allowed. */
    int (*is_allowed)(void *owner);
    /* Return current subject enum (FX_Z63_AI_AUTO..FX_Z63_AI_OFF). */
    uint32_t (*get_subject)(void *owner);
    /* Called after the stock firmware subject-selection callback completes. */
    void (*on_subject_selected)(void *owner, uint32_t subject);
    /* Called when the user selects a model variant on Z63_AI_NATIVE_MODEL_PAGE. */
    void (*on_variant_selected)(void *owner, uint32_t slot, uint32_t variant);
    /* Optional host-test stand-in for stock subject callbacks (unused on aarch64 freestanding). */
    uint32_t (*stock_subject_cb)(uint32_t page_id, uint32_t subject);
} FxZ63AiNativeCallbacks;

/* Register page overrides for 0x92, 0x266, 0x169, 0x16A, and Z63_AI_NATIVE_MODEL_PAGE.
 * Returns 1 on success, 0 if override registration failed (rolled back cleanly). */
int fx_z63_ai_native_init(void);

/* Unregister all AI native page overrides and clear cached projected pages. */
void fx_z63_ai_native_stop(void);

/* Install or clear (when NULL) runtime callbacks; also resets built page caches. */
void fx_z63_ai_native_set_callbacks(const FxZ63AiNativeCallbacks *cbs);

/* Page override projection entry compatible with fx_z63_menu_register_page_override.
 * Returns stock pages verbatim when disabled, master OFF, or descriptor checks fail. */
FxNativePage *fx_z63_ai_native_project(void *owner, uint32_t page_id);

#endif /* FENESTRA_Z63_AI_NATIVE_PAGES_H */
