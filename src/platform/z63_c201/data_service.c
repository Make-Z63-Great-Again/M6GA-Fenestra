#include "port.h"
#include "fenestra_nvm_guard.h"
#include "z63_nvm_profile.h"

int fx_z63_data_service_guard_active(void) {
    FxZ63PortState *state = fx_z63_port_state();
    return state && atomic_load_explicit(&state->nvm_guard_latched, memory_order_acquire);
}

int fx_z63_nvm_should_block(uint32_t block_id) {
    static const uint64_t masks[] = {FX_Z63_NVM_LO, FX_Z63_NVM_HI};
    static const FxNvmGuard guard = {fx_z63_data_service_guard_active, masks, 2u, 1u};
    return fx_nvm_guard_should_block(&guard, block_id);
}
