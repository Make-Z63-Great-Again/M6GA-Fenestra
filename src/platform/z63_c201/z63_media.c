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
