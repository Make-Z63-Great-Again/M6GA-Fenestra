/* Connects camera.ai.model live state & z63.menu v3 hooks into ai_native_pages.c
 * (stock AF Subject Detection pages 0x92, 0x266, 0x169, 0x16A + model picker).
 * Zero raw firmware addresses, PIE-safe, zero heap allocation. */
#include "ai_native_pages.h"
#include "menu3_registry.h"
#include "../z63_features.h"

extern uint32_t fx_z63_ai_model_peek(int *active);
#pragma weak fx_z63_ai_model_peek
#pragma weak fx_z63_menu3_has_page_content

static int ai_nat_allowed(void *owner) {
    (void)owner;
    if (!fx_z63_port_master_on()) return 0;
    int active = 0;
    if (fx_z63_ai_model_peek) (void)fx_z63_ai_model_peek(&active);
    if (active) return 1;
    if (fx_z63_menu3_has_page_content &&
        (fx_z63_menu3_has_page_content(2u, Z63_AI_NATIVE_PAGE_PHOTO_AF) ||
         fx_z63_menu3_has_page_content(2u, Z63_AI_NATIVE_PAGE_IMENU_AF) ||
         fx_z63_menu3_has_page_content(2u, Z63_AI_NATIVE_PAGE_VIDEO_16A)))
        return 1;
    return 0;
}

static uint32_t ai_nat_subject(void *owner) {
    (void)owner;
    return fx_z63_ai_model_peek ? fx_z63_ai_model_peek(0) : 0u;
}

void fx_z63_ai_model_bind_native(void) {
    FxZ63AiNativeCallbacks cbs = {
        .is_allowed = ai_nat_allowed,
        .get_subject = ai_nat_subject,
        .on_subject_selected = 0,
        .on_variant_selected = 0,
        .stock_subject_cb = 0,
    };
    fx_z63_ai_native_set_callbacks(&cbs);
}
