#include "../common/port_media.h"
#include "z63_c201_addrs.h"

/* FileService serializes this request. Its result at +0x110 belongs to w0's
 * drive, whereas the translated error word can still belong to the other card. */
uint64_t fx_z63_media_error_gate(uint64_t drive) {
    const uint32_t result = *(const volatile uint32_t *)(uintptr_t)Z63_C201_FILE_RESULT;
    const char boot = fx_port_media_drive;
    if ((boot == 'A' || boot == 'B') && (drive == (uint32_t)boot || drive == (uint32_t)boot + ('a' - 'A')) &&
        ((result & ~1u) == UINT32_C(0x80005010) || result == -0x332u || result == -0x333u))
        atomic_store_explicit(&fx_port_media_lost, 1u, memory_order_release);
    return ((uint64_t (*)(uint64_t))(uintptr_t)Z63_C201_FILE_TRANSLATE)(drive);
}

#ifdef FX_CARD_PORT_INPUTS
#include "../common/port_state.h"
#include "z63_boot_parent.h"

/* The stock filesystem lock serializes parent resolution. Never call a file API here. */
uint32_t fx_z63_boot_parent_gate(uint32_t volume, const char *name, uint32_t attr,
                                 uint32_t create, void *file, uint64_t *cluster, uint64_t *cursor) {
    static _Atomic uint32_t sequence;
    FxZ63ParentLookup lookup = (FxZ63ParentLookup)(uintptr_t)Z63_C201_EXFAT_PARENT;
    if (name && fx_z63_parent_name(name) && !fx_port_media_removed()) {
        uint32_t serial = atomic_fetch_add_explicit(&sequence, 1u, memory_order_relaxed) + 1u;
        FxPortState *s = fx_port_published_state();
        if (s && fx_boot_loader_stack((uintptr_t)atomic_load(&s->task_stack), (uintptr_t)cluster) &&
            !fx_startup_service_shutting_down(fx_port_core_startup(s))) {
            return fx_z63_resolve_parent(&s->boot_timing.parent, serial, fx_load_ticks_now(), fx_load_frq_hz(),
                                         lookup, volume, name, attr, create, file, cluster, cursor);
        }
    }
    return lookup(volume, name, attr, create, file, cluster, cursor);
}
#endif
