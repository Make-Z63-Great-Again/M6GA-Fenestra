#include "fenestra_load_sequence.h"

static uint64_t ticks;
#define fx_load_ticks_now() (ticks++)
#define FX_CP_USE_BATCH_CLAIM
_Atomic uint32_t fx_port_media_lost;
FxResult fx_z63_claim_code_pages_batch(const uintptr_t *pages, size_t count, uint32_t executable) {
    assert(pages && count == 2u && executable == 1u);
    ticks += 7u;
    return FX_OK;
}
void fx_z63_undo_begin(uintptr_t alias) { (void)alias; }
void fx_z63_undo_arm(uintptr_t alias, const uintptr_t *va, const uint16_t *pages, size_t mapped, uintptr_t arena) {
    (void)arena;
    (void)alias; (void)va; (void)pages; assert(mapped == 2u);
}
FxResult fx_z63_restore_code_pages(void) { return FX_OK; }
void fx_z63_attach_enter(void) {}
void fx_z63_attach_leave(void) {}
