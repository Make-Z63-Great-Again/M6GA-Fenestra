#ifndef FX_INTERNAL_SERVICE_VIEW_H
#define FX_INTERNAL_SERVICE_VIEW_H
#include "fenestra_module.h"

/* Unpinned EL0 input. Validate structure, permissions and relocations in the
 * same immutable view used for loading. Never accept native entries here. */
FxResult fx_module_prepare_service_view(const uint8_t *package, uint32_t bytes,
    const uint8_t firmware[32], uint64_t caps, uint8_t *image, uint32_t capacity, FxModule *out);

#endif
